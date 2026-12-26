#include "batch.hpp"
#include "regions.hpp"
#include "region_filter.hpp"
#include <atomic>
#include <exception>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace civseed {
namespace {
// Reuse the same workers across prepare/finish passes and bounded result batches.
class Workers {
    std::mutex lock;
    std::condition_variable ready, done;
    std::vector<std::thread> pool;
    std::function<void(int)> task;
    std::exception_ptr failure;
    std::atomic<int> next{0};
    int count=0, pending=0;
    unsigned generation=0;
    bool stopping=false;

    void run() {
        try {
            for (;;) {
                int i=next.fetch_add(1,std::memory_order_relaxed);
                if (i>=count) break;
                task(i);
            }
        } catch (...) {
            std::lock_guard guard(lock);
            if (!failure) failure=std::current_exception();
            next=count;
        }
    }
    void worker() {
        unsigned seen=0;
        std::unique_lock guard(lock);
        for (;;) {
            ready.wait(guard,[&]{ return stopping || seen!=generation; });
            if (stopping) return;
            seen=generation;
            guard.unlock();
            run();
            guard.lock();
            if (--pending==0) done.notify_one();
        }
    }
    void stop() {
        {
            std::lock_guard guard(lock);
            stopping=true;
        }
        ready.notify_all();
        for (auto& t:pool) t.join();
    }
public:
    explicit Workers(int n) {
        try {
            for (int i=1;i<n;++i) pool.emplace_back([this]{worker();});
        } catch (...) { stop(); throw; }
    }
    ~Workers() { stop(); }
    void each(int size, std::function<void(int)> fn) {
        {
            std::lock_guard guard(lock);
            task=std::move(fn);
            count=size;
            next=0;
            pending=int(pool.size());
            ++generation;
        }
        ready.notify_all();
        run();
        std::unique_lock guard(lock);
        done.wait(guard,[&]{return pending==0;});
        if (failure) std::rethrow_exception(failure);
    }
};

int stage_index(std::string_view name) {
    auto it=std::find(std::begin(World::stages),std::end(World::stages),name);
    if (it==std::end(World::stages)) throw std::invalid_argument("unknown filter stage");
    return int(it-World::stages);
}

struct Rerolls {
    World base;
    Grid tiles;
    detail::StartCache cache;
    Rerolls(World&& w,Grid&& t):base(std::move(w)),tiles(std::move(t)) {}
};

struct Result {
    std::optional<Hit> hit;
    int rejected=0;
    std::unique_ptr<Rerolls> rerolls{};
    bool pool=false;
};

#ifdef CIVSEED_TERRAIN_GPU
// With fewer workers the CPU tail of a terrain-only scan can dominate.
// Keep these exceptions limited to the measured type of wonder search.
Backend measured_backend(const Search& q) {
    const auto script=q.options.script;
    const auto size=q.options.size;
    if (q.min_horses || q.min_iron || !q.regions.empty() || q.games>1) return Backend::device;
    if (q.threads<16 || q.wonder<0 || q.has_terrain_filter() || q.min_river_tiles || !q.filters.empty())
        return Backend::device;
    if (script==Script::highlands && size<=MapSize::tiny &&
        q.count<(size==MapSize::duel ? 16384 : 8192))
        return Backend::cpu;
    if ((script==Script::tilted_axis && size<=MapSize::small) ||
        script==Script::mirror ||
        (size==MapSize::duel && (script==Script::continents || script==Script::terra ||
                                 script==Script::wetlands)))
        return Backend::terrain;
    return Backend::device;
}
#endif

struct Plan {
    const Search& q;
    detail::RegionChecks region{q};
    std::array<std::vector<const StageFilter*>,std::size(World::stages)> filters;
    int checkpoint=stage_index("resources");
    const int resources=stage_index("resources"),wonders=stage_index("wonders"), starts=stage_index("starts");
    explicit Plan(const Search& query) : q(query) {
        for (auto& filter:q.filters) {
            int i=stage_index(filter.stage);
            filters[i].push_back(&filter);
            // Reroll before any user predicate can inspect the roster.
            checkpoint=std::min(checkpoint,i);
        }
    }
    bool terrain_ok(const World& w) const {
        if (!q.has_terrain_filter()) return true;
        std::array<int,World::deep+1> counts{};
        for (int t:w.terrain) ++counts[t];
        int hills=0,mountains=0;
        for (int t=0;t<World::coast;t+=3) {
            hills+=counts[t+1];
            mountains+=counts[t+2];
        }
        if (w.N-counts[World::coast]-counts[World::deep]<q.min_land ||
            hills<q.min_hills || mountains<q.min_mountains) return false;
        for (int t=0;t<=World::deep;++t) if (counts[t]<q.min_terrain[t]) return false;
        return true;
    }
    bool river_ok(const World& w) const {
        int count=0;
        for (int i=0;i<w.N && count<q.min_river_tiles;++i) count+=w.on_river(i);
        return count>=q.min_river_tiles;
    }
    Result evaluate(World& world, std::int64_t seed, std::int64_t game, detail::StartCache* cache,
                    const std::uint8_t* packed=nullptr,std::uint32_t base_draws=0,int stop=-1,
                    std::span<const std::uint32_t> resident={},
                    std::span<const std::uint32_t> geology={},const Grid* footprint=nullptr) const {
        Grid tiles=footprint ? *footprint : Grid{};
        int index=stage_index(world.stage());
        Hit hit{seed,game,{},-1,-1,0,0};
        do {
            if (index==1 && (!packed || !filters[0].empty()) && !terrain_ok(world)) return {{},1};
            if (index==4 && q.min_river_tiles && (!q.gpu_rivers() || q.whole()) && !river_ok(world)) return {{},4};
            if (index==resources && !footprint && !q.vary_game) {
                if (!region.resources(world,tiles)) return {{},resources};
                if (q.games>1) {
                    auto saved=std::make_unique<Rerolls>(std::move(world),std::move(tiles));
                    if (!region.possible(saved->base,saved->tiles,saved->cache))
                        return {{},starts,{},true};
                    return {{},0,std::move(saved)};
                }
            }
            for (auto filter:filters[index])
                if (!filter->accept(world)) return {{},index};
            if (!footprint && q.wonder>=0 && index==std::max(wonders,q.vary_game ? checkpoint : 0)) {
                for (int i=0;i<world.N;++i) if (world.feature[i]==q.wonder) tiles.push_back(i);
                if (tiles.empty() || !region.capacity(world,tiles)) return {{},wonders};
            }
            if (index==10 && q.prune && !region.matches(world,tiles,false)) return {{},index};
            if (index==starts) {
                // Starting positions may change resource tiles, including legendary starts.
                int start=world.starts[0];
                if (start<0) return {{},starts};
                hit.human=world.players.majors[0];
                hit.start=start;
                if (!tiles.empty()) {
                    hit.distance=world.N;
                    std::vector<bool> seen(world.N);
                    for (int i:tiles) {
                        hit.distance=std::min(hit.distance,world.distance(i,start));
                        for (int j:world.neighbors(i)) {
                            if (j<0 || seen[j] || world.feature[j]==q.wonder) continue;
                            seen[j]=true;
                            hit.horses+=world.resource[j]==42;
                            hit.iron+=world.resource[j]==43;
                        }
                    }
                    if (hit.distance>q.max_distance || hit.horses<q.min_horses || hit.iron<q.min_iron)
                        return {{},starts};
                }
                if (!region.matches(world,tiles,true)) return {{},starts};
                if (filters.back().empty()) break;
            }
            if (index==stop) return {{},-1}; // resume after the next GPU stage
            ++index;
            if (packed && index==1) detail::BatchItem::restore_base(world,packed,base_draws);
            else if (!geology.empty() && (index==2 || index==3))
                detail::BatchItem::restore_geology(world,geology,index);
            else if (!resident.empty() && (index==4 || index==5 || index==6 || index==(q.options.script==Script::mirror ? 7 : 8)))
                detail::BatchItem::restore_resident(world,resident,index);
            else if (!(cache ? cache->advance(world) : world.advance())) break;
        } while (true);
        return {hit,0};
    }
};
} // namespace

