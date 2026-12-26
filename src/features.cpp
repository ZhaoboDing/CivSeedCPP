#include "civseed/world.hpp"
#include "rings.hpp"

namespace civseed {

namespace {
void floodplains(World& w, const std::vector<unsigned char>& banks) {
    auto eligible = [&](int p) {
        if (p < 0 || !banks[p]) return -1;
        switch (w.terrain[p]) {
        case World::desert: return int(World::flood);
        case World::grass: return int(World::grass_flood);
        case World::plains: return int(World::plains_flood);
        default: return -1;
        }
    };
    Grid bank_tiles, run;
    for (const auto& channel : w.channels) {
        bank_tiles.clear();
        run.clear();
        for (auto [a,b] : channel)
            for (int p : {a,b})
                if (std::find(bank_tiles.begin(),bank_tiles.end(),p) == bank_tiles.end()) bank_tiles.push_back(p);
        // Visit unique bank tiles starting at the mouth.
        if (w.options().script==Script::inlandsea || w.options().script==Script::highlands || w.options().script==Script::tilted_axis || w.options().script==Script::mirror)
            std::reverse(bank_tiles.begin(),bank_tiles.end());
        for (auto it = bank_tiles.rbegin(); it != bank_tiles.rend(); ++it) {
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
    const bool tilted = w.options().script==Script::tilted_axis;
    const double target = w.N*(w.options().script==Script::primordial ? 10 : 15)/100.0/(tilted ? 2 : 1);
    auto adjacent_land = [&](int i) { return w.any(i,[&](int j){return !w.water(j);}); };
    std::vector<std::pair<int,int>> candidates;
    const bool polar_only=std::find(w.feature.begin(),w.feature.end(),World::ice)==w.feature.end();
    for (int phase = 8; phase > 0; --phase) {
        candidates.clear();
        if (tilted) {
            const int radius = phase==8 ? 4 : 8;
            for (int x=-radius;x<=radius;++x) for (int y=-radius;y<=radius;++y) {
                int i = w.offset(w.cell(w.W/2,w.H/2),x,y);
                if (i<0 || !w.water(i) || w.feature[i]>=0 || w.lake(i)) continue;
                int n = w.count(i,[&](int j){return w.feature[j]==World::ice;});
                if (phase==8) {
                    if (w.rng.map.get(65,"Permanent Ice")<=25*target*.15/16) w.feature[i]=World::ice;
                } else if (n) {
                    candidates.emplace_back(w.cell(x,y),n);
                }
            }
            // The script stores an unset index in these phases. The reference
            // converts it to plot zero, while the adjacency test uses dx,dy.
            if (!candidates.empty()) {
                double percent=target*(loss[phase]-loss[phase-1])/candidates.size();
                for (auto [p,n] : candidates) {
                    double chance=(percent+10*n)/(p>=0 && adjacent_land(p) ? 5 : 1);
                    if (w.rng.map.get(100,"Permanent Ice")<=chance) w.feature[0]=World::ice;
                }
            }
            continue;
        }
        // Ice starts in the two outer rows and grows by at most one row per phase.
        int reach=polar_only ? (9-phase)*w.W : w.N;
        for (int i = 0; i < w.N; ++i) {
            if (i==reach && i<w.N-reach) i=w.N-reach;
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
    const bool shuffled = options_.script==Script::shuffle, tilted = options_.script==Script::tilted_axis;
    const bool wetlands = options_.script==Script::wetlands, primal = options_.script==Script::primordial;
    int rain = !shuffled && options_.script!=Script::inlandsea && options_.rainfall==4 ? 1+rng.map.get(3,"Random Rainfall - Lua") : options_.rainfall;
    if (tilted && options_.rainfall==4) rng.map.get(3,"Random Rainfall - Lua");
    if (options_.script==Script::inlandsea) rain=2;
    int delta = shuffled ? rng.map.get(11,"Random Rainfall - Lua")-5 : (rain-2)*4;
    int marsh_pct = tilted ? 1+rain/2 : (wetlands ? 12 : primal ? 9 : 3)+(delta+6)/2-3;
    int jungle_pct = tilted ? 40+rain : (wetlands ? 24 : primal ? 60 : 40)+delta;
    int forest_pct = tilted ? 18+rain : (wetlands ? 27 : 18)+delta;
    oasis_percent_ = (wetlands ? 2 : 1)+(delta+8)/4-2;
    auto banks=detail::banks(*this);
    floodplains(*this,banks);
    place_ice(*this);
    int jungles = 0, forests = 0, marshes = 0, reefs = 0, humid = 0, shallows = 0;
    constexpr std::string_view label = "Resource Placement Score Adjust";
    for (int i = 0; i < N; ++i) {
        if (impassable(i) || feature[i] >= 0) continue;
        int radial = tilted ? distance(i,cell(W/2,H/2)) : 0;
        const int lat = tilted ? std::abs(radial-H/2) : std::abs(i/W-H/2);
        auto adjacent = [&](int f) { return count(i,[&](int j){return feature[j] == f;}); };
        if (water(i)) {
            if (terrain[i] != coast || lake(i) || (tilted ? radial<=(H+9)/10 : lat*2 >= H*.78*.9) || banks[i] || any(i,[&](int j){return banks[j];})) continue;
            if (100*reefs > (tilted ? 8 : 9)*++shallows) continue;
            constexpr int score[] = {100,125,150,175,175,10000,10000};
            if (rng.map.get(200,label) >= score[adjacent(reef)] + 3*(tilted ? (radial-(H+9)/10+1)/2 : lat)) {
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
        if (terrain[i] == grass && plant(marsh,marshes,marsh_pct,vegetation_land)) continue;
        if (terrain[i] < desert && lat*9 <= H && plant(jungle,jungles,jungle_pct,++humid)) {
            terrain[i] = plains + is_hill(i);
            continue;
        }
        if (terrain[i] < desert || terrain[i]/3 == 3) plant(forest,forests,forest_pct,vegetation_land);
    }
    if (tilted) vegetation_land=0;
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
