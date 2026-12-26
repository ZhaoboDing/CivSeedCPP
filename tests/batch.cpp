#include "civseed/scan.hpp"
#include "../src/batch.hpp"
#include <atomic>
#include <fstream>
#include <iostream>
#include <optional>
#include <map>
#include <stdexcept>

using namespace civseed;
namespace {
void require(bool ok, const std::string& reason) {
    if (!ok) throw std::runtime_error(reason);
}

void same(const World& a,const World& b) {
    auto check=[&](bool ok,const char* label) {
        if (!ok) throw std::runtime_error(std::string(a.stage())+" "+label);
    };
    check(a.stage()==b.stage(),"stage");
    auto stream=[](const Random& x,const Random& y){return x.calls()==y.calls() && x.state()==y.state();};
    if (!stream(a.rng.map,b.rng.map)) throw std::runtime_error(std::string(a.stage())+
        " map RNG calls "+std::to_string(a.rng.map.calls())+" vs "+std::to_string(b.rng.map.calls()));
    check(stream(a.rng.game,b.rng.game),"game RNG");
    check(a.vegetation_land==b.vegetation_land,"vegetation land");
    check(a.players==b.players,"players");
    check(a.W==b.W && a.H==b.H,"dimensions");
    auto grid=[&](const Grid& x,const Grid& y,const char* label) {
        check(x.size()==y.size(),label);
        auto diff=std::mismatch(x.begin(),x.end(),y.begin());
        if (diff.first!=x.end()) throw std::runtime_error(std::string(a.stage())+" "+label+
            " at index "+std::to_string(diff.first-x.begin())+" expected "+std::to_string(*diff.first)+
            " actual "+std::to_string(*diff.second));
    };
    check(a.channels==b.channels,"river channels");
    grid(a.plots,b.plots,"plots");
    grid(a.terrain,b.terrain,"terrain");
    grid(a.area,b.area,"area");
    check(a.areas.size()==b.areas.size(),"area count");
    for (std::size_t i=0;i<a.areas.size();++i) {
        const auto& l=a.areas[i];
        const auto& r=b.areas[i];
        check(l.water==r.water && l.mountains==r.mountains && l.size==r.size &&
              l.rivers==r.rivers && l.flat_coast==r.flat_coast,"area metadata");
    }
    grid(a.continent,b.continent,"continent");
    grid(a.feature,b.feature,"feature");
    grid(a.water_size,b.water_size,"water size");
    grid(a.lowland,b.lowland,"lowland");
    grid(a.resource,b.resource,"resource");
    grid(a.resource_count,b.resource_count,"quantity");
    grid(a.starts,b.starts,"starts");
    grid(a.improvement,b.improvement,"improvement");
    for (int d=0;d<3;++d) {
        grid(a.river[d],b.river[d],"river");
        grid(a.flow[d],b.flow[d],"flow");
        grid(a.cliff[d],b.cliff[d],"cliff");
    }
}

// The oracle generates every map/game pair independently. No shared checkpoint,
// start cache, GPU-side culling, ring traversal or region code is involved.
using PairRow=std::array<std::int64_t,6>;
using PairRows=std::vector<PairRow>;

PairRows brute(const Search& q) {
    PairRows out;
    for (auto seed=q.first;seed<q.first+q.count;++seed) {
        for (auto game=q.game_seed;game<q.game_seed+q.games;++game) {
            auto w=World::generate(std::uint32_t(seed),std::uint32_t(game),q.setup,"starts",
                                   nullptr,q.resource_set,q.options);
            Grid targets;
            for (int i=0;i<w.N;++i) if (w.feature[i]==q.wonder && q.wonder>=0) targets.push_back(i);
            int p=w.starts[0];
            if (p<0 || (targets.empty() && q.wonder>=0)) continue;
            auto near=[&](int i) {
                int d=w.N;
                for (int t:targets) d=std::min(d,w.distance(t,i));
                return d;
            };
            int d=targets.empty() ? -1 : near(p);
            if (d>q.max_distance) continue;
            int horses=0,iron=0;
            for (int i=0;i<w.N;++i) if (near(i)==1) {
                horses+=w.resource[i]==42;
                iron+=w.resource[i]==43;
            }
            if (horses<q.min_horses || iron<q.min_iron) continue;
            bool ok=true;
            for (auto r:q.regions) {
                int count=0;
                for (int i=0;i<w.N;++i) {
                    int distance=r.anchor==RegionFilter::Anchor::start ? w.distance(i,p) : near(i);
                    auto v=r.layer==RegionFilter::Layer::feature ? w.feature[i] :
                           r.layer==RegionFilter::Layer::terrain ? w.terrain[i] : w.resource[i];
                    if (distance>0 && distance<=r.radius && v==r.id) ++count;
                }
                if (count<r.minimum) ok=false;
            }
            if (ok) out.push_back({seed,game,p,d,horses,iron});
        }
    }
    return out;
}

ScanStats check_pairs(const Search& q,const PairRows& expected) {
    PairRows hits;
    auto st=scan_seeds(q,[&](const Hit& h) {
        hits.push_back({h.seed,h.game_seed,h.start,h.distance,h.horses,h.iron});
    });
    std::int64_t total=st.matched;
    for (auto n:st.rejected) total+=n;
    require(total==std::int64_t(q.count)*q.games && st.fallback.empty(),"paired scan accounting");
    require(hits==expected,"pair mismatch on "+std::string(script_info(q.options.script).name)+
            " first="+std::to_string(q.first)+" expected="+std::to_string(expected.size())+
            " got="+std::to_string(hits.size()));
    return st;
}

// On this live map the Everest anchor is legal, but its neighbors are
// excluded by a previous wonder. Only the terrain reset survives.
void blocked_wonder(Backend backend) {
    Search q;
    q.first=344965;
    q.game_seed=1;
    q.count=1;
    q.setup.human="victoria";
    q.options.script=Script::continents;
    q.options.size=MapSize::standard;
    q.resource_set=ResourceSet::secret_societies;
    q.wonder=-1;
    q.backend=backend;
    auto ref=World::generate(344965,1,q.setup,"plots",nullptr,q.resource_set,q.options);
    int seen=0;
    for (auto stage:World::stages) q.filters.push_back({std::string(stage),[&](const World& w) {
        if (seen++) require(ref.advance(),"missing reference stage");
        same(ref,w);
        if (w.stage()=="cliffs") require(w.terrain[2369]==2,"original mountain");
        if (w.stage()=="wonders")
            require(w.terrain[2369]==World::grass && w.feature[2369]==-1,"failed wonder terrain reset");
        if (w.stage()=="fissures") require(w.rng.map.calls()==548869,"fissure shuffle");
        return true;
    }});
    const auto result=scan_seeds(q,[](const Hit& h){require(h.start==3375,"live Victoria start");});
    require(seen==int(std::size(World::stages)) && result.matched==1 && result.fallback.empty() &&
            (backend==Backend::cpu || result.placement_maps==1),"blocked wonder checkpoints");
    q.filters.clear();
    q.wonder=10;
    require(scan_seeds(q,[](const Hit&){}).matched==0,"failed placement counted as Everest");
}

void paired_cases(bool gpu) {
    blocked_wonder(gpu ? Backend::device : Backend::cpu);
    if (gpu) blocked_wonder(Backend::resident);
    // Mirror selected a one-tile wonder before the last center probe
    // cleared the required adjacent jungle (checked against Scout).
    {
        MapOptions options;
        options.script=Script::mirror;
        options.size=MapSize::tiny;
        options.world_age=options.temperature=options.sea_level=options.rainfall=options.resources=4;
        options.start=1;
        options.apocalypse=true;
        auto mirror=World::generate(-8,-4,{},"cliffs",nullptr,ResourceSet::secret_societies,options);
        require(mirror.terrain[1110]==World::grass && mirror.feature[1110]==39,"Mirror single-tile setter");
        for (int i : {1757,1817,1877}) {
            require(mirror.water(i) && mirror.continent[i]==30,"Mirror original lake continent");
            require(mirror.continent[i+25]==-1,"Mirror reflected water continent");
        }
        mirror.run_until("goodies");
        require(mirror.starts==Grid{622,637,1642,1657,1094,1125,569,1709,1102,1117},"Mirror live starts");
    }
    using A=RegionFilter::Anchor;
    using L=RegionFilter::Layer;
    Search q;
    q.setup.human="victoria";
    q.first=1113;
    q.game_seed=5;
    q.count=1;
    q.games=7;
    q.min_horses=1;
    q.max_distance=1;
    q.threads=6;
    q.batch_size=7;
    q.backend=gpu ? Backend::device : Backend::cpu;
    auto ref=brute(q);
    require(!ref.empty() && ref.front()[1]==5 && ref.front()[4]==1,"legendary horse missing");
    auto before=World::generate(1113,5,q.setup,"resources");
    require(before.resource[737]!=42,"legendary sample must gain a horse");
    check_pairs(q,ref);
    q.first=1223;
    q.game_seed=0;
    q.games=14;
    q.min_horses=0;
    q.regions={{A::wonder,1,L::resource,42,2},{A::start,1,L::feature,45,1}};
    ref=brute(q);
    require(ref.size()==1 && ref[0][1]==5 && ref[0][4]==2,"overlap double count");
    check_pairs(q,ref);
    q.first=760219;
    q.games=128;
    q.regions.clear();
    q.min_horses=5;
    ref=brute(q);
    require(ref.size()==67 && ref.front()==PairRow{760219,0,786,1,5,0},"five-horse regression");
    check_pairs(q,ref);
    auto fixed=q;
    fixed.vary_game=true;
    fixed.backend=Backend::cpu;
    fixed.count=q.games;
    fixed.games=1;
    check_pairs(fixed,ref);
    q.regions={{A::start,1,L::resource,42,1},{A::start,2,L::terrain,World::plains,1}};
    ref=brute(q);
    check_pairs(q,ref);
    q.min_horses=0;
    q.first=1099;
    q.count=29;
    q.game_seed=-2;
    q.games=5;
    q.max_distance=65535;
    q.regions={{A::wonder,2,L::resource,42,1},{A::start,3,L::terrain,3,1}};
    for (int start:{1,2,3}) {
        q.options.start=start;
        ref=brute(q);
        q.prune=false;
        check_pairs(q,ref);
        q.prune=true;
        check_pairs(q,ref);
    }
    q.regions={{A::start,2,L::terrain,World::deep,1}};
    q.wonder=-1;
    q.setup.human="LEADER_KUPE";
    q.resource_set=ResourceSet::secret_societies;
    q.options.script=Script::archipelago;
    q.count=8;
    q.first=-3;
    ref=brute(q);
    require(!ref.empty(),"no ocean sample");
    check_pairs(q,ref);
    q.regions.clear();
    q.games=2;
    q.count=3;
    q.game_seed=UINT32_MAX-1;
    check_pairs(q,brute(q));
    q.game_seed=UINT32_MAX;
    try {q.validate();}
    catch (const std::invalid_argument&) {return;}
    throw std::runtime_error("game seed overflow accepted");
}

// Exercise the shared resources checkpoint and both post-reroll stages. A
// single worker makes the checkpoint callbacks deterministic for comparison.
void paired_sweep() {
    int profiles=0,pairs=0,checked=0,pruned=0,matches=0;
    std::int64_t tiles=0;
    for (const auto& info:scripts) for (const auto& size:sizes) {
        Search q;
        q.options.script=parse_script(info.name);
        if (q.options.script==Script::mirror && size.name!="tiny") continue;
        q.options.size=parse_size(size.name);
        q.options.start=q.options.script==Script::mirror ? 1 : 1+profiles%3;
        q.options.temperature=q.options.world_age=q.options.sea_level=4;
        q.options.rainfall=q.options.resources=4;
        q.options.apocalypse=true;
        q.resource_set=ResourceSet::secret_societies;
        q.backend=Backend::device;
        q.first=441100;
        q.count=3;
        q.game_seed=-1;
        q.games=4;
        q.batch_size=2;
        q.wonder=-1;
        std::optional<World> ref;
        auto compare=[&](const World& w) {
            if (w.stage()=="resources") {
                ref=World::generate(unsigned(q.first+checked/q.games),unsigned(q.game_seed+checked%q.games),
                                    q.setup,"resources",nullptr,q.resource_set,q.options);
            } else require(ref && ref->advance(),"paired checkpoint");
            try {same(*ref,w);}
            catch (const std::exception& e) {
                throw std::runtime_error(std::string(info.name)+" "+std::string(size.name)+" pair "+
                                         std::to_string(checked)+" "+e.what());
            }
            if (w.stage()=="goodies") {++checked;tiles+=w.N;}
            return true;
        };
        checked=0;
        q.filters={{"resources",compare},{"starts",compare},{"goodies",compare}};
        auto st=scan_seeds(q,[](const Hit&){});
        require(checked==q.count*q.games && st.device_maps==q.count,"missing paired tiles");
        pairs+=checked;
        // Compare GPU prefilter and pool tests with an unpruned CPU search.
        q.filters.clear();
        q.first=710000;
        q.wonder=World::paititi;
        q.setup.human=profiles%4==0 ? "random" : "victoria";
        q.count=129;
        q.threads=12;
        q.batch_size=64;
        q.games=3;
        q.min_horses=profiles%2;
        q.min_iron=1-q.min_horses;
        using A=RegionFilter::Anchor;
        using L=RegionFilter::Layer;
        if (profiles%3==0) q.regions={{A::wonder,2,L::terrain,World::plains,1}};
        if (profiles%3==1) q.regions={{A::wonder,3,L::feature,World::forest,1}};
        if (profiles%3==2) q.regions={{A::wonder,4,L::resource,42,1}};
        q.backend=Backend::cpu;
        q.prune=false;
        PairRows want;
        scan_seeds(q,[&](const Hit& h){want.push_back({h.seed,h.game_seed,h.start,h.distance,h.horses,h.iron});});
        q.prune=true;
        auto cpu=check_pairs(q,want);
        q.backend=Backend::device;
        auto gpu=check_pairs(q,want);
        require(cpu.rejected==gpu.rejected && gpu.device_maps==q.count,"region stage mismatch "+
                std::string(info.name)+" "+std::string(size.name));
        pruned+=gpu.gpu_region_rejected;
        matches+=int(want.size());
        if (++profiles%12==0) std::cout<<profiles<<" profiles"<<std::endl;
    }
    require(profiles==103 && pruned>0 && matches>0,"weak regional sweep");
    std::cout<<profiles<<" profiles, "<<pairs<<" pairs, "<<tiles<<" tiles, "<<pruned
             <<" GPU region rejects, "<<matches<<" matches, zero differences\n";
}

void matrix(const char* path) {
    std::ifstream input(path);
    std::string script,size,hash;
    unsigned seed;
    int maps=0, tiles=0, starts=0;
    while (input>>script>>size>>seed>>hash) {
        Search q;
        q.first=seed;
        q.game_seed=seed-1;
        q.wonder=-1;
        q.options.size=parse_size(size);
        q.options.script=parse_script(script);
        if (q.options.script==Script::mirror) q.options.start=1;
        q.backend=Backend::gpu;
        q.resource_set=ResourceSet::secret_societies;
        // One live-reference case, then three seeds with random options.
        for (int variant=0;variant<2;++variant) {
            if (variant) {
                q.first+=200000;
                q.options.temperature=q.options.rainfall=q.options.world_age=4;
                q.options.resources=q.options.sea_level=4;
                q.options.apocalypse=true;
                q.options.start=2;
                q.resource_set=ResourceSet::standard;
            }
            q.count=variant ? 3 : 1;
            q.batch_size=1; // force both slot reuse and overlapping dispatch for three seeds
            q.filters.clear();
            int completed=0;
            std::optional<World> reference;
            for (auto stage:World::stages) {
                q.filters.push_back({std::string(stage),[&](const World& actual) {
                    auto s=static_cast<std::uint32_t>(q.first+completed);
                    if (actual.stage()=="plots")
                        reference=World::generate(s,static_cast<std::uint32_t>(q.game_seed),q.setup,
                                                  "plots",nullptr,q.resource_set,q.options);
                    else reference->advance();
                    try { same(*reference,actual); }
                    catch (const std::exception& e) {
                        throw std::runtime_error(script+" "+size+" "+std::to_string(s)+" "+e.what());
                    }
                    if (actual.stage()=="goodies") {
                        ++completed;
                        ++maps;
                        tiles+=actual.N;
                        starts+=int(actual.starts.size());
                    }
                    return true;
                }});
            }
            auto stats=scan_seeds(q,[](const Hit&){});
            require(completed==q.count && stats.gpu_maps==q.count,"incomplete GPU comparison");
        }
    }
    require(input.eof() && maps==416,"incomplete profiles");
    std::cout<<maps<<" maps, "<<tiles<<" tiles, "<<starts<<" starts, 14 stages, zero differences\n";
}

// Compare the cached, parallel search with independent rerolls directly from
// the resource checkpoint. Identify workers' games by both RNG state and draws.
void cached_starts() {
    int compared=0;
    bool with_kupe=false, without_kupe=false;
    for (auto script:{Script::lakes,Script::archipelago,Script::mirror,Script::terra}) {
        for (int start:{1,2,3}) {
            if (script==Script::mirror && start==3) continue;
            Search q;
            q.vary_game=true;
            q.first=100011;
            q.count=64;
            q.threads=6;
            q.wonder=-1;
            q.options.script=script;
            q.options.start=start;
            if (script!=Script::mirror) q.options.size=MapSize::standard;
            if (start!=2) q.resource_set=ResourceSet::secret_societies;
            auto base=World::generate(static_cast<std::uint32_t>(q.first),0,q.setup,"resources",
                                      nullptr,q.resource_set,q.options);
            using Key=std::pair<std::uint32_t,std::uint64_t>;
            std::map<Key,int> seeds;
            for (int game=0;game<q.count;++game) {
                auto rng=base.rng.game.restarted(game);
                auto players=resolve_players(rng,q.setup,q.options.size);
                if (script==Script::archipelago) {
                    bool kupe=std::any_of(players.majors.begin(),players.majors.end(),
                                         [](auto p){return p.leader=="LEADER_KUPE";});
                    with_kupe|=kupe;
                    without_kupe|=!kupe;
                }
                seeds.emplace(Key{rng.state(),rng.calls()},game);
            }
            std::atomic<int> checked=0;
            q.filters.push_back({"starts",[&](const World& actual) {
                auto ref=base;
                int game=seeds.at(Key{actual.rng.game.state(),actual.rng.game.calls()});
                ref.reroll(game,q.setup);
                ref.run_until("starts");
                same(ref,actual);
                ++checked;
                return true;
            }});
            scan_seeds(q,[](const Hit&){});
            require(checked==q.count,"incomplete start comparisons");
            compared+=checked;
        }
    }
    require(with_kupe && without_kupe,"expected both Kupe and non-Kupe rosters");
    std::cout<<compared<<" cached starts match independent rerolls\n";
}

// Pin every threshold to the exact count, then raise one by one tile.
// A passing base callback stops the search before expensive later stages.
void terrain_boundary(Backend backend) {
    Search q;
    q.first=100000;
    q.count=1;
    q.backend=backend;
    q.options.script=Script::pangaea;
    q.filters={{"base",[](const World&){return false;}}};
    auto w=World::generate(100000,0,q.setup,"base",nullptr,q.resource_set,q.options);
    for (int i=0;i<w.N;++i) {
        ++q.min_terrain[w.terrain[i]];
        q.min_land+=!w.water(i);
        q.min_hills+=w.is_hill(i);
        q.min_mountains+=w.is_mountain(i);
    }
    auto check=[&](bool pass) {
        std::atomic<int> visited=0;
        q.filters[0].accept=[&](const World&){++visited;return false;};
        auto stats=scan_seeds(q,[](const Hit&){});
        require(visited==int(pass) && stats.rejected[1]==1 &&
                stats.gpu_rejected==int(!pass && backend==Backend::terrain),"terrain boundary");
    };
    check(true);
    ++q.min_hills;check(false);--q.min_hills;
    ++q.min_mountains;check(false);--q.min_mountains;
    ++q.min_terrain[World::deep];check(false);
}

void terrain_matrix(bool extended=false,int post=0) {
    int maps=0,tiles=0,starts=0;
    int profiles=0;
    for (const auto& info:scripts) for (auto size:sizes) {
        Script script=parse_script(info.name);
        if (!post && (script>Script::pangaea)!=extended) continue;
        if (script==Script::mirror && size.name!="tiny") continue;
        ++profiles;
        for (int variant=extended ? 1 : 0;variant<(extended ? 2 : 3);++variant) {
            Search q;
            q.backend=post==3 ? Backend::device : post==2 ? Backend::resident : post ? Backend::pipeline : Backend::terrain;
            q.options.script=script;
            q.wonder=-1;
            q.first=variant ? -23 : 100000;
            q.game_seed=variant ? -4 : 42;
            q.options.size=parse_size(size.name);
            q.resource_set=ResourceSet::secret_societies;
            q.batch_size=13;
            q.count=extended ? 25 : 41;
            if (extended) q.first=-13;
            if (post) {
                // Force two overlapping ranges and an unsplit tail.
                q.count=35;
                q.batch_size=32;
            }
            if (variant) {
                q.options.world_age=q.options.temperature=q.options.sea_level=4;
                q.options.rainfall=q.options.resources=4;
                q.options.start=1;
                q.options.apocalypse=true;
            }
            if (variant==2) {
                // At low sea level the third field uses percentile 99, including
                // cases where its threshold must be capped at 254.
                q.options.sea_level=1;
                q.first=931014;
            }
            int done=0;
            // A single worker visits seeds in order within each stage. Post
            // dispatch can suspend multiple maps at the same checkpoint.
            std::vector<std::optional<World>> references(q.count);
            for (auto stage:World::stages) q.filters.push_back({std::string(stage),[&,seen=0](const World& w) mutable {
                auto seed=static_cast<std::uint32_t>(q.first+seen);
                auto& reference=references.at(seen++);
                if (w.stage()=="plots")
                    reference=World::generate(seed,static_cast<std::uint32_t>(q.game_seed),q.setup,
                                              "plots",nullptr,q.resource_set,q.options);
                else reference->advance();
                try { same(*reference,w); }
                catch (const std::exception& e) {
                    throw std::runtime_error(std::string(script_info(script).name)+" "+std::string(size.name)+" seed "+std::to_string(seed)+" "+e.what());
                }
                if (w.stage()=="goodies") {
                    ++maps;
                    ++done;
                    tiles+=w.N;
                    starts+=int(w.starts.size());
                }
                return true;
            }});
            auto stats=scan_seeds(q,[](const Hit&){});
            require(done==q.count && stats.terrain_maps==done,"missing resident maps");
            if (post) require(stats.river_maps==done && stats.candidate_maps==(q.gpu_candidates() ? done : 0) &&
                              stats.fallback.empty(),"missing GPU post stages");
            if (post>=2) {
                int fused=done;
                require(stats.feature_maps==fused && stats.placement_maps==fused,"missing resident stages");
                require(stats.post_upload==(q.whole() ? 0ull : 4ull*done*((size.width*size.height+7)/8+2)),
                        "unexpected intermediate upload");
            }
            auto expected_bytes=std::uint64_t(done)*(12+(q.whole() ? 0 : size.width*size.height*(script==Script::mirror ? 2 : 1)))
                                +8*((done+q.batch_size-1)/q.batch_size);
            require(stats.upload_bytes==64u*done && stats.readback_bytes>=expected_bytes &&
                    (script!=Script::lakes || stats.readback_bytes==expected_bytes),
                    "unexpected transfer size");
        }
    }
    require(profiles==(post ? 103 : extended ? 85 : 18),"terrain profile coverage");
    std::cout<<profiles<<" profiles, "<<maps<<" resident maps, "<<tiles<<" tiles, "<<starts<<" starts, 14 stages, zero differences\n";
    if (extended) return;
    Search q;
    q.first=100000;
    q.count=257;
    q.threads=8;
    q.batch_size=64;
    q.min_land=1995;
    q.wonder=-1;
    std::vector<std::int64_t> expected,actual;
    auto cpu=scan_seeds(q,[&](const Hit& h){expected.push_back(h.seed);});
    q.backend=Backend::terrain;
    auto gpu=scan_seeds(q,[&](const Hit& h){actual.push_back(h.seed);});
    require(cpu.rejected==gpu.rejected && !expected.empty() && expected==actual &&
            gpu.gpu_rejected>0 && gpu.gpu_rejected==cpu.rejected[1],"compaction order");
    q.min_land=99999;
    auto none=scan_seeds(q,[](const Hit&){throw std::runtime_error("false positive");});
    require(none.gpu_rejected==q.count && none.readback_bytes==12u*q.count+40,"all rejected");
    q.min_land=0;
    q.min_terrain[World::coast]=99999;
    std::atomic<int> seen=0;
    q.filters={{"plots",[&](const World&){++seen;return true;}}};
    auto ordered=scan_seeds(q,[](const Hit&){});
    require(seen==q.count && ordered.gpu_rejected==0 && ordered.rejected[1]==q.count,
            "earlier predicate bypassed");
    q.filters.clear();
    q.batch_size=512;
    q.count=513;
    for (auto script:{Script::continents,Script::pangaea}) {
        q.options.script=script;
        q.options.world_age=q.options.sea_level=4;
        q.min_land=730;
        q.min_hills=130;
        q.min_mountains=22;
        q.min_terrain[World::coast]=300;
        q.min_terrain[World::plains+1]=30;
        q.backend=Backend::cpu;
        expected.clear(); actual.clear();
        auto cpu_stats=scan_seeds(q,[&](const Hit& h){expected.push_back(h.seed);});
        q.backend=Backend::terrain;
        auto gpu_stats=scan_seeds(q,[&](const Hit& h){actual.push_back(h.seed);});
        require(expected==actual && !expected.empty() && cpu_stats.rejected==gpu_stats.rejected &&
                gpu_stats.gpu_rejected>0 && gpu_stats.gpu_rejected==cpu_stats.rejected[1],
                "combined terrain filter or result order");
    }
}

// Compare even the candidates never picked by the placement RNG.
void candidate_rows() {
    int maps=0,tiles=0;
    constexpr int count=5;
    for (const auto& info:scripts) for (auto size:sizes) {
        Search q;
        q.backend=Backend::pipeline;
        q.game_seed=42;
        q.options.script=parse_script(info.name);
        if (q.options.script==Script::mirror) continue;
        q.options.size=parse_size(size.name);
        q.options.temperature=q.options.world_age=q.options.sea_level=q.options.rainfall=4;
        q.wonder=-1;
        auto device=detail::create_terrain(count,q,false);
        // Feed the compact edits to real resident payloads. The slot
        // order is determined on the GPU and can differ from seed order.
        std::array<detail::TerrainSeed,count> seeds;
        for (int i=0;i<count;++i) seeds[i]=detail::BatchItem::terrain_seed(q,700023+i,0);
        device->submit(seeds);
        std::vector<World> worlds;
        for (int i=0;i<count;++i)
            worlds.push_back(World::generate(700023+i,42,q.setup,"volcanoes",nullptr,q.resource_set,q.options));
        detail::TerrainResults data;
        device->collect(data);
        require(data.meta[1]==count,"missing resident terrain");
        detail::PostResults rows;
        int n=size.width*size.height;
        for (bool river:{true,false}) {
            int stride=river ? (n+7)/8+2 : n/4+1;
            std::vector<std::uint32_t> input(count*stride);
            for (int i=0;i<count;++i) {
                if (!river) worlds[i].run_until("cliffs");
                int slot=int(data.meta[2+3*i])-1;
                detail::BatchItem::pack_post(worlds[i],river,input.data()+i*stride,slot*(n/4));
            }
            device->post(river,count,input,rows);
        }
        for (int i=0;i<count;++i) {
            auto& w=worlds[i];
            auto key=std::string(info.name)+" "+std::string(size.name)+" "+std::to_string(700023+i);
            require(!rows.rejected(i) && !rows.row(i).empty(),key+" missing row");
            Grid a,b;
            auto cpu=detail::wonder_candidates(w,{},a);
            auto gpu=detail::wonder_candidates(w,rows.row(i),b);
            require(a==b,key+" ice");
            for (unsigned k=0;k<cpu.size();++k)
                require(cpu[k]==gpu[k],key+" candidate list "+std::to_string(k));
            ++maps;
            tiles+=w.N;
        }
    }
    require(maps==count*102,"candidate coverage");
    std::cout<<maps<<" candidate maps, "<<tiles<<" tiles, 34 rules, zero differences\n";
}

// Exercise full queues, duplicate boundary seeds, unwrapped poles, isolated
// islands and the two volcano passes with a full batch and a short tail.
void geology_matrix() {
    int maps=0,tiles=0;
    for (auto script:{Script::lakes,Script::continents,Script::archipelago,Script::inlandsea,
                     Script::primordial,Script::pangaea}) for (int variant=0;variant<3;++variant) {
        Search q;
        q.first=variant==0 ? 100000 : variant==1 ? 0xfffffeffll : 18340510;
        q.count=257;
        q.batch_size=256;
        q.threads=1;
        q.backend=Backend::device;
        q.wonder=-1;
        q.options.script=script;
        q.options.size=variant==0 ? MapSize::standard : MapSize::huge;
        q.options.apocalypse=variant==1;
        q.options.world_age=variant==0 ? 1 : variant==1 ? 4 : 3;
        q.options.sea_level=variant==0 ? 2 : variant==1 ? 1 : 3;
        q.resource_set=ResourceSet::secret_societies;
        int checked=0;
        std::optional<World> cpu;
        auto compare=[&](const World& w) {
            auto seed=std::uint32_t(q.first+checked);
            if (w.stage()=="continents")
                cpu=World::generate(seed,std::uint32_t(q.game_seed),q.setup,"continents",nullptr,q.resource_set,q.options);
            else cpu->advance();
            try {same(*cpu,w);}
            catch (const std::exception& e) {
                throw std::runtime_error(std::string(script_info(script).name)+" variant "+std::to_string(variant)+
                                         " seed "+std::to_string(seed)+" "+e.what());
            }
            if (w.stage()=="continents") return true;
            ++checked;
            tiles+=w.N;
            return false;
        };
        q.filters={{"continents",compare},{"volcanoes",compare}};
        auto stats=scan_seeds(q,[](const Hit&){throw std::runtime_error("geology stop missed");});
        require(checked==q.count && stats.rejected[3]==checked && stats.placement_maps==checked &&
                !stats.post_upload && stats.fallback.empty(),"incomplete GPU geology matrix");
        maps+=checked;
    }
    std::cout<<maps<<" geology maps, "<<tiles<<" tiles, both stages and RNG match\n";
}

// Lose the second batch before or after submission. Only uncommitted seeds
// should be replayed, and user predicates should execute exactly once.
template<bool OnSubmit>
struct LostDevice final : detail::TerrainDevice {
    std::unique_ptr<detail::TerrainDevice> inner;
    int batches=0;
    explicit LostDevice(std::unique_ptr<detail::TerrainDevice> d) : inner(std::move(d)) {}
    void submit(std::span<const detail::TerrainSeed> seeds) override {
        if (++batches==2 && OnSubmit) throw std::runtime_error("test submit loss");
        inner->submit(seeds);
    }
    void collect(detail::TerrainResults& out) override {
        if (batches==2) throw std::runtime_error("test collect loss");
        inner->collect(out);
    }
    void submit_post(bool,int,std::span<const std::uint32_t>) override {
        throw std::runtime_error("unexpected intermediate dispatch");
    }
    void collect_post(detail::PostResults&) override {throw std::runtime_error("unexpected intermediate read");}
    static std::unique_ptr<detail::TerrainDevice> create(int capacity,const Search& q,bool filter) {
        require(q.whole() || q.backend==Backend::terrain,"unexpected recovery backend");
        return std::make_unique<LostDevice>(detail::create_terrain(capacity,q,filter));
    }
};

void auto_policy() {
    Search q;
    q.backend=Backend::automatic;
    q.options.script=Script::pangaea;
    q.options.size=MapSize::duel;
    q.threads=16;
    auto expect=[&](Backend b){require(detail::auto_backend(q)==b,"unexpected automatic backend");};
    q.count=4095;
    expect(Backend::cpu);
    q.count=4096;
    q.batch_size=127;
    expect(Backend::cpu);
    q.batch_size=128;
    expect(Backend::ridges);
    q.batch_size=256;
    expect(Backend::device);
    q.vary_game=true;
    expect(Backend::cpu);
    q.vary_game=false;
    q.options.script=Script::tilted_axis;
    expect(Backend::terrain);
    q.threads=4;
    expect(Backend::device);
    q.threads=16;
    q.min_river_tiles=1;
    expect(Backend::device);
    q.min_river_tiles=0;
    q.options.size=MapSize::standard;
    expect(Backend::device);
    q.options.script=Script::highlands;
    q.options.size=MapSize::tiny;
    expect(Backend::cpu);
    q.count=8192;
    expect(Backend::device);
    q.options.size=MapSize::duel;
    expect(Backend::cpu);
    q.count=32768;
    expect(Backend::device);
}

void auto_recovery(bool terrain) {
    Search q;
    q.options.script=terrain ? Script::tilted_axis : Script::lakes;
    q.options.size=MapSize::tiny;
    q.count=4099;
    q.first=100000;
    q.batch_size=256;
    q.threads=terrain ? 16 : 12;
    std::atomic<int> visited=0;
    if (!terrain) {
        q.min_river_tiles=100;
        q.filters={{"volcanoes",[&](const World&){++visited;return true;}}};
    }
    using Rows=std::vector<std::pair<std::int64_t,int>>;
    Rows reference,actual;
    auto cpu=scan_seeds(q,[&](const Hit& h){reference.emplace_back(h.seed,h.start);});
    require(visited==(terrain ? 0 : q.count) && !reference.empty(),"weak recovery sample");
    q.backend=Backend::automatic;
    auto fail=[](int,const Search&,bool)->std::unique_ptr<detail::TerrainDevice> {
        throw std::runtime_error("test setup failure");
    };
    for (auto factory:{+fail,&detail::create_terrain,&LostDevice<true>::create,&LostDevice<false>::create}) {
        visited=0;
        actual.clear();
        auto stats=detail::scan_with_factory(q,[&](const Hit& h){actual.emplace_back(h.seed,h.start);},factory);
        int maps=factory==+fail ? 0 : factory==&detail::create_terrain ? q.count : q.batch_size;
        require(actual==reference && cpu.rejected==stats.rejected && visited==(terrain ? 0 : q.count),
                "automatic fallback reordered, dropped or replayed seeds");
        require(stats.device_maps==(terrain ? 0 : maps) && stats.terrain_maps==maps && stats.gpu_maps==maps && !stats.post_upload &&
                stats.fallback.empty()==(maps==q.count),"incorrect device accounting");
    }
    if (!terrain) {
        // The first batch is committed before the simulated device loss.
        // Exercise a surviving five-horse map on the CPU continuation.
        Search nested;
        nested.setup.human="victoria";
        nested.first=759900;
        nested.count=4096;
        nested.games=6;
        nested.threads=12;
        nested.backend=Backend::automatic;
        nested.min_horses=5;
        nested.max_distance=1;
        PairRows ordered,after;
        auto run=[&](detail::TerrainFactory factory,PairRows& out) {
            return detail::scan_with_factory(nested,[&](const Hit& h){
                out.push_back({h.seed,h.game_seed,h.start,h.distance,h.horses,h.iron});
            },factory);
        };
        auto a=run(detail::create_terrain,ordered);
        auto b=run(LostDevice<false>::create,after);
        require(!ordered.empty() && after==ordered && a.rejected==b.rejected &&
                b.device_maps==256 && !b.fallback.empty(),"paired recovery");
    }
    q.backend=terrain ? Backend::terrain : Backend::device;
    try {detail::scan_with_factory(q,[](const Hit&){},LostDevice<true>::create);}
    catch (const std::runtime_error& e) {
        require(std::string_view(e.what())=="test submit loss","wrong explicit device error");
        return;
    }
    throw std::runtime_error("explicit device loss was hidden");
}

// Long-form hardware check. Worker scheduling is deliberately unconstrained.
// Identify a map at its first checkpoint by advancing each possible seed by
// the reported number of draws. Check uniqueness and final output order too.
void device_sweep(int first,int count) {
    require(first>=0 && count>0 && count<=1024,"invalid sweep range");
    int profiles=0,maps=0;
    std::int64_t tiles=0,starts=0;
    for (const auto& info:scripts) for (const auto& size:sizes) {
        Search q;
        q.options.script=parse_script(info.name);
        if (q.options.script==Script::mirror && size.name!="tiny") continue;
        q.options.size=parse_size(size.name);
        q.backend=Backend::device;
        q.first=first;
        q.game_seed=-175123;
        q.count=count;
        q.batch_size=256;
        q.threads=16;
        q.wonder=-1;
        q.options.temperature=q.options.world_age=q.options.sea_level=4;
        q.options.rainfall=q.options.resources=4;
        q.options.start=1;
        q.options.apocalypse=true;
        q.resource_set=ResourceSet::secret_societies;
        std::vector<std::atomic<int>> seen(count);
        std::vector<int> expected(count,-1);
        std::atomic<int> finished=0,positions=0;
        auto compare=[&](const World& w) {
            thread_local std::optional<World> reference;
            thread_local int index=-1;
            if (w.stage()=="plots") {
                for (index=0;index<count;++index) {
                    Random probe(std::uint32_t(q.first+index));
                    detail::BatchItem::skip(probe,std::uint32_t(w.rng.map.calls()));
                    if (probe.state()==w.rng.map.state()) break;
                }
                require(index<count && ++seen[index]==1,"missing or duplicate GPU plot stream");
                reference=World::generate(std::uint32_t(q.first+index),std::uint32_t(q.game_seed),
                                          q.setup,"plots",nullptr,q.resource_set,q.options);
            } else {
                require(reference && reference->advance(),"lost CPU checkpoint");
            }
            try {same(*reference,w);}
            catch (const std::exception& e) {
                throw std::runtime_error(std::string(info.name)+" "+std::string(size.name)+" seed "+
                                         std::to_string(q.first+index)+" "+e.what());
            }
            if (w.stage()=="goodies") {
                expected[index]=reference->starts[0];
                positions+=int(w.starts.size());
                ++finished;
                reference.reset();
            }
            return true;
        };
        for (auto stage:World::stages) q.filters.push_back({std::string(stage),compare});
        int emitted=0;
        auto result=scan_seeds(q,[&](const Hit& h) {
            require(h.seed==q.first+emitted && h.start==expected[emitted],"sweep hit order or start");
            ++emitted;
        });
        require(finished==count && emitted==count && result.device_maps==count &&
                result.placement_maps==count && !result.post_upload && result.fallback.empty(),
                "incomplete hardware sweep");
        ++profiles;
        maps+=count;
        tiles+=std::int64_t(count)*size.width*size.height;
        starts+=positions;
        if (profiles%12==0) std::cout<<profiles<<" profiles completed"<<std::endl;
    }
    require(profiles==103,"sweep profile coverage");
    std::cout<<profiles<<" profiles, "<<maps<<" maps, "<<tiles<<" tiles, "<<starts
             <<" starts, 14 stages, zero differences\n";
}

void post_filters() {
    Search q;
    q.first=100000;
    q.options.script=Script::continents;
    q.options.size=MapSize::standard;
    q.resource_set=ResourceSet::secret_societies;
    q.count=129;
    q.batch_size=32;
    q.threads=8;
    q.wonder=20;
    q.min_river_tiles=430;
    std::vector<std::pair<std::int64_t,int>> expected;
    auto cpu=scan_seeds(q,[&](const Hit& h){expected.emplace_back(h.seed,h.distance);});
    require(!expected.empty() && cpu.rejected[4] && cpu.rejected[8],"weak post filter sample");
    for (auto backend:{Backend::rivers,Backend::candidates,Backend::pipeline,Backend::resident,Backend::device}) {
        q.backend=backend;
        std::vector<std::pair<std::int64_t,int>> actual;
        auto gpu=scan_seeds(q,[&](const Hit& h){actual.emplace_back(h.seed,h.distance);});
        require(actual==expected && gpu.rejected==cpu.rejected,"post filter order");
        int tiles=profile(q.options.size).width*profile(q.options.size).height;
        auto bytes=q.whole() ? 0ull : 4ull*(gpu.river_maps*((tiles+7)/8+2)+
            gpu.candidate_maps*(q.fused() ? 0 : q.gpu_rivers() ? tiles/4+1 : tiles/2));
        require(gpu.post_upload==bytes,"unexpected post upload");
        if (q.fused()) require(gpu.placement_rejected>0 &&
            gpu.placement_rejected+gpu.candidate_rejected==cpu.rejected[8] &&
            gpu.feature_maps==gpu.candidate_maps &&
            gpu.placement_maps==gpu.feature_maps-gpu.candidate_rejected,"resident survivor counts");
        require(gpu.river_rejected==(q.gpu_rivers() ? cpu.rejected[4] : 0),"river rejection count");
        require(q.gpu_candidates() ? gpu.candidate_rejected>0 &&
                gpu.candidate_maps==q.count-cpu.rejected[4] : !gpu.candidate_maps,"candidate rejection count");
    }
    std::atomic<int> seen=0;
    q.filters={{"wonders",[&](const World&){++seen;return true;}}};
    auto observed=scan_seeds(q,[](const Hit&){});
    require(seen==q.count-cpu.rejected[4] && !observed.candidate_rejected && !observed.placement_rejected &&
            observed.rejected==cpu.rejected,"wonder observer bypassed");
    for (auto stage:{"rivers","lakes","features","cliffs"}) {
        seen=0;
        q.filters={{stage,[&](const World&){++seen;return true;}}};
        auto earlier=scan_seeds(q,[](const Hit&){});
        require(seen==q.count-cpu.rejected[4] && earlier.rejected==cpu.rejected &&
                !earlier.candidate_rejected && !earlier.placement_rejected,"earlier observer bypassed");
    }
    for (auto stage:{"plots","base","continents","volcanoes"}) {
        seen=0;
        q.filters={{stage,[&](const World&){++seen;return true;}}};
        auto before=scan_seeds(q,[](const Hit&){});
        require(seen==q.count && before.rejected==cpu.rejected && !before.post_upload &&
                !before.river_rejected && !before.candidate_rejected && !before.placement_rejected,
                "device pre-river observer bypassed");
    }
    q.filters.clear();
    q.min_land=99999;
    auto empty=scan_seeds(q,[](const Hit&){throw std::runtime_error("unexpected terrain survivor");});
    require(empty.gpu_rejected==q.count && !empty.river_maps && !empty.post_upload,"empty device batch");
    q.min_land=0;
    q.min_river_tiles=99999;
    auto none=scan_seeds(q,[](const Hit&){throw std::runtime_error("unexpected river survivor");});
    require(none.river_rejected==q.count && !none.candidate_maps,"empty post batch");
    // Empty half, nonconsecutive slots in the other half, then a short tail.
    q.threads=1;
    q.min_river_tiles=0;
    q.min_land=900;
    q.wonder=-1;
    for (bool odd:{false,true}) {
        q.backend=Backend::cpu;
        auto run=[&](std::vector<std::int64_t>& hits) {
            q.filters={{"volcanoes",[&,i=0](const World&) mutable {
                int k=i++;
                return (k/16%2==int(odd)) && k%3!=1;
            }}};
            return scan_seeds(q,[&](const Hit& h){hits.push_back(h.seed);});
        };
        std::vector<std::int64_t> ref,hits;
        auto baseline=run(ref);
        for (auto backend:{Backend::resident,Backend::device}) {
            q.backend=backend;
            hits.clear();
            auto compact=run(hits);
            require(!ref.empty() && ref==hits && baseline.rejected==compact.rejected,"empty half or slot reuse");
        }
    }
}

void filters(Backend backend) {
    Search q;
    q.first=100000;
    q.game_seed=42;
    q.count=37;
    q.batch_size=7;
    q.threads=4;
    q.backend=backend;
    q.wonder=-1;
    std::atomic<int> seen=0;
    q.filters={{"starts",[&](const World&){++seen; return true;}},
               {"base",[](const World&){return false;}}};
    auto stats=scan_seeds(q,[](const Hit&){throw std::runtime_error("unexpected hit");});
    require(!seen && stats.rejected[1]==37,"early rejection");
    q.filters={{"goodies",[&](const World&){++seen; return true;}}};
    auto previous=q.first-1;
    stats=scan_seeds(q,[&](const Hit& h){require(h.seed==++previous && h.distance==-1,"ordered output");});
    require(seen==37 && stats.matched==37,"full output");
    q.wonder=6;
    q.max_distance=15;
    q.options.script=Script::continents;
    q.options.world_age=4;
    q.count=99;
    q.filters={{"starts",[](const World& w) {
        return std::count(w.resource.begin(),w.resource.end(),42)>=2;
    }}};
    std::vector<std::int64_t> expected,actual;
    for (int n=0;n<q.count;++n) {
        auto seed=q.first+n;
        auto w=World::generate(static_cast<std::uint32_t>(seed),42,q.setup,"goodies",nullptr,q.resource_set,q.options);
        if (w.starts[0]<0 || std::count(w.resource.begin(),w.resource.end(),42)<2) continue;
        for (int i=0;i<w.N;++i) if (w.feature[i]==6 && w.distance(i,w.starts[0])<=15) {
            expected.push_back(seed);
            break;
        }
    }
    scan_seeds(q,[&](const Hit& h){actual.push_back(h.seed);});
    require(!expected.empty() && actual==expected,"custom wonder and resources");
    q.count=37;
    q.options={};
    q.max_distance=65535;
    q.vary_game=true;
    q.first=1223;
    q.wonder=World::paititi;
    q.filters.clear();
    int count=0;
    auto result=scan_seeds(q,[&](const Hit& h){
        auto ref=World::generate(1223,42+count,q.setup);
        require(h.game_seed==42+count && h.start==ref.starts[0] && h.human==ref.players.majors[0],"reroll");
        ++count;
    });
    require(count==37 && result.gpu_maps==(backend==Backend::gpu ? 1 : 0),"checkpoint reuse");
    q.wonder=-1;
    q.min_river_tiles=99999;
    stats=scan_seeds(q,[](const Hit&){throw std::runtime_error("checkpoint river survivor");});
    require(stats.rejected[4]==q.count,"checkpoint river filter");
    q.min_river_tiles=0;
    q.filters={{"plots",[](const World& w){return w.players.majors[0].leader=="impossible";}}};
    stats=scan_seeds(q,[](const Hit&){});
    require(stats.rejected[0]==37,"checkpoint predicate");
    q.filters={{"starts",[](const World&)->bool{throw std::runtime_error("worker failure");}}};
    try { scan_seeds(q,[](const Hit&){}); }
    catch (const std::runtime_error& e) {
        require(std::string_view(e.what())=="worker failure","unexpected exception");
        return;
    }
    throw std::runtime_error("lost exception");
}
} // namespace

