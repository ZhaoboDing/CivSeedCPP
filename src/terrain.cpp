#include "civseed/world.hpp"
#include <stdexcept>

namespace civseed {

World World::generate(std::uint32_t map_seed, std::uint32_t game_seed,
                      const PlayerSetup& setup, std::string_view until, Trace* trace, ResourceSet resources,
                      MapOptions options) {
    LakesPrefix prefix(map_seed,game_seed,trace,options);
    auto resolved = resolve_players(prefix.game_stream(),setup);
    prefix.finish();
    World result(prefix,resolved,resources);
    result.run_until(until);
    return result;
}

void World::run_until(std::string_view target) {
    auto last = std::end(stages);
    if (std::find(stages+step_,last,target) == last)
        throw std::invalid_argument("unknown or already passed stage");
    while (stage() != target) advance();
}

bool World::advance() {
    switch (step_) {
    case 0: generate_base(); break;
    case 1: recalculate(); stamp_continents(); break;
    case 2: add_volcanoes(); break;
    case 3: add_rivers(); break;
    case 4: add_lakes(); break;
    case 5: add_features(); break;
    case 6: add_cliffs(); break;
    case 7: add_wonders(); break;
    case 8: add_fissures(); break;
    case 9: mark_lowlands(); break;
    case 10: add_resources(); break;
    case 11: assign_starts(); break;
    case 12: add_goodies(); break;
    default: return false;
    }
    ++step_;
    return true;
}

const std::array<int,6>& World::neighbors(int i) {
    static const auto table = [] {
        std::vector<std::array<int,6>> rows(N);
        for (int j = 0; j < N; ++j)
            rows[j] = {offset(j,0,1), offset(j,1,0), offset(j,1,-1),
                       offset(j,0,-1), offset(j,-1,0), offset(j,-1,1)};
        return rows;
    }();
    return table[i];
}

void World::shuffle(Grid& indices) {
    // Lua removes a random member without changing the order of the remaining ones.
    Grid pool = indices;
    for (auto& i : indices) {
        auto pos = rng.map.get(static_cast<int>(pool.size()), "Shuffling table entry - Lua");
        i = pool[pos];
        pool.erase(pool.begin()+pos);
    }
}

namespace {
int shift(const Grid& totals, int radius) {
    const int n = static_cast<int>(totals.size());
    int best = World::N + 1, index = 0;
    for (int i = 0; i < n; ++i) {
        int sum = 0;
        for (int j = -radius; j <= radius; ++j) sum += totals[(n+i+j)%n];
        if (sum < best) {
            best = sum;
            index = i;
        }
    }
    return index;
}

void overlay(Grid& p, const Fractal& f, int pct) {
    // The Lua layer writes 1..N but adjacency and shifting read 0..N-1.
    // Preserve the missing slot (-1) as well as the extra cell N.
    Grid add, cols(World::W), rows(World::H);
    const int threshold = f.height_from_percent(pct);
    constexpr int W = World::W, H = World::H;
    auto land = [&](int j) { return p[j] == World::land; };
    for (int i = 0; i < World::N; ++i) {
        int x = i%W, y = i/W;
        if (p[i+1] != World::ocean) { ++cols[x]; ++rows[y]; }
        if (f.get_height(x,y) < threshold && !land(i) && !World::any(i,land))
            add.push_back(i+1);
    }
    int dx = shift(cols,W/10), dy = shift(rows,H/15);
    if (dx || dy) {
        Grid old = p;
        for (int i = 0; i <= World::N; ++i)
            p[i] = old[((i/W+dy)%H)*W + (i%W+dx)%W];
    }
    for (int i : add) p[i] = World::land;
}
} // namespace

World::World(const LakesPrefix& prefix, const PlayerSetup& setup, ResourceSet resources)
    : World(prefix,Roster{},resources) {
    players = resolve_players(rng.game,setup);
}

void World::reroll(std::uint32_t game_seed, const PlayerSetup& setup) {
    if (stage() == "starts" || stage() == "goodies")
        throw std::logic_error("reroll requires a checkpoint before starting positions");
    Random game = rng.game.restarted(game_seed);
    players = resolve_players(game,setup);
    rng.game = game;
}

World::World(const LakesPrefix& prefix, Roster resolved, ResourceSet resources)
    : rng(prefix.rng()), players(resolved), resource_set_(resources), options_(prefix.options()),
      temperature_(prefix.temperature()), age_(prefix.age()) {
    if (prefix.completed() != LakesPrefix::stages.size())
        throw std::invalid_argument("complete the Lakes prefix before classifying plots");
    auto f = prefix.fields();
    plots.assign(N+1, ocean);
    plots[0] = -1;
    overlay(plots,f[0],81+prefix.water_shift());
    overlay(plots,f[1],88+prefix.water_shift());
    overlay(plots,f[2],95+prefix.water_shift());

    // GeneratePlotTypes shadows the global world age with adjustment 1.
    const auto& h = f[3];
    const auto& m = f[4];
    const int low1 = h.height_from_percent(27), high1 = h.height_from_percent(29);
    const int low2 = h.height_from_percent(71), high2 = h.height_from_percent(73);
    const int pass = h.height_from_percent(84), foothill = m.height_from_percent(84);
    const int peak = m.height_from_percent(91);
    for (int i = 0; i < N; ++i) {
        if (plots[i+1] == ocean) continue;
        int a = h.get_height(i%W,i/W), b = m.get_height(i%W,i/W);
        if (b >= peak && a < pass) plots[i+1] = mountain;
        else if (b >= foothill || (a >= low1 && a <= high1) || (a >= low2 && a <= high2))
            plots[i+1] = hills;
        else plots[i+1] = land;
    }
    rng.map.set_stage("coastal-mountains");
    columns([&](int i) {
        if (plots[i+1] == mountain && any(i,[&](int j) { return plots[j] == ocean; })
            && rng.map.get(10,"Coastal Mountain Removal") < 9) plots[i+1] = hills;
    });
    plots.resize(N);
    Grid choices;
    int peaks = 0;
    columns([&](int i) {
        if (plots[i] == mountain) ++peaks;
        else if (plots[i] != ocean) choices.push_back(i);
    });
    int quota = std::max(0,(static_cast<int>(choices.size())+peaks)/11 - peaks);
    rng.map.set_stage("lonely-mountains");
    shuffle(choices);
    for (int i : choices) {
        if (i/W == 0 || i/W == H-1) continue;
        if (any(i,[&](int j) { return plots[j] == ocean || plots[j] == mountain; })) continue;
        plots[i] = mountain;
        if (--quota < 0) break; // Lua stops only after exceeding the quota.
    }
}

void World::generate_base() {
    constexpr FieldSpec climate{W,H,3,wrap_x};
    rng.map.set_stage("field6");
    Fractal dry(rng.map,climate);
    rng.map.set_stage("field7");
    Fractal plain(rng.map,climate);
    rng.map.set_stage("field8");
    Fractal variation(rng.map,climate);
    const bool hot = temperature_ == 1, cool = temperature_ == 3;
    int dry_min = dry.height_from_percent(75+16*(temperature_-2));
    int plain_min = plain.height_from_percent(temperature_ == 2 ? 50 : 44);
    const double snow_line = hot ? .8+.05 : .8;
    const double tundra_line = hot ? .65+.1 : cool ? .65-.1*1.5 : .65;
    const double desert_line = hot ? .5+.1 : cool ? .5-.1 : .5;
    for (int i = 0; i < N; ++i) {
        if (plots[i] == ocean) {
            terrain[i] = any(i,[&](int j) { return plots[j] != ocean; }) ? coast : deep;
            continue;
        }
        int x = i%W, y = i/W;
        double lat = std::abs(H/2-y) / (H/2.0) + (128-variation.get_height(x,y))/1275.0;
        int base = grass;
        if (lat >= snow_line) base = snow;
        else if (lat >= tundra_line) base = tundra;
        else if (lat >= .2 && lat < desert_line && dry.get_height(x,y) >= dry_min) base = desert;
        else if (lat >= (temperature_ == 2 ? .1 : .05) && plain.get_height(x,y) >= plain_min) base = plains;
        terrain[i] = base + (plots[i] == mountain ? 2 : plots[i] == hills ? 1 : 0);
    }
    rng.map.set_stage("coasts");
    for (int pass = 0; pass < 3; ++pass) {
        Grid shallow;
        columns([&](int i) {
            if (terrain[i] == deep && any(i,[&](int j) { return terrain[j] == coast; })
                && rng.map.get(4,"add shallows") == 0) shallow.push_back(i);
        });
        for (int i : shallow) terrain[i] = coast;
    }
}
} // namespace civseed
