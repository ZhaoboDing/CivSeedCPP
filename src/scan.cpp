#include "batch.hpp"
#include "regions.hpp"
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

struct Result {
    std::optional<Hit> hit;
    int rejected=0;
};

#ifdef CIVSEED_TERRAIN_GPU
// New scripts were measured with 256-map batches. Restrict automatic
// selection to profiles with a >10% gain in the 4096-seed benchmark.
// See benchmarks/TERRAIN.md for cold-start costs and explicit overrides.
bool prefer_extended_terrain(const Search& q) {
    if (q.count<4096 || q.batch_size<256) return false;
    if (q.options.script==Script::mirror) return q.options.size==MapSize::tiny;
    if (q.options.size!=MapSize::standard) return false;
    switch (q.options.script) {
    case Script::continents_islands: case Script::seven_seas: case Script::archipelago:
    case Script::fractal: case Script::island_plates: case Script::primordial:
    case Script::small_continents: case Script::splintered_fractal: case Script::terra:
    case Script::tilted_axis: case Script::wetlands: case Script::shuffle:
        return true;
    default: return false;
    }
}

#endif

struct Plan {
    const Search& q;
    std::array<std::vector<const StageFilter*>,std::size(World::stages)> filters;
    int checkpoint=stage_index("resources");
    const int wonders=stage_index("wonders"), starts=stage_index("starts");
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
    Result evaluate(World& world, std::int64_t seed, std::int64_t game, detail::StartCache* cache,
                    const std::uint8_t* packed=nullptr,std::uint32_t base_draws=0) const {
        Grid tiles;
        int index=stage_index(world.stage());
        Hit hit{seed,game,{},-1,-1,0,0};
        do {
            if (index==1 && (!packed || !filters[0].empty()) && !terrain_ok(world)) return {{},1};
            for (auto filter:filters[index])
                if (!filter->accept(world)) return {{},index};
            if (q.wonder>=0 && index==std::max(wonders,q.vary_game ? checkpoint : 0)) {
                for (int i=0;i<world.N;++i) if (world.feature[i]==q.wonder) tiles.push_back(i);
                if (tiles.empty()) return {{},wonders};
            }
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
                if (filters.back().empty()) break;
            }
            ++index;
            if (packed && index==1) detail::BatchItem::restore_base(world,packed,base_draws);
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
    if (vary_game && setup.fixed) throw std::invalid_argument("scan-games requires a random roster");
    if (threads < 1 || threads > 256 || max_distance < 0 || min_horses < 0 || min_iron < 0)
        throw std::invalid_argument("expected 1..256 threads and nonnegative filters");
    if (min_land<0 || min_hills<0 || min_mountains<0 ||
        std::any_of(min_terrain.begin(),min_terrain.end(),[](int n){return n<0;}))
        throw std::invalid_argument("negative terrain threshold");
    if (backend==Backend::terrain && vary_game)
        throw std::invalid_argument("terrain backend requires scan, not scan-games");
    if (batch_size<1 || batch_size>512) throw std::invalid_argument("expected batch size 1..512");
    if (wonder!=-1 && !World::wonder(wonder)) throw std::invalid_argument("invalid natural wonder ID");
    if (wonder==-1 && (max_distance!=65535 || min_horses || min_iron))
        throw std::invalid_argument("distance and adjacent resources require a wonder");
    for (const auto& filter:filters) {
        stage_index(filter.stage);
        if (!filter.accept) throw std::invalid_argument("empty stage predicate");
    }
}

ScanStats scan_seeds(const Search& q, const std::function<void(const Hit&)>& emit) {
    q.validate();
    Plan plan(q);
    ScanStats stats;
    std::optional<World> saved;
    const int layers=q.options.script==Script::highlands ? 1 : 2;
    int capacity=q.vary_game ? 1 : std::min(q.batch_size,q.count);
    std::unique_ptr<detail::DeviceBatch> device;
    std::unique_ptr<detail::TerrainDevice> terrain_device;
    std::vector<detail::Packet> packets;
    std::vector<detail::Output> outputs;
    auto fallback=[&](const std::exception& error) {
        if (q.backend!=Backend::automatic) throw;
        terrain_device.reset();
        stats.fallback=error.what();
        device.reset();
    };
    // Only opt in automatically for workloads with measured end-to-end gains.
    // Explicit GPU remains available on every script and size.
    bool prefer_gpu=!q.vary_game && q.batch_size>=128 &&
        ((q.options.script==Script::lakes && q.options.size==MapSize::tiny && q.count>=8192) ||
         (q.options.script==Script::lakes && (q.options.size==MapSize::standard ||
          q.options.size==MapSize::huge) && q.count>=4096) ||
         ((q.options.script==Script::continents || q.options.script==Script::pangaea) && q.count>=4096));
    bool use_terrain=q.backend==Backend::terrain;
#ifdef CIVSEED_TERRAIN_GPU
    if (!q.vary_game && q.backend==Backend::automatic)
        use_terrain=prefer_extended_terrain(q);
    // With few Pangaea retries, ridge-only wins on the two smallest sizes.
    bool prefer_ridges=q.options.script==Script::pangaea && q.options.size<=MapSize::tiny;
    if (!q.vary_game)
        use_terrain|=q.backend==Backend::gpu ||
            (q.backend==Backend::automatic && prefer_gpu && !prefer_ridges);
#endif
    if (use_terrain) {
        try { terrain_device=detail::create_terrain(capacity,q,plan.filters[0].empty()); }
        catch (const std::exception& e) { fallback(e); }
    } else if (q.backend==Backend::gpu || q.backend==Backend::ridges || (q.backend==Backend::automatic && prefer_gpu)) {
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
        if (plan.checkpoint>plan.wonders && q.wonder>=0) {
            saved->run_until("wonders");
            if (std::find(saved->feature.begin(),saved->feature.end(),q.wonder)==saved->feature.end()) {
                stats.rejected[plan.wonders]=q.count;
                return stats;
            }
        }
        saved->run_until(World::stages[plan.checkpoint]);
    }
    std::optional<detail::StartCache> starts;
    if (saved && saved->stage()=="resources" && q.count>1) starts.emplace();
    Workers workers(std::min(q.threads,q.count));
    auto first=q.vary_game ? q.game_seed : q.first;
    const auto end=first+q.count;
    std::vector<Result> results;
    auto publish=[&] {
        for (const auto& result:results) {
            if (result.hit) {
                ++stats.matched;
                emit(*result.hit);
            } else ++stats.rejected[result.rejected];
        }
        first+=std::int64_t(results.size());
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
            workers.each(size,[&](int i) {
                auto record=data.meta.data()+2+3*i;
                if (!record[0]) {
                    results[i]={{},1};
                    return;
                }
                auto tile=data.data.data()+(record[0]-1)*tiles*(q.options.script==Script::mirror ? 2 : 1);
                auto w=detail::BatchItem::restore_plots(q,static_cast<std::uint32_t>(first+i),tile,record[1]);
                results[i]=plan.evaluate(w,first+i,q.game_seed,nullptr,tile,record[2]);
            });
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
        int size=int(std::min<std::int64_t>(q.threads*64,end-first));
        results.resize(size);
        workers.each(size,[&](int i) {
            auto seed=saved ? q.first : first+i;
            auto game=saved ? first+i : q.game_seed;
            World w=saved ? *saved : cpu(seed);
            if (saved) w.reroll(static_cast<std::uint32_t>(game),q.setup);
            results[i]=plan.evaluate(w,seed,game,starts ? &*starts : nullptr);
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