void Search::validate() const {
    setup.validate(options);
    if (count < 1 || first < INT32_MIN || first > UINT32_MAX ||
        game_seed < INT32_MIN || game_seed > UINT32_MAX ||
        (vary_game ? game_seed : first) + count - 1 > UINT32_MAX)
        throw std::invalid_argument("expected a positive count within the seed range");
    if (games<1 || (games>1 && (vary_game || setup.fixed)) || game_seed+games-1>UINT32_MAX)
        throw std::invalid_argument("expected a valid game seed range on a random-roster map scan");
    for (const auto& r:regions) detail::validate_region(r,wonder);
    if (vary_game && setup.fixed) throw std::invalid_argument("scan-games requires a random roster");
    if (threads < 1 || threads > 256 || max_distance < 0 || min_horses < 0 || min_iron < 0)
        throw std::invalid_argument("expected 1..256 threads and nonnegative filters");
    if (min_land<0 || min_hills<0 || min_mountains<0 ||
        std::any_of(min_terrain.begin(),min_terrain.end(),[](int n){return n<0;}))
        throw std::invalid_argument("negative terrain threshold");
    if (min_river_tiles<0) throw std::invalid_argument("negative river threshold");
    if (vary_game && (backend==Backend::terrain || gpu_rivers() || backend==Backend::candidates))
        throw std::invalid_argument("this backend requires scan");
    if (backend==Backend::candidates && options.script==Script::mirror)
        throw std::invalid_argument("Mirror places its center wonder during cliffs, use pipeline or terrain");
    if (batch_size<1 || batch_size>512) throw std::invalid_argument("expected batch size 1..512");
    if (wonder!=-1 && !World::wonder(wonder)) throw std::invalid_argument("invalid natural wonder ID");
    if (wonder==-1 && (max_distance!=65535 || min_horses || min_iron))
        throw std::invalid_argument("distance and adjacent resources require a wonder");
    for (const auto& filter:filters) {
        if (stage_index(filter.stage)<stage_index("resources") && games>1)
            throw std::invalid_argument("two-level scans require custom predicates at resources or later");
        if (!filter.accept) throw std::invalid_argument("empty stage predicate");
    }
}

