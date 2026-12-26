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

struct Search {
    std::int64_t first = 0;
    std::int64_t game_seed = 0;
    bool vary_game = false;
    PlayerSetup setup;
    ResourceSet resource_set = ResourceSet::standard;
    MapOptions options;
    int count = 0, threads = 1;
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
    int matched = 0, gpu_maps = 0;
    std::array<int,std::size(World::stages)> rejected{};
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