int main(int argc,char** argv) try {
    if (argc==2 && std::string_view(argv[1])=="--paired-sweep") {paired_sweep();return 0;}
    if (argc==2 && std::string_view(argv[1])=="--paired") {paired_cases(false);return 0;}
    if (argc==2 && std::string_view(argv[1])=="--paired-device") {paired_cases(true);return 0;}
    if (argc==2 && std::string_view(argv[1])=="--candidates") {
        candidate_rows();
        return 0;
    }
    if (argc==4 && std::string_view(argv[1])=="--device-sweep") {
        device_sweep(std::stoi(argv[2]),std::stoi(argv[3]));
        return 0;
    }
    if (argc==2 && std::string_view(argv[1])=="--recovery") {
        auto_policy();
        auto_recovery(false);
        auto_recovery(true);
        return 0;
    }
    if (argc==2 && std::string_view(argv[1])=="--geology") {
        geology_matrix();
        return 0;
    }
    if (argc==2 && std::string_view(argv[1])=="--device") {
        terrain_matrix(true,3);
        return 0;
    }
    if (argc==2 && std::string_view(argv[1])=="--resident") {
        terrain_matrix(true,2);
        return 0;
    }
    if (argc==2 && std::string_view(argv[1])=="--pipeline") {
        post_filters();
        terrain_matrix(true,true);
        return 0;
    }
    if (argc==2 && std::string_view(argv[1])=="--scripts") {
        terrain_matrix(true);
        return 0;
    }
    if (argc==2 && std::string_view(argv[1])=="--terrain") {
        terrain_matrix();
        terrain_boundary(Backend::terrain);
        return 0;
    }
    if (argc==2 && std::string_view(argv[1])=="--cache") {
        cached_starts();
        return 0;
    }
    if (argc==1) terrain_boundary(Backend::cpu);
    filters(argc==1 ? Backend::cpu : Backend::gpu);
    if (argc==2) matrix(argv[1]);
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
