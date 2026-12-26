#pragma once

#include "lakes.hpp"
#include "players.hpp"
#include <algorithm>
#include <cstdlib>
#include <string>
#include <memory>

namespace civseed {
namespace detail { struct RidgeWork; struct BatchItem; struct StartCache; }

using Grid = std::vector<int>;
enum class ResourceSet { standard, secret_societies, ley_lines = secret_societies };

struct Area {
    bool water, mountains;
    int size = 0, rivers = 0;
    bool flat_coast = false;
};

// A map owns its dimensions. Copies share only the immutable neighbor table.
class HexGrid {
    using Adjacency = std::vector<std::array<int,6>>;
    std::shared_ptr<const Adjacency> adjacency_;
public:
    int W, H, N;
    bool wraps;
    explicit HexGrid(MapSize size, bool horizontal = true);
    int fractal_flags() const { return wraps ? wrap_x : 0; }
    Grid grid(int fill = -1) const { return Grid(N, fill); }
    int cell(int x, int y) const {
        if (y<0 || y>=H || (!wraps && (x<0 || x>=W))) return -1;
        if (x<0) x+=W;
        if (x>=W) x-=W;
        if (x<0 || x>=W) x=(x%W+W)%W;
        return W*y+x;
    }
    int axial_x(int i) const { return i%W - i/W/2; }
    int offset(int i, int dx, int dy) const {
        const int y = i/W + dy;
        return cell(axial_x(i) + dx + y/2, y);
    }
    static int norm(int q, int r) { return std::max({std::abs(q), std::abs(r), std::abs(q+r)}); }
    int distance(int i, int j) const {
        int dx = axial_x(i)-axial_x(j), dy = i/W-j/W;
        if (!wraps) return norm(dx,dy);
        return std::min({norm(dx,dy),norm(dx-W,dy),norm(dx+W,dy)});
    }
    const std::array<int,6>& neighbors(int i) const { return (*adjacency_)[i]; }
    int adj(int i, int d) const { return i < 0 ? -1 : neighbors(i)[d]; }
    bool any(int i, auto predicate) const {
        for (int j : neighbors(i)) if (j >= 0 && predicate(j)) return true;
        return false;
    }
    int count(int i, auto predicate) const {
        int n = 0;
        for (int j : neighbors(i)) if (j >= 0 && predicate(j)) ++n;
        return n;
    }
    void columns(auto visit) const {
        for (int x = 0; x < W; ++x)
            for (int y = 0; y < H; ++y) visit(y*W+x);
    }
};

class World : public HexGrid {
public:
    enum Plot { mountain, hills, land, ocean };
    enum Terrain { grass = 0, plains = 3, desert = 6, tundra = 9, snow = 12, coast = 15, deep = 16 };
    enum Feature { flood = 0, ice = 1, jungle = 2, forest = 3, oasis = 4, marsh = 5,
                   reef = 30, grass_flood = 31, plains_flood = 32, fissure = 33, volcano = 34,
                   paititi = 45 };
    enum Dir { NE, E, SE, SW, West, NW };
    Grid plots = grid(), terrain = grid(), feature = grid(), area = grid(), continent = grid();
    Grid water_size = grid(0);
    std::array<Grid,3> cliff{grid(0),grid(0),grid(0)};
    int vegetation_land = 0;
    Grid lowland = grid();
    Grid resource = grid(), resource_count = grid(0);
    Grid starts, improvement = grid();
    const SizeInfo& size_info() const { return profile(options_.size); }
    void assign_starts();
    void add_goodies();
    bool fresh(int i) const;
    int plot_fertility(int i) const;
    static bool strategic(int r) { return r >= 40 && r <= 46; }
    static bool luxury(int r) { return (r >= 10 && r < 34) || (r >= 49 && r <= 51) || r == 53; }
    static bool bonus(int r) { return (r >= 0 && r < 10) || r == 52; }
    static constexpr int ley_line = 54;
    bool can_resource(int i, int r) const;
    void set_resource(int i, int r) { resource[i] = r; resource_count[i] = int(r >= 0); }
    void add_resources();
    static bool wonder(int f) { return (f >= 6 && f < 30) || (f >= 36 && f <= 45); }
    static bool wonder_lake(int f) { return f == 8 || f == 9 || f == 25; }
    static bool floodplain(int f) { return f == flood || f == grass_flood || f == plains_flood; }
    std::array<Grid,3> river{grid(0),grid(0),grid(0)}, flow{grid(),grid(),grid()};
    using Edge = std::pair<int,int>;
    std::vector<std::vector<Edge>> channels;
    std::vector<Area> areas;
    Streams rng;
    Roster players;
    explicit World(const LakesPrefix& prefix, const PlayerSetup& setup = {},
                   ResourceSet resources = ResourceSet::standard);
    ResourceSet resource_set() const { return resource_set_; }
    const MapOptions& options() const { return options_; }
    void reroll(std::uint32_t game_seed, const PlayerSetup& setup = {});
    bool water(int i) const { return terrain[i] >= coast; }
    bool is_mountain(int i) const { return !water(i) && terrain[i]%3 == 2; }
    bool is_hill(int i) const { return !water(i) && terrain[i]%3 == 1; }
    bool impassable(int i) const;
    bool lake(int i) const { return water_size[i] > 0 && water_size[i] <= 9; }
    bool coastal(int i, int min_size = 0) const {
        return !water(i) && any(i, [&](int j) {
            return water_size[j]>=min_size && water(j) && (feature[j]<0 || !impassable(j));
        });
    }
    Area& region(int i) { return areas.at(area[i] & 65535); }
    void shuffle(Grid& indices);
    void generate_base();
    void recalculate();
    void stamp_continents();
    int boundary_distance(int i) const;
    void add_volcanoes();
    bool on_river(int i) const;
    int river_crossings(int i) const;
    void add_rivers();
    void add_lakes();
    bool near_river(int i) const { return on_river(i) || any(i,[&](int j){return on_river(j);}); }
    void add_features();
    void add_cliffs();
    void add_wonders();
    void add_fissures();
    void mark_lowlands();
    static constexpr std::string_view stages[] = {
        "plots", "base", "continents", "volcanoes", "rivers", "lakes", "features", "cliffs",
        "wonders", "fissures", "lowlands", "resources", "starts", "goodies"
    };
    std::string_view stage() const { return stages[step_]; }
    bool advance();
    void run_until(std::string_view target = "goodies");
    static World generate(std::uint32_t map_seed, std::uint32_t game_seed = 0,
                          const PlayerSetup& setup = {}, std::string_view until = "goodies",
                          Trace* trace = nullptr, ResourceSet resources = ResourceSet::standard,
                          MapOptions options = {});
    static World generate(std::uint32_t map_seed, std::uint32_t game_seed, Leader leader,
                          std::string_view until = "goodies", Trace* trace = nullptr,
                          ResourceSet resources = ResourceSet::standard) {
        return generate(map_seed,game_seed,PlayerSetup::legacy(leader),until,trace,resources);
    }
private:
    friend struct detail::BatchItem;
    friend struct detail::StartCache;
    bool advance_impl(detail::StartCache*);
    void place_wonders(std::span<const std::uint32_t> packed);
    void assign_starts_impl(detail::StartCache*);
    World(const LakesPrefix& prefix, Roster resolved, ResourceSet resources, bool defer_plots=false);
    World(std::uint32_t seed, std::uint32_t game, const PlayerSetup&, Trace*, ResourceSet, MapOptions,
          detail::RidgeWork* deferred = nullptr);
    World(Streams, const PlayerSetup&, ResourceSet, MapOptions);
    void shift_plots();
    void overlay(const Fractal&, int pct, int west=0, int width=0, bool carve=false, int exclusion=0);
    void relief(const Fractal&, const Fractal&, double age, int extra, bool islands, int ratio);
    void center_rift();
    void generate_plots(detail::RidgeWork&);
    void finish_plots(const detail::RidgeWork&);
    ResourceSet resource_set_;
    MapOptions options_;
    int temperature_, age_, oasis_percent_ = 1;
    std::size_t step_ = 0;
};
} // namespace civseed
