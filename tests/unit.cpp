#include "civseed/world.hpp"
#include "civseed/order.hpp"
#include "../src/rings.hpp"

#include <future>
#include <iostream>
#include <numeric>
#include <stdexcept>

namespace {
using namespace civseed;

void check(bool ok, const char* description) {
    if (!ok) throw std::runtime_error(description);
}

template<class Error, class F>
void rejects(F f) {
    try { f(); } catch (const Error&) { return; }
    throw std::runtime_error("expected exception");
}

struct Capture final : Trace {
    std::vector<Draw> log;
    void record(const Draw& d) override { log.push_back(d); }
};

void streams() {
    Capture trace;
    Streams rng(UINT32_MAX, 0, &trace);
    rng.map.set_stage("bounds");
    constexpr std::int64_t bounds[] = {0, 1, -1, 65535, 65536, 65537, INT32_MIN, INT32_MAX, UINT32_MAX};
    constexpr int map_values[] = {0, 0, 9861, 59485, 0, 0, 0, 64830, 40799};
    constexpr int game_values[] = {0, 0, 42755, 54884, 0, 0, 0, 52508, 44889};
    for (std::size_t i = 0; i < std::size(bounds); ++i) {
        check(rng.map.get(bounds[i], "draw") == map_values[i], "map draw");
        check(rng.game.get(bounds[i], "draw") == game_values[i], "game draw");
        const auto& d = trace.log.at(2*i);
        check(d.stream == Stream::map && d.stage == "bounds" && d.label == "draw"
              && d.call == i+1 && d.bound == bounds[i] && d.effective == (bounds[i] & 65535)
              && d.result == map_values[i] && d.state == rng.map.state(), "map trace");
        check(trace.log.at(2*i+1).stream == Stream::game, "game trace");
    }
    check(trace.log.at(0).state == 3191464396u && trace.log.at(1).state == 12345, "zero draw");
    check(rng.map.state() == 2673909348u && rng.game.state() == 2941955441u, "final state");
}

void validation() {
    Random rng(1);
    rejects<std::invalid_argument>([&] { Fractal f(rng, {0,38,1}); });
    rejects<std::invalid_argument>([&] { Fractal f(rng, {60,38,1,0,8,6}); });
    Fractal f(rng, {60,38,1,0,4,6});
    rejects<std::invalid_argument>([&] { Fractal g(rng, {60,38,1,0,4,6}, &f); });
    rejects<std::invalid_argument>([&] { Fractal g(rng, {60,38,1}, &f); });
    rejects<std::invalid_argument>([&] { f.build_ridges(rng, {4,1,0,0}); });
    rejects<std::invalid_argument>([&] { f.build_ridges(rng, {4,1,-1,2}); });
    rejects<std::out_of_range>([&] { f.get_height(60,0); });
    rejects<std::out_of_range>([&] { f.get_height(1,-1); });
    check(f.height_from_percent(-1)==0 && f.height_from_percent(101)==255, "percent clamp");
    Fractal tiny(rng, {1,1,1,wrap_x|wrap_y,0,0});
    rejects<std::runtime_error>([&] { tiny.build_ridges(rng, {3,1,10,5}); });
}

void refinement_equivalence() {
    for (int ny:{5,6}) for (int flags:{0,1,2,3,8,17,33}) for (int grain:{0,3,4,5}) {
        Capture trace;
        Random a(0xfeed1234u,Stream::map,&trace), b(a.state());
        FieldSpec spec{84,54,grain,flags,7,ny};
        Fractal scalar(a,spec), fast(b,spec);
        check(std::ranges::equal(scalar.grid(),fast.grid()),"fractal interpolation and borders");
        check(trace.log.size()==b.calls() && a.state()==b.state(),"fractal RNG");
    }
}

void ordering_equivalence() {
    auto w=World::generate(100,1,PlayerSetup{},"plots");
    for (int n:{0,1,31,511,512,513,1023,3811,4095,4096,4097,6996,8192,8193}) {
        Grid pool(n);
        for (int i=0;i<n;++i) pool[i]=i%71;
        Grid shuffled=pool;
        auto expected=w.rng.map;
        w.shuffle(shuffled);
        for (int item:shuffled) {
            int k=expected.get(pool.size(),"");
            check(item==pool[k],"stable shuffle draw");
            pool.erase(pool.begin()+k);
        }
        check(w.rng.map.calls()==expected.calls() && w.rng.map.state()==expected.state(),"shuffle RNG");
    }
    for (int n:{1,2,3,4,11,62,127,400}) {
        std::vector<Ranked> rows;
        for (int i=0;i<n;++i) rows.push_back({i,double((i*i)%7)});
        auto full=rows;
        highest_first(full);
        for (int k=0;k<=n;++k) {
            auto prefix=rows;
            highest_first(prefix,k);
            for (int i=0;i<k;++i) check(prefix[i].index==full[i].index,"prefix tie order");
        }
    }
}

void connectivity_equivalence() {
    for (auto script:{Script::lakes,Script::inlandsea}) {
        MapOptions options;
        options.script=script;
        auto w=World::generate(345002,1,PlayerSetup{},"wonders",nullptr,ResourceSet::standard,options);
        // Include clipped edges, impassable water, islands and disconnected mountains.
        Random draws(5);
        for (int i=0;i<w.N;++i) {
            if (draws.get(4,"")==0) w.terrain[i]=World::coast;
            if (draws.get(5,"")==0) w.feature[i]=World::ice;
            if (draws.get(9,"")==0) w.river[draws.get(3,"")][i]=1;
        }
        auto banks=detail::banks(w), borders=detail::borders(w);
        Grid expected=w.grid(), sizes(w.N);
        std::vector<Area> groups;
        for (int i=0;i<w.N;++i) {
            check(banks[i]==(w.river_crossings(i)>0) && w.on_river(i)==bool(banks[i]),"river banks");
            check(borders[i]==w.boundary_distance(i),"continent border");
            for (bool bodies:{false,true}) {
                if (bodies ? (!w.water(i) || sizes[i]) : expected[i]>=0) continue;
                Grid queue{i};
                int slot=int(groups.size()), id=((slot+1)<<16)|slot;
                auto& labels=bodies ? sizes : expected;
                labels[i]=id;
                Area area{w.water(i),w.is_mountain(i)};
                for (std::size_t k=0;k<queue.size();++k) {
                    int p=queue[k];
                    if (w.river[0][p] || w.river[1][p] || w.river[2][p]) ++area.rivers;
                    if (w.terrain[p]%3==0 && w.coastal(p,10)) area.flat_coast=true;
                    for (int j:w.neighbors(p)) {
                        if (j<0 || labels[j]!=(bodies ? 0 : -1) || w.water(i)!=w.water(j)) continue;
                        if (!bodies && w.impassable(i)!=w.impassable(j)) continue;
                        labels[j]=id;
                        queue.push_back(j);
                    }
                }
                area.size=int(queue.size());
                if (bodies) for (int j:queue) sizes[j]=area.size;
                else groups.push_back(area);
            }
        }
        w.recalculate();
        check(w.area==expected && w.water_size==sizes && w.areas.size()==groups.size(),"area components");
        for (std::size_t k=0;k<groups.size();++k) {
            auto a=w.areas[k], b=groups[k];
            check(a.size==b.size && a.rivers==b.rivers && a.flat_coast==b.flat_coast &&
                  a.water==b.water && a.mountains==b.mountains,"area properties");
        }
    }
}

void ridge_equivalence() {
    // A trace forces the scalar path so every draw remains observable.
    struct Counter : Trace {
        std::uint64_t draws=0;
        void record(const Draw& d) override {
            check(d.call==++draws,"ridge trace order");
        }
    };
    for (int power:{5,6}) for (unsigned seed:{0u,12345u,0x80000000u,UINT32_MAX}) {
        Random init(seed);
        Fractal original(init,{84,54,3,wrap_x,power+1,power});
        for (RidgeSpec spec: {RidgeSpec{4,1,1,2}, {13,1,10,5}, {7,1,10,1},
                              {3,1,0,1}, {4,1,16,0}, {4,1,INT32_MAX,3}, {4,0,1,2}}) {
            auto scalar=original, fast=original;
            Counter trace;
            Random a(init.state(),Stream::map,&trace), b(init.state());
            scalar.build_ridges(a,spec);
            fast.build_ridges(b,spec);
            check(std::ranges::equal(scalar.grid(),fast.grid()),"ridge heights and border");
            check(trace.draws==a.calls() && a.calls()==b.calls() && a.state()==b.state(),"ridge RNG");
            for (int i=1;i<100;++i)
                check(scalar.height_from_percent(i)==fast.height_from_percent(i),"ridge histogram");
        }
    }
}

void continent_equivalence() {
    MapOptions options;
    options.size=MapSize::huge;
    // Single landmass with ties, wraparound, all-boundary or no-boundary.
    for (auto script:{Script::lakes,Script::inlandsea}) {
        options.script=script;
        auto w=World::generate(345002,1,PlayerSetup{},"plots",nullptr,ResourceSet::standard,options);
        for (int height:{1,3,17,52,w.H}) {
            for (int i=0;i<w.N;++i)
                w.terrain[i]=i/w.W<height ? World::grass : World::deep;
            w.continent=w.grid();
            w.recalculate();
            auto expected_rng=w.rng.map;
            Grid ids(43);
            std::iota(ids.begin(),ids.end(),0);
            for (int i=0;i<43;++i) std::swap(ids[i],ids[i+expected_rng.get(43-i,"")]);

            // Reference algorithm restarts a full multi-source BFS per pick.
            Grid boundary, centers;
            for (int i=0;i<w.N;++i)
                if (!w.water(i) && w.any(i,[&](int j){return w.water(j);})) boundary.push_back(i);
            auto fill=[&](Grid& queue,Grid& labels) {
                for (std::size_t k=0;k<queue.size();++k) for (int d:{0,4,2,3,1,5}) {
                    int j=w.adj(queue[k],d);
                    if (j<0 || w.water(j) || labels[j]>=0) continue;
                    labels[j]=labels[queue[k]];
                    queue.push_back(j);
                }
            };
            for (int n=0;n<w.size_info().continents && !boundary.empty();++n) {
                Grid q=boundary, visited=w.grid();
                q.insert(q.end(),centers.begin(),centers.end());
                for (int i:q) visited[i]=0;
                fill(q,visited);
                if (std::ranges::find(centers,q.back())!=centers.end()) break;
                centers.push_back(q.back());
            }
            auto expected=w.grid();
            if (centers.empty()) centers.push_back(0);
            for (std::size_t i=0;i<centers.size();++i) expected[centers[i]]=ids[i];
            fill(centers,expected);
            w.stamp_continents();
            check(w.continent==expected && w.rng.map.state()==expected_rng.state() &&
                  w.rng.map.calls()==expected_rng.calls(),"incremental continent selection");
        }
    }
}

void island_ties() {
    // Two large landmasses, a seam island and a remote island equidistant
    // from both coasts. The larger eastern landmass precedes the west even
    // though its plot indices are greater. Each mainland encloses a lake.
    for (auto script:{Script::lakes,Script::inlandsea}) {
        MapOptions opts;
        opts.size=MapSize::tiny;
        opts.script=script;
        auto w=World::generate(345002,1,PlayerSetup{},"plots",nullptr,ResourceSet::standard,opts);
        int mid=w.H/2;
        w.terrain=w.grid(World::deep);
        w.continent=w.grid();
        Grid west,east;
        for (int y=mid-5;y<=mid+5;++y) for (int x=2;x<=10;++x) {
            if (x==5 && y==mid) continue;
            west.push_back(w.cell(x,y));
            east.push_back(w.cell(w.W-x,y));
        }
        east.push_back(w.cell(w.W-5,mid-6));
        std::sort(east.begin(),east.end());
        for (int i:east) w.terrain[i]=World::grass;
        for (int i:west) w.terrain[i]=World::grass;
        Grid islands{w.cell(0,mid),w.cell(w.W/2,mid)};
        for (int i:islands) w.terrain[i]=World::grass;
        w.terrain[w.cell(w.W/2,3)]=World::grass+2;
        w.recalculate();
        w.stamp_continents();
        int a=w.continent[east.front()], b=w.continent[west.front()];
        check(a>=0 && b>=0 && a!=b,"distinct mainlands");
        auto spread=[&](Grid labels,Grid queue) {
            for (std::size_t k=0;k<queue.size();++k) for (int j:w.neighbors(queue[k]))
                if (j>=0 && labels[j]<0) {
                    labels[j]=labels[queue[k]];
                    queue.push_back(j);
                }
            return labels;
        };
        Grid expected=w.grid(), queue=east;
        for (int i:east) expected[i]=a;
        for (int i:west) expected[i]=b;
        queue.insert(queue.end(),west.begin(),west.end());
        auto provisional=spread(expected,queue);
        check(provisional[islands.back()]==a,"island priority");
        for (int i:islands) expected[i]=provisional[i];
        queue.clear();
        for (int i=0;i<w.N;++i) if (expected[i]>=0) queue.push_back(i);
        expected=spread(expected,queue);
        for (int i=0;i<w.N;++i) if (w.water(i) && !w.lake(i)) expected[i]=-1;
        check(expected==w.continent,"island and final flood order");
    }
}

// Compare against direct queries of the changing terrain at each draw.
void lake_reference(World& w) {
    int limit=w.size_info().continents, large=0;
    bool relaxed=w.options().script==Script::lakes;
    if (relaxed) limit*=4;
    if (w.options().script==Script::inlandsea) limit=(limit+1)/2;
    auto allowed=[&](int i,bool child) {
        if (w.water(i) || w.coastal(i) || w.on_river(i)) return false;
        return (relaxed && !child) || (w.feature[i]!=World::volcano &&
            !w.any(i,[&](int j){return w.on_river(j);}));
    };
    for (int i=0;i<w.N;++i) if (allowed(i,false) && !w.rng.map.get(40,"")) {
        Grid pool;
        if (large<limit) for (int j:w.neighbors(i))
            if (j>=0 && allowed(j,true) && w.rng.map.get(4+pool.size(),"")<3) pool.push_back(j);
        for (int j:pool) w.terrain[j]=World::coast;
        w.terrain[i]=World::coast;
        large+=pool.size()>2;
    }
}

Grid lowland_reference(const World& w) {
    bool primal=w.options().script==Script::primordial;
    std::vector<Ranked> rows;
    for (int i=0;i<w.N;++i) {
        if (w.terrain[i]%3 || w.wonder(w.feature[i]) || w.floodplain(w.feature[i])) continue;
        bool lake=w.any(i,[&](int j){return w.lake(j) || w.wonder_lake(w.feature[j]);});
        if (primal && lake ? w.lake(i) : lake || !w.coastal(i)) continue;
        if (w.any(i,[&](int j){return w.feature[j]==World::volcano;})) continue;
        bool marsh=w.feature[i]==World::marsh;
        int score=1000;
        if (primal || !marsh) {
            score=500+200*w.on_river(i)+250*(primal && lake && !marsh);
            for (int j:w.neighbors(i)) if (j>=0) {
                if ((primal || w.water(j)) && w.wonder(w.feature[j])) { score=0; break; }
                if (w.feature[j]==World::marsh || w.floodplain(w.feature[j])) score+=50;
                if (w.water(j)) score+=50;
                if (w.is_hill(j)) score-=primal ? 25 : 50;
                if (w.is_mountain(j)) score-=50;
            }
        }
        if (score>0) rows.push_back({i,double(score)});
    }
    highest_first(rows);
    Grid expected=w.grid();
    int n=int(rows.size())*(primal ? 68 : 45)/100;
    for (int k=0;k<n;++k) expected[rows[k].index]=(3*k+2)/n;
    return expected;
}

void shore_equivalence() {
    for (auto script:{Script::lakes,Script::continents,Script::primordial,Script::inlandsea}) {
        MapOptions opts;
        opts.script=script;
        for (unsigned seed:{345002u,344960u,UINT32_MAX}) {
            auto w=World::generate(seed,1,PlayerSetup{},"rivers",nullptr,ResourceSet::standard,opts);
            auto reference=w;
            lake_reference(reference);
            w.advance();
            check(w.terrain==reference.terrain && w.rng.map.state()==reference.rng.map.state() &&
                  w.rng.map.calls()==reference.rng.map.calls(),"lake sources and expansion");
            if (script==Script::inlandsea) continue;
            w.run_until("fissures");
            auto expected=lowland_reference(w);
            w.advance();
            check(w.lowland==expected,"lowland rules and tied scores");
        }
    }
}

void checkpoint() {
    LakesPrefix saved(2040225286, 777);
    for (int i = 0; i < 5; ++i) check(saved.advance(), "prefix");
    const auto raw = saved.fields()[3].height_map();
    auto branch = saved;
    branch.finish();
    check(raw == saved.fields()[3].height_map() && raw != branch.fields()[3].height_map(), "isolation");
    saved.finish();
    check(!saved.advance() && saved.completed() == 7, "stop at fifth layer");
    check(saved.rng().game.calls() == 0 && saved.rng().game.state() == 777, "game stream untouched");
    check(saved.rng().map.calls() == 248544 && saved.rng().map.state() == 987811238, "prefix RNG");
    for (std::size_t i = 0; i < 5; ++i)
        check(saved.fields()[i].height_map() == branch.fields()[i].height_map(), "resume");
}

void world_checkpoint() {
    auto saved = World::generate(4,3,Leader::lincoln,"resources");
    const auto calls = saved.rng.map.calls();
    auto branch = saved;
    branch.reroll(3,PlayerSetup::legacy(Leader::victoria));
    branch.run_until();
    check(branch.stage() == "goodies" && !branch.advance(), "last stage");
    check(saved.stage() == "resources" && saved.starts[0] == -1 &&
          saved.rng.map.calls() == calls, "independent resource checkpoint");
    rejects<std::invalid_argument>([&]{ saved.run_until("rivers"); });
    saved.run_until();
    check(saved.starts[0] == 1286 && branch.starts[0] == 698, "leader bias");
    auto serial = World::generate(4,3,Leader::victoria);
    check(serial.starts == branch.starts && serial.resource == branch.resource &&
          serial.improvement == branch.improvement && serial.rng.map.state() == branch.rng.map.state(),
          "resume through starts and goodies");
    check(serial.distance(59,0) == 1 && serial.distance(60,119) == 1 &&
          serial.distance(0,serial.N-60) == 37, "wrap X only");
}

void profile_isolation() {
    MapOptions round, flat;
    round.size=MapSize::small;
    round.script=Script::continents;
    flat=round;
    flat.script=Script::inlandsea;
    PlayerSetup custom{"LEADER_ALEXANDER",false,3,0};
    auto closed=World::generate(12345,8,custom,"resources",nullptr,ResourceSet::standard,flat);
    auto open=World::generate(12345,8,custom,"resources",nullptr,ResourceSet::standard,round);
    check(open.W==74 && open.H==46 && closed.N==open.N,"small geometry");
    check(open.adj(0,World::West)==73 && closed.adj(0,World::West)==-1 &&
          open.distance(0,73)==1 && closed.distance(0,73)==73,"wrap cache key");
    check(open.starts.size()==3 && open.players.minors.empty(),"custom roster");
    auto branch=std::async(std::launch::async,[closed,custom]() mutable {
        closed.reroll(9,custom);
        closed.run_until();
        return closed;
    });
    auto direct=World::generate(12345,9,custom,"goodies",nullptr,ResourceSet::standard,flat);
    auto replay=branch.get();
    check(direct.starts==replay.starts && direct.resource==replay.resource &&
          direct.improvement==replay.improvement && direct.rng.map.state()==replay.rng.map.state(),
          "nonwrapping map reroll");
    auto profile=MapOptions{};
    profile.script=Script::mirror;
    profile.start=1;
    auto reflected=World::generate(12345,12344,{},"goodies",nullptr,ResourceSet::secret_societies,profile);
    check(reflected.starts==Grid{379,400,1879,1900,1094,1125,869,1409,1150,1189},"mirrored starts");
}

void random_players() {
    const PlayerSetup victoria{"victoria"};
    auto saved = World::generate(1223,1222,victoria,"resources");
    auto base = saved;
    base.run_until();
    check(base.starts[0] == 1555 && base.rng.game.calls() == 102, "random opponents");
    rejects<std::logic_error>([&]{base.reroll(0,victoria);});
    for (int seed : {0,1,2,3,5,9,12}) {
        auto branch = saved;
        branch.reroll(seed,victoria);
        check(branch.rng.map.state() == saved.rng.map.state() && branch.resource == saved.resource,
              "player selection must not perturb the map checkpoint");
        branch.run_until();
        auto direct = World::generate(1223,seed,victoria);
        check(branch.players == direct.players && branch.starts == direct.starts &&
              branch.resource == direct.resource && branch.resource_count == direct.resource_count &&
              branch.improvement == direct.improvement && branch.rng.map.state() == direct.rng.map.state() &&
              branch.rng.game.state() == direct.rng.game.state(), "reroll vs fresh generation");
        if (seed == 5) check(branch.starts[0] == 1907 && branch.resource != base.resource, "reroll final resources");
    }
    auto all = World::generate(2040225286,2040225285);
    check(all.rng.game.calls() == 104 && all.rng.game.state() == 643300189 &&
          all.players.majors[0].leader == "LEADER_PEDRO", "all random");
    for (auto& p : all.players.majors)
        for (auto& q : all.players.majors)
            if (&p != &q) check(p.civ != q.civ, "duplicate civilization");
    auto alias = World::generate(22,22,PlayerSetup{"LEADER_KUBLAI_KHAN_CHINA"});
    check(alias.players.majors[1].leader == "LEADER_GENGHIS_KHAN", "cross-civilization leader alias");
}

void resource_sets() {
    auto standard = World::generate(1841189609,1841189608,PlayerSetup{},"resources");
    auto lines = World::generate(1841189609,1841189608,PlayerSetup{},"resources",nullptr,ResourceSet::secret_societies);
    check(standard.resource_set() == ResourceSet::standard && standard.players == lines.players &&
          standard.terrain == lines.terrain && standard.feature == lines.feature && standard.lowland == lines.lowland,
          "resource table must not alter players or terrain");
    for (int i = 0; i < standard.N; ++i) {
        check(!standard.can_resource(i,World::ley_line) && standard.resource[i] != World::ley_line,
              "absent resource definition");
    }
    auto branch = lines;
    branch.reroll(1841189608);
    branch.run_until();
    standard.run_until();
    check(branch.resource_set() == ResourceSet::ley_lines &&
          std::count(branch.resource.begin(),branch.resource.end(),World::ley_line) == 34 &&
          branch.starts[4] == 1000 && standard.starts[4] == 1504,
          "resource table must survive a checkpoint and affect minor starts");
    check(standard.rng.map.calls() == 308594 && branch.rng.map.calls() == 309171,
          "resource-specific RNG consumption");
}

void random_map_options() {
    const PlayerSetup human{"LEADER_ALEXANDER"};
    const MapOptions options{4,4,4,4,4,3,false};
    const auto mode = ResourceSet::secret_societies;
    // Snapshot from the independent XP2 reference with five random options.
    auto saved = World::generate(107,106,human,"resources",nullptr,mode,options);
    check(saved.rng.map.calls() == 289944 && saved.rng.map.state() == 1712553299,
          "random options before starts");
    auto branch = saved;
    saved.run_until();
    check(saved.rng.map.calls() == 303327 && saved.rng.map.state() == 4099871066u &&
          saved.starts == Grid{1954,1222,901,555,422,1358,1939,1186,1322,1616},
          "random options, secret societies and legendary starts");
    branch.reroll(105,human);
    branch.run_until();
    auto direct = World::generate(107,105,human,"goodies",nullptr,mode,options);
    check(branch.starts == direct.starts && branch.resource == direct.resource &&
          branch.improvement == direct.improvement && branch.rng.map.state() == direct.rng.map.state(),
          "random options must not be rerolled with opponents");
}

void parallel_seeds() {
    struct Case { std::uint32_t seed, calls, state; };
    // Independent snapshots from the three XP2 session traces.
    constexpr Case cases[] = {{2040225286, 248544, 987811238},
                              {12345, 248544, 3274223193u},
                              {UINT32_MAX, 248553, 3647237892u}};
    std::vector<std::future<LakesPrefix>> jobs;
    for (auto item : cases) {
        jobs.push_back(std::async(std::launch::async, [item] {
            LakesPrefix state(item.seed);
            state.finish();
            return state;
        }));
    }
    for (std::size_t i = 0; i < jobs.size(); ++i) {
        const auto result = jobs[i].get();
        check(result.rng().map.calls() == cases[i].calls &&
              result.rng().map.state() == cases[i].state, "parallel RNG isolation");
        LakesPrefix serial(cases[i].seed);
        serial.finish();
        for (std::size_t j = 0; j < 5; ++j)
            check(serial.fields()[j].height_map() == result.fields()[j].height_map(), "parallel map");
    }
}
} // namespace

int main() try {
    streams();
    validation();
    refinement_equivalence();
    ordering_equivalence();
    connectivity_equivalence();
    ridge_equivalence();
    continent_equivalence();
    island_ties();
    shore_equivalence();
    checkpoint();
    parallel_seeds();
    world_checkpoint();
    profile_isolation();
    random_players();
    resource_sets();
    random_map_options();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
