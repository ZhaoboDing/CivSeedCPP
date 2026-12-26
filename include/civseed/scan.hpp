#pragma once

#include "world.hpp"
#include <functional>

namespace civseed {

enum class Backend { cpu, gpu, automatic, terrain, ridges, rivers, candidates, pipeline, resident, device };

struct StageFilter {
    std::string stage;
    // Called concurrently on workers. Only use fields defined at this stage.
    std::function<bool(const World&)> accept;
};

// Union of hex rings 1..radius around a wonder footprint or player 0.
// A tile touching multiple anchor cells counts once. Anchor cells are excluded.
struct RegionFilter {
    enum class Anchor { wonder, start };
    enum class Layer { resource, terrain, feature };
    Anchor anchor;
    int radius;
    Layer layer;
    int id, minimum;
};

struct Search {
    std::int64_t first = 0;
    std::int64_t game_seed = 0;
    bool vary_game = false;
    PlayerSetup setup;
    ResourceSet resource_set = ResourceSet::standard;
    MapOptions options;
    int count = 0, threads = 1;
    int games = 1; // consecutive game seeds per map, starting at game_seed
    bool prune = true; // disable regional bounds for differential tests
    std::vector<RegionFilter> regions;
    int adjacent_minimum(int resource) const {
        int n=resource==42 ? min_horses : resource==43 ? min_iron : 0;
        for (const auto& r:regions)
            if (r.anchor==RegionFilter::Anchor::wonder && r.radius==1 &&
                r.layer==RegionFilter::Layer::resource && r.id==resource)
                n=std::max(n,r.minimum);
        return n;
    }
    int max_distance = 65535, min_horses = 0, min_iron = 0;
    Backend backend = Backend::cpu;
    int batch_size = 256;
    int wonder = World::paititi; // -1 disables the wonder requirement
    std::vector<StageFilter> filters;
    int min_land = 0, min_hills = 0, min_mountains = 0;
    // All minima refer to the base terrain before continents and volcanoes.
    std::array<int,World::deep+1> min_terrain{};
    bool has_terrain_filter() const {
        return min_land || min_hills || min_mountains ||
            std::any_of(min_terrain.begin(),min_terrain.end(),[](int n){return n!=0;});
    }
    int min_river_tiles=0;
    bool whole() const {return backend==Backend::device;}
    bool fused() const {return whole() || backend==Backend::resident;}
    bool gpu_rivers() const {return backend==Backend::rivers || backend==Backend::pipeline || fused();}
    bool gpu_candidates() const {
        return fused() || ((backend==Backend::candidates || backend==Backend::pipeline) && options.script!=Script::mirror);
    }
    void validate() const;
};

struct Hit {
    std::int64_t seed;
    std::int64_t game_seed;
    Player human;
    int start, distance, horses, iron;
};

struct ScanStats {
    // Hits and stage rejection totals count pairs. Device counters count maps.
    std::int64_t matched=0, games_evaluated=0;
    int gpu_maps=0, gpu_region_rejected=0, pool_rejected=0;
    std::array<std::int64_t,std::size(World::stages)> rejected{};
    std::string fallback;
    int terrain_maps=0, gpu_rejected=0, device_maps=0;
    int river_maps=0, candidate_maps=0, river_rejected=0, candidate_rejected=0;
    int feature_maps=0,placement_maps=0,placement_rejected=0;
    std::uint64_t post_upload=0, post_readback=0;
    std::uint64_t upload_bytes=0, readback_bytes=0;
};

// Filters run in generation order. The callback receives hits in input order.
ScanStats scan_seeds(const Search& query, const std::function<void(const Hit&)>& emit);

// The callback runs in ascending seed order on the caller thread.
void scan_paititi(const Search& query, const std::function<void(const Hit&)>& emit);

} // namespace civseed