// For native D3D11 the full batch policy is calibrated in
// benchmarks/MATRIX.md. Smaller batches retain the earlier crossover rules.
Backend detail::auto_backend(const Search& q) {
#if !defined(CIVSEED_D3D11)
    (void)q;
    return Backend::cpu;
#else
    if (q.vary_game || q.count<4096 || q.batch_size<128) return Backend::cpu;
    const auto script=q.options.script;
    const auto size=q.options.size;
#ifdef CIVSEED_TERRAIN_GPU
    if (q.batch_size>=256) return measured_backend(q);
#endif
    if (script==Script::pangaea && size<=MapSize::tiny) return Backend::ridges;
    if (script==Script::continents || script==Script::pangaea ||
        (script==Script::lakes && (size==MapSize::standard || size==MapSize::huge ||
         (size==MapSize::tiny && q.count>=8192)))) {
#ifdef CIVSEED_TERRAIN_GPU
        return Backend::terrain;
#else
        return Backend::ridges;
#endif
    }
    return Backend::cpu;
#endif
}

ScanStats scan_seeds(const Search& q, const std::function<void(const Hit&)>& emit) {
    return detail::scan_with_factory(q,emit,detail::create_terrain);
}

ScanStats detail::scan_with_factory(const Search& request,const std::function<void(const Hit&)>& emit,
                                    TerrainFactory factory) {
    request.validate();
    // Callbacks must retain their identity and mutable state across fallback.
    Plan plan(request);
    std::optional<Search> accelerated;
    if (request.backend==Backend::automatic) {
        accelerated=request;
        accelerated->backend=auto_backend(request);
    }
    const auto& q=accelerated ? *accelerated : request;
    ScanStats stats;
    std::optional<World> saved;
    std::optional<Grid> fixed_tiles;
    const int layers=q.options.script==Script::highlands ? 1 : 2;
    int capacity=q.vary_game ? 1 : std::min(q.batch_size,q.count);
    std::unique_ptr<detail::DeviceBatch> device;
    std::unique_ptr<detail::TerrainDevice> terrain_device;
    std::vector<detail::Packet> packets;
    std::vector<detail::Output> outputs;
    auto fallback=[&](const std::exception& error) {
        if (request.backend!=Backend::automatic) throw;
        terrain_device.reset();
        stats.fallback=error.what();
        device.reset();
    };
    bool use_terrain=q.backend==Backend::terrain || q.gpu_rivers() || q.gpu_candidates();
#ifdef CIVSEED_TERRAIN_GPU
    use_terrain|=!q.vary_game && q.backend==Backend::gpu;
#endif
    if (use_terrain) {
        try { terrain_device=factory(capacity,q,plan.filters[0].empty()); }
        catch (const std::exception& e) { fallback(e); }
    } else if (q.backend==Backend::gpu || q.backend==Backend::ridges) {
        try {
            device=detail::create_device(capacity*layers);
            packets.resize(capacity*layers);
            outputs.resize(capacity*layers);
        } catch (const std::exception& e) { fallback(e); }
    }
    auto cpu=[&](std::int64_t seed) {
        return World::generate(static_cast<std::uint32_t>(seed),static_cast<std::uint32_t>(q.game_seed),
                               q.setup,"plots",nullptr,q.resource_set,q.options);
    };
    if (q.vary_game) {
        if (device) {
            detail::BatchItem item;
            item.prepare(q,static_cast<std::uint32_t>(q.first),packets.data());
            try {
                device->submit(packets);
                device->collect(outputs);
            }
            catch (const std::exception& e) { fallback(e); }
            if (device) {
                saved.emplace(item.finish(q,outputs.data()));
                stats.gpu_maps=1;
            }
        }
        if (!saved) saved.emplace(cpu(q.first));
        if (q.has_terrain_filter() && plan.checkpoint>1) {
            saved->run_until("base");
            if (!plan.terrain_ok(*saved)) {
                stats.rejected[1]=q.count;
                return stats;
            }
        }
        if (q.min_river_tiles && plan.checkpoint>4) {
            saved->run_until("rivers");
            if (!plan.river_ok(*saved)) {
                stats.rejected[4]=q.count;
                return stats;
            }
        }
        if (plan.checkpoint>plan.wonders && q.wonder>=0) {
            saved->run_until("wonders");
            fixed_tiles.emplace();
            for (int i=0;i<saved->N;++i) if (saved->feature[i]==q.wonder) fixed_tiles->push_back(i);
            if (fixed_tiles->empty() || !plan.region.capacity(*saved,*fixed_tiles)) {
                stats.rejected[plan.wonders]=q.count;
                return stats;
            }
        }
        saved->run_until(World::stages[plan.checkpoint]);
    }
    std::optional<detail::StartCache> starts;
    if (saved && saved->stage()=="resources" && q.count>1) {
        starts.emplace();
        if (fixed_tiles && plan.filters[plan.resources].empty()) {
            if (!plan.region.resources(*saved,*fixed_tiles)) {
                stats.rejected[plan.resources]=q.count;
                return stats;
            }
            if (!plan.region.possible(*saved,*fixed_tiles,*starts)) {
                ++stats.pool_rejected;
                stats.rejected[plan.starts]=q.count;
                return stats;
            }
        }
    }
    Workers workers(q.games>1 ? q.threads : std::min(q.threads,q.count));
    auto first=q.vary_game ? q.game_seed : q.first;
    const auto end=first+q.count;
    std::vector<Result> results;
    auto output=[&](const Result& result,int weight) {
        if (result.hit) {
            ++stats.matched;
            emit(*result.hit);
        } else stats.rejected.at(result.rejected)+=weight;
        if (result.pool) ++stats.pool_rejected;
    };
    auto publish=[&] {
        if (q.games==1) {
            for (const auto& r:results) output(r,1);
        } else {
            // Flatten only surviving map/game pairs. This also parallelizes a
            // single rare map across workers without buffering all its hits.
            Grid active;
            for (int i=0;i<int(results.size());++i) {
                if (results[i].rerolls) active.push_back(i);
                else output(results[i],q.games);
            }
            const auto total=std::int64_t(active.size())*q.games;
            stats.games_evaluated+=total;
            std::vector<Result> hits;
            for (std::int64_t pos=0;pos<total;) {
                int n=int(std::min<std::int64_t>(q.threads*16,total-pos));
                hits.resize(n);
                workers.each(n,[&](int j) {
                    int i=active[(pos+j)/q.games];
                    auto& group=*results[i].rerolls;
                    auto game=q.game_seed+(pos+j)%q.games;
                    World w=group.base;
                    if (game!=q.game_seed) w.reroll(std::uint32_t(game),q.setup);
                    hits[j]=plan.evaluate(w,first+i,game,&group.cache,nullptr,0,-1,{},{},&group.tiles);
                });
                for (const auto& r:hits) output(r,1);
                pos+=n;
            }
        }
        first+=std::int64_t(results.size());
        results.clear();
    };
    if (terrain_device) {
        // Only resolved options and RNG state cross the bus on upload.
        // An earlier custom predicate must see plots before any terrain rejection.
        int minimum=plan.filters[0].empty() ? q.min_land : 0;
        const int tiles=profile(q.options.size).width*profile(q.options.size).height;
        std::vector<detail::TerrainSeed> seeds(capacity);
        detail::TerrainResults data;
        auto submit=[&](std::int64_t start) {
            int n=int(std::min<std::int64_t>(end-start,capacity));
            for (int i=0;i<n;++i)
                seeds[i]=detail::BatchItem::terrain_seed(q,static_cast<std::uint32_t>(start+i),minimum);
            try {
                terrain_device->submit(std::span(seeds).first(n));
                stats.upload_bytes+=n*sizeof(detail::TerrainSeed);
            } catch (const std::exception& e) { fallback(e); }
        };
        const bool do_rivers=q.gpu_rivers(),do_wonders=q.gpu_candidates() && !q.fused();
        const int stride=tiles*(q.options.script==Script::mirror ? 2 : 1);
        // Two CPU ranges alternate on a single immediate context. A range
        // always retains original terrain slot indices through compaction.
        struct Chunk {
            int lo,hi;
            std::vector<int> active;
            std::vector<std::uint32_t> input;
        };
        Chunk a{},b{};
        std::vector<std::optional<World>> worlds;
        detail::PostResults post;
        auto slot=[&](int i){return int(data.meta[2+3*i])-1;};
        auto begin=[&](Chunk& chunk) {
            workers.each(chunk.hi-chunk.lo,[&](int offset) {
                int i=chunk.lo+offset;
                auto record=data.meta.data()+2+3*i;
                if (!record[0]) {
                    results[i]={{},1};
                    return;
                }
                auto tile=data.data.data()+slot(i)*stride;
                auto w=detail::BatchItem::restore_plots(q,static_cast<std::uint32_t>(first+i),tile,record[1]);
                results[i]=plan.evaluate(w,first+i,q.game_seed,nullptr,tile,record[2],
                                         do_rivers ? 3 : do_wonders ? 7 : -1);
                if (results[i].rejected==-1) worlds[i].emplace(std::move(w));
            });
        };
        auto prepare=[&](Chunk& chunk,bool river) {
            chunk.active.clear();
            for (int i=chunk.lo;i<chunk.hi;++i)
                if (results[i].rejected==-1) chunk.active.push_back(i);
            int n=int(chunk.active.size());
            if (!n) return;
            int words=river ? (tiles+7)/8+2 : do_rivers ? tiles/4+1 : tiles/2;
            chunk.input.resize(n*words);
            workers.each(n,[&](int j) {
                int i=chunk.active[j];
                int saved=do_rivers ? slot(i)*(stride/4) : -1;
                detail::BatchItem::pack_post(*worlds[i],river,chunk.input.data()+j*words,saved);
            });
        };
        auto launch=[&](const Chunk& chunk,bool river) {
            int n=int(chunk.active.size());
            if (!n) return;
            terrain_device->submit_post(river,n,chunk.input);
            (river ? stats.river_maps : stats.candidate_maps)+=n;
            stats.post_upload+=chunk.input.size()*4;
        };
        auto account=[&](const detail::PostResults& rows,int n,bool river) {
            stats.post_readback+=(rows.meta.size()+rows.data.size())*4;
            for (int j=0;j<n;++j) {
                if (q.fused()) {
                    int reason=rows.rejected(j) ? int(rows.meta[1+3*j]) : -1;
                    if (reason==0) {++stats.river_rejected;continue;}
                    ++stats.feature_maps;
                    ++stats.candidate_maps;
                    if (reason==1) {++stats.candidate_rejected;continue;}
                    ++stats.placement_maps;
                    if (reason==2) ++stats.placement_rejected;
                    if (reason==3) ++stats.gpu_region_rejected;
                } else if (rows.rejected(j)) ++(river ? stats.river_rejected : stats.candidate_rejected);
            }
        };
        auto collect=[&](const Chunk& chunk,bool river) {
            if (chunk.active.empty()) return;
            terrain_device->collect_post(post);
            account(post,int(chunk.active.size()),river);
        };
        auto resume=[&](const Chunk& chunk,bool river) {
            if (chunk.active.empty()) return;
            workers.each(int(chunk.active.size()),[&](int j) {
                int i=chunk.active[j];
                if (post.rejected(j)) {
                    bool by_river=river && (!q.fused() || !post.meta[1+3*j]);
                    results[i]={{},by_river ? 4 : plan.wonders};
                } else {
                    auto& w=*worlds[i];
                    if (q.fused()) detail::BatchItem::restore_resident(w,post.row(j),4);
                    else if (river) detail::BatchItem::restore_rivers(w,post.row(j),post.meta[3+3*j]);
                    else detail::BatchItem::restore_wonders(w,post.row(j));
                    results[i]=plan.evaluate(w,first+i,q.game_seed,nullptr,nullptr,0,
                                             river && do_wonders ? 7 : -1,
                                             q.fused() ? post.row(j) : std::span<const std::uint32_t>{});
                }
                if (results[i].rejected!=-1) worlds[i].reset();
            });
        };
        submit(first);
        while (terrain_device && first<end) {
            int size=int(std::min<std::int64_t>(end-first,capacity));
            try { terrain_device->collect(data); }
            catch (const std::exception& e) { fallback(e); break; }
            stats.terrain_maps+=size;
            stats.gpu_maps+=size;
            stats.gpu_rejected+=size-int(data.meta[1]);
            stats.readback_bytes+=data.metadata_bytes+data.data.size();
            if (first+size<end) submit(first+size);
            results.resize(size);
            a.lo=0;
            a.hi=size;
            if (q.whole()) {
                stats.device_maps+=size;
                const auto& rows=data.post;
                stats.river_maps+=data.meta[1];
                account(rows,int(data.meta[1]),true);
                // Each retry window stages a full batch of fixed-size headers,
                // even when the host can skip parsing most of those entries.
                stats.post_readback+=data.post_header_bytes-rows.meta.size()*4;
                const unsigned prefix=1+tiles/2;
                workers.each(size,[&](int i) {
                    int m=slot(i);
                    if (m<0) {results[i]={{},1};return;}
                    if (rows.rejected(m)) {
                        results[i]={{},rows.meta[1+3*m] ? plan.wonders : 4};
                        return;
                    }
                    auto row=rows.row(m);
                    if (row.size()<prefix+8) throw std::runtime_error("short GPU device record");
                    auto tile=reinterpret_cast<const std::uint8_t*>(row.data());
                    auto record=data.meta.data()+2+3*i;
                    auto w=detail::BatchItem::restore_plots(q,static_cast<std::uint32_t>(first+i),tile,record[1]);
                    results[i]=plan.evaluate(w,first+i,q.game_seed,nullptr,tile,record[2],-1,
                                             row.subspan(prefix),row.subspan(stride/4,prefix-stride/4));
                });
            } else if (!do_rivers && !do_wonders) {
                begin(a);
            } else {
                worlds.resize(size);
                // Avoid splitting short tails that cannot fill the workers.
                if (size>=std::max(32,4*q.threads)) a.hi=(size+1)/2;
                b.lo=a.hi;
                b.hi=size;
                begin(a);
                prepare(a,do_rivers);
                launch(a,do_rivers);
                if (b.lo<b.hi) begin(b);
                prepare(b,do_rivers);
                collect(a,do_rivers);
                launch(b,do_rivers);
                resume(a,do_rivers);
                if (do_rivers && do_wonders) prepare(a,false);
                collect(b,do_rivers);
                if (do_rivers && do_wonders) launch(a,false);
                resume(b,do_rivers);
                if (do_rivers && do_wonders) {
                    prepare(b,false);
                    collect(a,false);
                    launch(b,false);
                    resume(a,false);
                    collect(b,false);
                    resume(b,false);
                }
            }
            publish();
        }
    }
    if (device && !saved) {
        // Two host slots share one upload and one readback. Keep a single D3D
        // context on this thread and consume results strictly in seed order.
        using Slot=std::vector<detail::BatchItem>;
        Slot current, next;
        auto length=[&](std::int64_t seed) {
            return int(std::min<std::int64_t>(capacity,end-seed));
        };
        auto prepare=[&](Slot& slot, std::int64_t seed) {
            int size=length(seed);
            slot.resize(size);
            if (size) workers.each(size,[&](int i) {
                slot[i].prepare(q,static_cast<std::uint32_t>(seed+i),packets.data()+i*layers);
            });
        };
        auto submit=[&](const Slot& slot) {
            try { device->submit(std::span(packets).first(slot.size()*layers)); }
            catch (const std::exception& e) { fallback(e); }
        };
        prepare(current,first);
        submit(current);
        if (device) prepare(next,first+std::int64_t(current.size()));
        while (device && first<end) {
            int size=int(current.size());
            try { device->collect(std::span(outputs).first(size*layers)); }
            catch (const std::exception& e) {
                fallback(e);
                break;
            }
            stats.gpu_maps+=size;
            if (!next.empty()) submit(next);
            // While the GPU runs B, finish A and reuse each A entry for C.
            // Combining these two CPU passes avoids a barrier on slow maps.
            const auto following=first+size+std::int64_t(next.size());
            int refill=device ? length(following) : 0;
            results.resize(size);
            workers.each(size,[&](int i) {
                {
                    auto w=current[i].finish(q,outputs.data()+i*layers);
                    results[i]=plan.evaluate(w,first+i,q.game_seed,nullptr);
                }
                current[i]=detail::BatchItem{};
                if (i<refill)
                    current[i].prepare(q,static_cast<std::uint32_t>(following+i),packets.data()+i*layers);
            });
            publish();
            current.resize(refill);
            current.swap(next);
        }
    }
    // On a recoverable device error first still points at the earliest
    // unprocessed seed. No predicates or callbacks are repeated.
    while (first<end) {
        int size=int(std::min<std::int64_t>(q.games>1 ? std::min(q.batch_size,q.threads*64) : q.threads*64,end-first));
        results.resize(size);
        workers.each(size,[&](int i) {
            auto seed=saved ? q.first : first+i;
            auto game=saved ? first+i : q.game_seed;
            World w=saved ? *saved : cpu(seed);
            if (saved) w.reroll(static_cast<std::uint32_t>(game),q.setup);
            results[i]=plan.evaluate(w,seed,game,starts ? &*starts : nullptr,
                                     nullptr,0,-1,{},{},fixed_tiles ? &*fixed_tiles : nullptr);
        });
        publish();
    }
    return stats;
}

void scan_paititi(const Search& q, const std::function<void(const Hit&)>& emit) {
    auto query=q;
    query.wonder=World::paititi;
    scan_seeds(query,emit);
}
} // namespace civseed
