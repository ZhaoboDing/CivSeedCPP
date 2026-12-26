#include "civseed/world.hpp"
#include "climate.hpp"
#include "rings.hpp"
#include "map_avx2.hpp"
#include <mutex>
#include <stdexcept>
#include <optional>
#include "civseed/order.hpp"

namespace civseed {

World World::generate(std::uint32_t map_seed, std::uint32_t game_seed,
                      const PlayerSetup& setup, std::string_view until, Trace* trace, ResourceSet resources,
                      MapOptions options) {
    setup.validate(options);
    if (options.script != Script::lakes) {
        World result(map_seed,game_seed,setup,trace,resources,options);
        result.run_until(until);
        return result;
    }
    LakesPrefix prefix(map_seed,game_seed,trace,options);
    auto resolved = resolve_players(prefix.game_stream(),setup,options.size);
    prefix.finish();
    World result(prefix,std::move(resolved),resources);
    result.run_until(until);
    return result;
}

void World::run_until(std::string_view target) {
    auto last = std::end(stages);
    if (std::find(stages+step_,last,target) == last)
        throw std::invalid_argument("unknown or already passed stage");
    while (stage() != target) advance();
}

bool World::advance() { return advance_impl(nullptr); }

bool World::advance_impl(detail::StartCache* cache) {
    bool mirror = options_.script==Script::mirror;
    switch (step_) {
    case 0: generate_base(); break;
    case 1: recalculate(); if (!mirror) stamp_continents(); break;
    case 2: if (!mirror) add_volcanoes(); break;
    case 3: add_rivers(); break;
    case 4: add_lakes(); break;
    case 5: add_features(); break;
    case 6: if (mirror) add_wonders(); add_cliffs(); break;
    case 7: if (!mirror) add_wonders(); break;
    case 8: if (!mirror) add_fissures(); break;
    case 9: if (options_.script!=Script::inlandsea) mark_lowlands(); break;
    case 10: add_resources(); break;
    case 11: assign_starts_impl(cache); break;
    case 12: add_goodies(); break;
    default: return false;
    }
    ++step_;
    return true;
}

HexGrid::HexGrid(MapSize size,bool horizontal)
    : W(profile(size).width), H(profile(size).height), N(W*H), wraps(horizontal) {
    thread_local std::array<std::shared_ptr<const Adjacency>,2*sizes.size()> tables;
    auto& table = tables.at(2*static_cast<unsigned>(size)+wraps);
    if (!table) {
        auto rows = std::make_shared<Adjacency>(N);
        for (int j = 0; j < N; ++j)
            (*rows)[j] = {offset(j,0,1), offset(j,1,0), offset(j,1,-1),
                          offset(j,0,-1), offset(j,-1,0), offset(j,-1,1)};
        table = rows;
    }
    adjacency_ = table;
}

const detail::Rings& detail::rings(const World& w) {
    struct Cache { std::once_flag init; Rings data; };
    static std::array<Cache,2*sizes.size()> caches;
    auto& cache=caches.at(2*static_cast<unsigned>(w.options().size)+w.wraps);
    std::call_once(cache.init,[&] {
        cache.data.resize(w.N);
        int k=0;
        for (int d=1;d<=4;++d) for (int r=-d;r<=d;++r) for (int q=-d;q<=d;++q) {
            if (HexGrid::norm(q,r)!=d) continue;
            for (int i=0;i<w.N;++i) {
                int j=w.offset(i,q,r);
                cache.data[i][k]=static_cast<std::uint16_t>(j<0 ? w.N : j);
            }
            ++k;
        }
    });
    return cache.data;
}

void World::shuffle(Grid& indices) {
    // Lua removes a random member without changing the order of the remaining ones.
#ifdef CIVSEED_HAS_AVX2
    static const bool avx2=detail::avx2_available();
    if (avx2 && indices.size()>=512 && indices.size()<=8192)
        return detail::shuffle_avx2(rng.map,indices);
#endif
    Grid pool = indices;
    for (auto& i : indices) {
        auto pos = rng.map.get(static_cast<int>(pool.size()), "Shuffling table entry - Lua");
        i = pool[pos];
        pool.erase(pool.begin()+pos);
    }
}

World::World(const LakesPrefix& prefix, const PlayerSetup& setup, ResourceSet resources)
    : World(prefix,Roster{},resources) {
    players = resolve_players(rng.game,setup,options_.size);
    starts.assign(players.majors.size()+players.minors.size(),-1);
}

void World::reroll(std::uint32_t game_seed, const PlayerSetup& setup) {
    if (stage() == "starts" || stage() == "goodies")
        throw std::logic_error("reroll requires a checkpoint before starting positions");
    setup.validate(options_);
    Random game = rng.game.restarted(game_seed);
    players = resolve_players(game,setup,options_.size);
    starts.assign(players.majors.size()+players.minors.size(),-1);
    rng.game = game;
}

World::World(const LakesPrefix& prefix, Roster resolved, ResourceSet resources, bool defer_plots)
    : HexGrid(prefix.options().size), rng(prefix.rng()), players(std::move(resolved)), resource_set_(resources), options_(prefix.options()),
      temperature_(prefix.temperature()), age_(prefix.age()) {
    if (defer_plots) return;
    if (prefix.completed() != LakesPrefix::stages.size())
        throw std::invalid_argument("complete the Lakes prefix before classifying plots");
    starts.assign(players.majors.size()+players.minors.size(),-1);
    auto f = prefix.fields();
    plots.assign(N+1, ocean);
    plots[0] = -1;
    // The first layer starts with no land. No neighbor can block it and
    // every seam ties at zero, so write the one-based overlay directly.
    const int cut=f[0].height_from_percent(81+prefix.water_shift());
    for (int y=0;y<H;++y) for (int x=0;x<W;++x)
        plots[1+y*W+x]=f[0].sample(x,y)<cut ? land : ocean;
    overlay(f[1],88+prefix.water_shift());
    overlay(f[2],95+prefix.water_shift());

    // GeneratePlotTypes shadows the global world age with adjustment 1.
    relief(f[3],f[4],1,5,false,11);
    plots.resize(N);
}

void World::generate_base() {
    const FieldSpec climate{W,H,3,fractal_flags()};
    rng.map.set_stage("field6");
    Fractal dry(rng.map,climate);
    rng.map.set_stage("field7");
    Fractal plain(rng.map,climate);
    rng.map.set_stage("field8");
    bool tilted = options_.script==Script::tilted_axis, primordial = options_.script==Script::primordial;
    bool terra = options_.script==Script::terra;
    std::optional<Fractal> variation;
    if (!tilted) variation.emplace(rng.map,climate);
    int dry_min = dry.height_from_percent(tilted ? 75 : 75+16*(temperature_-2));
    int plain_min = plain.height_from_percent((temperature_ == 2 || tilted ? 50 : 44)-(primordial ? 6 : 0));
    const detail::ClimateLines climate_lines(temperature_,primordial);
    for (int x=0;x<W;++x) for (int y=0;y<H;++y) {
        int i=y*W+x;
        int radial = tilted ? std::abs(distance(i,cell(W/2,H/2))+rng.map.get(3,"Distance Roll")-2-H/2) : 0;
        if (plots[i] == ocean) {
            terrain[i] = any(i,[&](int j) { return plots[j] != ocean; }) ? coast : deep;
            continue;
        }
        double lat = tilted ? radial*180.0/H : std::abs(H/2-y)/(H/2.0)+(128-variation->sample(x,y))/1275.0;
        if (!tilted) lat=std::clamp(lat,0.,1.);
        int base = grass;
        if (lat >= (tilted ? 65 : climate_lines.snow)) base = snow;
        else if (lat >= (tilted ? 50 : climate_lines.tundra)) base = tundra;
        else if (lat >= (tilted ? 10 : .2) && lat < (tilted ? 40 : climate_lines.desert) && dry.sample(x,y) >= dry_min) base = desert;
        else if (lat >= (tilted ? 9 : climate_lines.grass) && plain.sample(x,y) >= plain_min) base = plains;
        if ((terra || options_.script==Script::pangaea || options_.script==Script::mirror) && plots[i]==mountain &&
            any(i,[&](int j){ return plots[j]==ocean; })) plots[i] = hills;
        terrain[i] = base + (plots[i] == mountain ? 2 : plots[i] == hills ? 1 : 0);
    }
    rng.map.set_stage("coasts");
    for (int pass = 0; pass < 3; ++pass) {
        Grid shallow;
        columns([&](int i) {
            if (terrain[i] == deep && any(i,[&](int j) { return terrain[j] == coast; })
                && rng.map.get(terra ? 10 : 4,"add shallows") == 0) shallow.push_back(i);
        });
        for (int i : shallow) terrain[i] = coast;
    }
    if (options_.script==Script::mirror) {
        std::vector<Ranked> quadrants{{0,0},{1,0},{2,0},{3,0}};
        for (int i=0;i<N;++i)
            quadrants[(i%W>=W/2)+2*(i/W>=H/2)].score += plots[i]!=ocean;
        highest_first(quadrants);
        int source = quadrants[1].index;
        for (int y=0;y<H/2;++y) for (int x=0;x<W/2;++x) {
            int j=cell(source%2 ? W-1-x : x,source>=2 ? H-1-y : y);
            for (int row : {y,H-1-y}) for (int col : {x,W-1-x}) {
                int i=cell(col,row);
                plots[i]=plots[j];
                terrain[i]=terrain[j];
            }
        }
        // In the game #GameInfo.Continents includes every XP2 continent.
        constexpr int count = 43;
        int a=rng.map.get(count,"Mirror - Continent #1");
        int b=rng.map.get(count,"Mirror - Continent #2");
        if (b==a) b=(a+1)%count;
        for (int i=0;i<N;++i) {
            if (water(i) && any(i,[&](int j){return !water(j);})) terrain[i]=coast;
            // Mirror assigns continents before refreshing the pre-mirror lake mask.
            if (!water(i) || lake(i)) continent[i]=i%W<=W/2 ? a : b;
        }
    }
}
} // namespace civseed
