#pragma once

#include "world.hpp"
#include <functional>

namespace civseed {

struct Search {
    std::int64_t first = 0;
    std::int64_t game_seed = 0;
    bool vary_game = false;
    PlayerSetup setup;
    ResourceSet resource_set = ResourceSet::standard;
    MapOptions options;
    int count = 0, threads = 1;
    int max_distance = World::N, min_horses = 0, min_iron = 0;
    void validate() const;
};

struct Hit {
    std::int64_t seed;
    std::int64_t game_seed;
    Player human;
    int start, distance, horses, iron;
};

// The callback runs in ascending seed order on the caller thread.
void scan_paititi(const Search& query, const std::function<void(const Hit&)>& emit);

} // namespace civseed
