#include "civseed/world.hpp"
#include <numeric>
#include <stdexcept>

namespace civseed {

void World::recalculate() {
    areas.clear();
    area.assign(N,-1);
    Grid queue;
    Grid sizes(N,0);
    for (int i = 0; i < N; ++i) {
        if (area[i] >= 0) continue;
        int slot = static_cast<int>(areas.size());
        int id = ((slot+1)<<16) | slot;
        Area group{water(i),is_mountain(i)};
        queue.assign(1,i);
        area[i] = id;
        for (std::size_t k = 0; k < queue.size(); ++k) {
            int p = queue[k];
            if (river[0][p] || river[1][p] || river[2][p]) ++group.rivers;
            // Coast counts see the previous water-body sizes.
            if (terrain[p]%3 == 0 && coastal(p,10)) group.flat_coast = true;
            for (int j : neighbors(p)) {
                if (j < 0 || area[j] >= 0 || water(j) != group.water || impassable(j) != impassable(i))
                    continue;
                area[j] = id;
                queue.push_back(j);
            }
        }
        group.size = static_cast<int>(queue.size());
        areas.push_back(group);
        if (group.water) for (int j : queue) sizes[j] = group.size;
    }
    water_size.swap(sizes); // All recalculations here precede ice placement.
}

namespace {
constexpr int outside = -1, unclaimed = -2;
void spread(Grid& labels, Grid& queue, int target) {
    // Engine BFS uses a different tie order from the normal direction enum.
    for (std::size_t k = 0; k < queue.size(); ++k) {
        int i = queue[k];
        for (int d : {0,4,2,3,1,5}) {
            int j = World::adj(i,d);
            if (j < 0 || labels[j] != target) continue;
            labels[j] = labels[i];
            queue.push_back(j);
        }
    }
}

bool edge(const Grid& g, int i) {
    return World::any(i,[&](int j) { return g[j] == outside; });
}
} // namespace

void World::stamp_continents() {
    rng.map.set_stage("continents");
    Grid types(43);
    std::iota(types.begin(),types.end(),0);
    for (int i = 0; i < 43; ++i) std::swap(types[i],types[i+rng.map.get(43-i,"")]);

    // Tiny has two continents. The largest passable component usually gets both.
    int land_count = 0;
    Grid ids;
    for (int i = 0; i < static_cast<int>(areas.size()); ++i) {
        if (areas[i].water) continue;
        land_count += areas[i].size;
        ids.push_back(i);
    }
    if (ids.empty()) return;
    std::stable_sort(ids.begin(),ids.end(),[&](int a,int b){return areas[a].size > areas[b].size;});
    int limit = land_count / 6;
    if (areas[ids.front()].size < limit && ids.size() >= 2) limit = areas[ids[1]].size;
    int count = 0;
    while (count < 2 && count < static_cast<int>(ids.size()) && areas[ids[count]].size > limit) ++count;
    int regions = 0;
    for (int k = 0; k < std::max(count,1); ++k) {
        int slot = ids[k];
        const int parts = 3-count;
        Grid g = grid(), seeds;
        auto matches = [&](int i) { return (area[i]&65535) == slot; };
        if (parts > 1) {
            for (int i = 0; i < N; ++i)
                if (matches(i) || (!water(i) && World::count(i,matches) >= 5)) g[i] = unclaimed;
            // Farthest point from the boundary and all previously chosen seeds.
            while (static_cast<int>(seeds.size()) < parts) {
                Grid tmp = g, q;
                for (int i = 0; i < N; ++i)
                    if (g[i] == unclaimed && edge(g,i)) q.push_back(i);
                q.insert(q.end(),seeds.begin(),seeds.end());
                if (q.empty()) break;
                for (int i : q) tmp[i] = 0;
                spread(tmp,q,unclaimed);
                if (std::find(seeds.begin(),seeds.end(),q.back()) != seeds.end()) break;
                seeds.push_back(q.back());
            }
        }
        if (seeds.empty()) {
            if (areas[slot].mountains) continue;
            for (int i = 0; i < N; ++i) if (matches(i)) continent[i] = types[regions];
            ++regions;
        } else {
            for (int i : seeds) g[i] = types[regions++];
            spread(g,seeds,unclaimed);
            for (int i = 0; i < N; ++i) if (g[i] >= 0) continent[i] = g[i];
        }
    }

    // A small disconnected land area takes a single label at its axial centroid.
    Grid labels = continent, queue;
    for (int i = 0; i < N; ++i) if (impassable(i)) labels[i] = outside;
    for (int k = 0; k < regions; ++k)
        for (int i = 0; i < N; ++i)
            if (labels[i] == types[k] && edge(labels,i)) queue.push_back(i);
    spread(labels,queue,outside);
    for (std::size_t k = std::max(count,1); k < ids.size(); ++k) {
        int slot = ids[k];
        if (areas[slot].mountains) continue;
        int q = 0, r = 0, n = areas[slot].size;
        Grid members;
        for (int i = 0; i < N; ++i) if ((area[i]&65535) == slot) {
            q += axial_x(i);
            r += i/W;
            members.push_back(i);
        }
        int id = labels[cell(q/n+(r/n)/2,r/n)];
        for (int i : members) if (continent[i] < 0) continent[i] = id;
    }
    labels = continent;
    queue.clear();
    for (int i = 0; i < N; ++i)
        if (labels[i] >= 0 && edge(labels,i)) queue.push_back(i);
    spread(labels,queue,outside);
    for (int i = 0; i < N; ++i) if (!water(i) || lake(i)) continent[i] = labels[i];
}

int World::boundary_distance(int i) const {
    if (water(i) || continent[i] < 0) return 4;
    int best = 4;
    for (int q = -3; q <= 3; ++q) for (int r = -3; r <= 3; ++r) {
        int d = norm(q,r);
        if (d >= best) continue;
        int j = offset(i,q,r);
        if (j >= 0 && !water(j) && continent[j] != continent[i]) best = d;
    }
    return best;
}

void World::add_volcanoes() {
    rng.map.set_stage("volcanoes");
    Grid boundary = grid(), placed, ids;
    int lands = 0, borders = 0;
    for (int i = 0; i < N; ++i) {
        boundary[i] = boundary_distance(i);
        if (boundary[i] <= 3) ++borders;
        if (plots[i] != ocean) ++lands;
        if (continent[i] >= 0 && std::find(ids.begin(),ids.end(),continent[i]) == ids.end())
            ids.push_back(continent[i]);
    }
    std::sort(ids.begin(),ids.end());
    // Order observed for two ascending integer keys inserted into an empty HKS table.
    if (ids.size() == 2 && ((ids[0] >= 3 && ids[0]%2) || (ids[0] == 0 && ids[1] == 1)))
        std::swap(ids[0],ids[1]);
    const double desired = lands / (50.0*(8-age_));
    if (!lands) return;
    const double scale = borders / (desired * 2 / 3);
    const int bounds[] = {0, int(scale*.7), int(scale), int(scale*1.5)};
    constexpr int peaks[] = {0,42,24,6}, slopes[] = {0,50,40,30};
    constexpr std::string_view labels[] = {"","Volcano on boundary","Volcano 1 from boundary",
                                           "Volcano 2 from boundary"};
    auto near = [&](int i, int radius) {
        return std::any_of(placed.begin(),placed.end(),[&](int j){ return distance(i,j) <= radius; });
    };
    std::array<Grid,43> lonely;
    int total = 0;
    columns([&](int i) {
        if (plots[i] == ocean || near(i,3)) return;
        int n = count(i,[&](int j){ return is_mountain(j); });
        if (n == 6) return;
        int d = boundary[i];
        if (d > 3) {
            if (plots[i] == mountain && (n == 0 || n == 2 || n == 3)) {
                lonely.at(continent[i]).push_back(i);
                ++total;
            }
            return;
        }
        int base = terrain[i] / 3 * 3;
        if (rng.map.get(bounds[d],labels[d]) == 0) {
            terrain[i] = base+2;
            feature[i] = volcano;
            placed.push_back(i);
        } else if (rng.map.get(100,"Mountain near boundary") < peaks[d]) {
            terrain[i] = base+2;
        } else if (rng.map.get(100,"Hill near boundary") < slopes[d]) {
            terrain[i] = base+1;
        }
    });
    // Megadisasters changes only the second pass, after boundary RNG and terrain edits.
    const double remaining = (options_.apocalypse ? 2*desired + 2 : desired) - placed.size();
    if (remaining <= 0 || !total) return;
    for (int id : ids) {
        Grid& candidates = lonely[id];
        double quota = remaining*candidates.size()/total;
        shuffle(candidates);
        int added = 0;
        for (int i : candidates) {
            if (near(i,4)) continue;
            feature[i] = volcano;
            placed.push_back(i);
            if (++added >= quota) break;
        }
    }
}
} // namespace civseed
