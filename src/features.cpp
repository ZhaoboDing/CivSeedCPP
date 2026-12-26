#include "civseed/world.hpp"

namespace civseed {

namespace {
void floodplains(World& w) {
    auto eligible = [&](int p) {
        if (p < 0 || !w.on_river(p)) return -1;
        switch (w.terrain[p]) {
        case World::desert: return int(World::flood);
        case World::grass: return int(World::grass_flood);
        case World::plains: return int(World::plains_flood);
        default: return -1;
        }
    };
    for (const auto& channel : w.channels) {
        Grid banks, run;
        for (auto [a,b] : channel)
            for (int p : {a,b})
                if (std::find(banks.begin(),banks.end(),p) == banks.end()) banks.push_back(p);
        // Visit unique bank tiles in reverse insertion order, starting at the mouth.
        for (auto it = banks.rbegin(); it != banks.rend(); ++it) {
            if (eligible(*it) >= 0) {
                run.push_back(*it);
                if (run.size() >= 10) break;
            } else if (run.size() >= 4) break;
            else run.clear();
        }
        if (run.size() >= 4) for (int p : run) w.feature[p] = eligible(p);
    }
}

void place_ice(World& w) {
    constexpr int loss[] = {0,10,20,30,40,55,70,85};
    constexpr int target = World::N*15/100;
    auto adjacent_land = [&](int i) { return w.any(i,[&](int j){return !w.water(j);}); };
    for (int phase = 8; phase > 0; --phase) {
        std::vector<std::pair<int,int>> candidates;
        for (int i = 0; i < World::N; ++i) {
            if (!w.water(i) || w.feature[i] >= 0 || w.lake(i)) continue;
            if (phase == 8) {
                if ((i < w.W || i >= w.N-w.W) && !adjacent_land(i))
                    candidates.emplace_back(i,0);
            } else {
                int n = w.count(i,[&](int j){return w.feature[j] == World::ice;});
                if (n) candidates.emplace_back(i,n);
            }
        }
        if (candidates.empty()) continue;
        int share = phase == 8 ? 100-loss[7] : loss[phase]-loss[phase-1];
        double percent = 100.0*(target*share/100.0)/candidates.size();
        for (auto [i,n] : candidates) {
            double prob = (percent + 10*n) / (adjacent_land(i) ? 5 : 1);
            if (w.rng.map.get(100,"Permanent Ice") <= prob) w.feature[i] = World::ice;
        }
    }
}
} // namespace

void World::add_features() {
    rng.map.set_stage("features");
    int rain = options_.rainfall == 4 ? 1+rng.map.get(3,"Random Rainfall - Lua") : options_.rainfall;
    int delta = (rain-2)*4;
    oasis_percent_ = rain-1;
    floodplains(*this);
    place_ice(*this);
    int jungles = 0, forests = 0, marshes = 0, reefs = 0, humid = 0, shallows = 0;
    constexpr std::string_view label = "Resource Placement Score Adjust";
    for (int i = 0; i < N; ++i) {
        if (impassable(i) || feature[i] >= 0) continue;
        const int lat = std::abs(i/W-H/2);
        auto adjacent = [&](int f) { return count(i,[&](int j){return feature[j] == f;}); };
        if (water(i)) {
            if (terrain[i] != coast || lake(i) || near_river(i) || lat > 13) continue;
            if (100*reefs > 9*++shallows) continue;
            constexpr int score[] = {100,125,150,175,175,10000,10000};
            if (rng.map.get(200,label) >= score[adjacent(reef)] + 3*lat) {
                feature[i] = reef;
                ++reefs;
            }
            continue;
        }
        ++vegetation_land;
        auto plant = [&](Feature f, int& placed, int percent, int available) {
            constexpr int score[] = {300,350,450,450,250,100,100};
            if (100*placed > percent*available || rng.map.get(450,label) > score[adjacent(f)]) return false;
            feature[i] = f;
            ++placed;
            return true;
        };
        if (terrain[i] == grass && plant(marsh,marshes,3+delta/2,vegetation_land)) continue;
        if (terrain[i] < desert && lat <= 4 && plant(jungle,jungles,40+delta,++humid)) {
            terrain[i] = plains + is_hill(i);
            continue;
        }
        if (terrain[i] < desert || terrain[i]/3 == 3) plant(forest,forests,18+delta,vegetation_land);
    }
}

void World::add_cliffs() {
    // The utility checks global x,y (both resolve to zero here) before testing neighbors.
    if (on_river(0)) return;
    for (int i = 0; i < N; ++i) {
        if (plots[i] != hills || water(i) || region(i).size <= 1 || !region(i).flat_coast) continue;
        if (!any(i,[&](int j){return water(j) && !lake(j);})) continue;
        if (any(i,[&](int j){return feature[j] == ice || on_river(j);})) continue;
        for (int d = 0; d < 6; ++d) {
            int j = adj(i,d);
            if (j >= 0 && water(j)) cliff[(d+2)%3][d >= 1 && d <= 3 ? i : j] = 1;
        }
    }
}
} // namespace civseed
