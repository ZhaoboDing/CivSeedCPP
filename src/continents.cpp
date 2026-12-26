#include "civseed/world.hpp"
#include <numeric>
#include <stdexcept>

namespace civseed {

void World::recalculate() {
    areas.clear();
    area.assign(N,-1);
    Grid queue;
    queue.reserve(N);
    Grid sizes(N,0);
    // Passability and water are stable for this flood fill. Evaluate each
    // tile once, including ice and blocking wonders.
    std::vector<unsigned char> kind(N);
    bool split_water=false;
    for (int i=0;i<N;++i) {
        kind[i]=2*int(water(i))+int(impassable(i));
        split_water|=feature[i]==ice || wonder(feature[i]);
    }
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
                if (j < 0 || area[j] >= 0 || kind[j]!=kind[i])
                    continue;
                area[j] = id;
                queue.push_back(j);
            }
        }
        group.size = static_cast<int>(queue.size());
        areas.push_back(group);
        if (group.water) for (int j : queue) sizes[j] = group.size;
    }
    // Ice and impassable wonders split areas but do not split bodies of water.
    if (split_water) {
        sizes.assign(N,0);
        for (int i=0;i<N;++i) if (water(i) && !sizes[i]) {
            queue.assign(1,i);
            sizes[i]=1;
            for (std::size_t k=0;k<queue.size();++k)
                for (int j : neighbors(queue[k])) if (j>=0 && water(j) && !sizes[j]) {
                    sizes[j]=1;
                    queue.push_back(j);
                }
            for (int j : queue) sizes[j]=int(queue.size());
        }
    }
    water_size.swap(sizes);
}

namespace {
constexpr int outside = -1, unclaimed = -2;
// The engine's BFS tie order differs from the normal direction enum.
constexpr int flood_order[]{0,4,2,3,1,5};
void spread(const World& w, Grid& labels, Grid& queue, int target) {
    for (std::size_t k = 0; k < queue.size(); ++k) {
        int i = queue[k];
        for (int d : flood_order) {
            int j = w.adj(i,d);
            if (j < 0 || labels[j] != target) continue;
            labels[j] = labels[i];
            queue.push_back(j);
        }
    }
}

bool edge(const World& w, const Grid& g, int i) {
    return w.any(i,[&](int j) { return g[j] == outside; });
}

// Incremental farthest-point selection, adapted from legengen/Civ6SeedLab-CPP
// (MIT). The old multi-source BFS started with the boundary, then the centers
// in insertion order. At equal depth an earlier source always visits first.
Grid select_centers(const World& w, const Grid& mask, int parts) {
    Grid seeds, queue;
    queue.reserve(2*w.N);
    Grid distance(w.N,outside);
    std::vector<unsigned char> owner(w.N);
    for (int i=0;i<w.N;++i) if (mask[i]==unclaimed) {
        if (edge(w,mask,i)) {
            distance[i]=0;
            queue.push_back(i);
        } else distance[i]=w.N;
    }
    if (queue.empty()) return seeds;

    struct Wave { std::size_t begin, end; };
    std::vector<Wave> waves;
    waves.reserve(parts);
    for (int t=0;t<parts;++t) {
        const auto begin=t ? queue.size() : 0;
        if (t) {
            const int seed=seeds.back();
            if (!distance[seed]) break; // thin landmass, all cells on the boundary
            distance[seed]=0;
            owner[seed]=static_cast<unsigned char>(t);
            queue.push_back(seed);
        }
        for (std::size_t k=begin;k<queue.size();++k) {
            const int i=queue[k], next=distance[i]+1;
            for (int d:flood_order) {
                const int j=w.adj(i,d);
                // A tie belongs to the old wave. Beyond it this wave cannot
                // improve the distance along the same path either.
                if (j<0 || distance[j]<=next) continue;
                distance[j]=next;
                owner[j]=static_cast<unsigned char>(t);
                queue.push_back(j);
            }
        }
        waves.push_back({begin,queue.size()});
        // Only the last surviving visit of each wave can be the old BFS
        // tail. Among equally distant tails, take the later wave.
        int last=-1;
        for (int r=0;r<=t;++r) {
            auto& wave=waves[r];
            while (wave.end>wave.begin && owner[queue[wave.end-1]]!=r) --wave.end;
            if (wave.end==wave.begin) continue;
            const int i=queue[wave.end-1];
            if (last<0 || distance[i]>=distance[last]) last=i;
        }
        if (t && !distance[last]) break; // only previously selected sources remain
        seeds.push_back(last);
    }
    return seeds;
}
} // namespace

void World::stamp_continents() {
    rng.map.set_stage("continents");
    Grid types(43);
    std::iota(types.begin(),types.end(),0);
    for (int i = 0; i < 43; ++i) std::swap(types[i],types[i+rng.map.get(43-i,"")]);

    const int target = size_info().continents;
    int land_count = 0;
    Grid ids;
    for (int i = 0; i < static_cast<int>(areas.size()); ++i) {
        if (areas[i].water) continue;
        land_count += areas[i].size;
        ids.push_back(i);
    }
    if (ids.empty()) return;
    std::stable_sort(ids.begin(),ids.end(),[&](int a,int b){return areas[a].size > areas[b].size;});
    int limit = land_count / target / 3;
    if (areas[ids.front()].size < limit) {
        if (int(ids.size()) < target) return;
        limit = areas[ids[target-1]].size;
    }
    int count = 0;
    while (count < target && count < int(ids.size()) && areas[ids[count]].size > limit) ++count;
    const int cores = std::max(count,1);
    Grid divisions(cores,1);
    // A split reduces the priority of its landmass. Equal ratios move down.
    for (int extra=count; extra<target; ++extra) {
        ++divisions[0];
        for (int j=1;j<cores;++j) {
            if (float(areas[ids[j-1]].size)/divisions[j-1] >
                float(areas[ids[j]].size)/divisions[j]) break;
            std::swap(ids[j-1],ids[j]);
            std::swap(divisions[j-1],divisions[j]);
        }
    }
    int regions = 0;
    for (int k = 0; k < cores; ++k) {
        int slot = ids[k];
        const int parts = divisions[k];
        Grid g,seeds;
        auto matches = [&](int i) { return (area[i]&65535) == slot; };
        if (parts > 1) {
            g.assign(N,outside);
            for (int i = 0; i < N; ++i)
                if (matches(i) || (!water(i) && this->count(i,matches) >= 5)) g[i] = unclaimed;
            seeds=select_centers(*this,g,parts);
        }
        if (seeds.empty()) {
            if (areas[slot].mountains) continue;
            for (int i = 0; i < N; ++i) if (matches(i)) continent[i] = types[regions];
            ++regions;
        } else {
            for (int i : seeds) g[i] = types[regions++];
            spread(*this,g,seeds,unclaimed);
            for (int i = 0; i < N; ++i) if (g[i] >= 0) continent[i] = g[i];
        }
    }

    // A small disconnected land area takes a single label at its axial centroid.
    struct Centroid { int q=0,r=0,label=outside; bool small=false; };
    std::vector<Centroid> centers(areas.size());
    bool has_islands=false;
    for (std::size_t k=cores;k<ids.size();++k) if (!areas[ids[k]].mountains) {
        centers[ids[k]].small=true;
        has_islands=true;
    }
    Grid labels=continent,queue;
    queue.reserve(N);
    if (has_islands) {
        // Accumulate every island at once. Truncate signed axial coordinates
        // exactly as in the scalar per-area calculation.
        for (int i=0;i<N;++i) {
            if (impassable(i)) labels[i]=outside;
            auto& c=centers[area[i]&65535];
            if (c.small) { c.q+=axial_x(i); c.r+=i/W; }
        }
        for (int k=0;k<regions;++k)
            for (int i=0;i<N;++i)
                if (labels[i]==types[k] && edge(*this,labels,i)) queue.push_back(i);
        spread(*this,labels,queue,outside);
        for (std::size_t k=cores;k<ids.size();++k) {
            auto& c=centers[ids[k]];
            if (!c.small) continue;
            int n=areas[ids[k]].size;
            int center=cell(c.q/n+(c.r/n)/2,c.r/n);
            if (center>=0) c.label=labels[center];
        }
        for (int i=0;i<N;++i)
            if (continent[i]<0) continent[i]=centers[area[i]&65535].label;
        labels=continent;
    }
    queue.clear();
    for (int i = 0; i < N; ++i)
        if (labels[i] >= 0 && edge(*this,labels,i)) queue.push_back(i);
    spread(*this,labels,queue,outside);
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

namespace {
// Integer-key traversal in the script VM. Dense positive indices precede
// the hash slots. A growing table reinserts the old slots in reverse order.
Grid table_order(const Grid& keys) {
    Grid dense, slots;
    int extent = 0;
    auto insert = [&](int key) {
        if (key > 0 && key <= extent) {
            dense.push_back(key);
            return;
        }
        int mask = int(slots.size())-1;
        int pos = key & mask;
        if (slots[pos] >= 0) {
            int free = mask;
            while (slots.at(free) >= 0) --free;
            if ((slots[pos]&mask) != pos) slots[free] = slots[pos];
            else pos = free;
        }
        slots[pos] = key;
    };
    int used = 0;
    for (int key : keys) {
        if (used == int(slots.size()+dense.size()) && !(key>0 && key<=extent)) {
            Grid old = std::move(slots);
            for (int n=1; n<=2*(used+1); n*=2) {
                int found = std::count_if(keys.begin(), keys.begin()+used+1,
                    [n](int i){return i>0 && i<=n;});
                if (found*2>n) extent = n;
            }
            int capacity = 0;
            for (int i=0;i<=used;++i) capacity += keys[i]==0 || keys[i]>extent;
            int size = capacity ? 1 : 0;
            while (size < capacity) size *= 2;
            slots.assign(size,-1);
            for (auto it=old.rbegin(); it!=old.rend(); ++it) if (*it>=0) insert(*it);
        }
        insert(key);
        ++used;
    }
    std::sort(dense.begin(),dense.end());
    for (int id : slots) if (id>=0) dense.push_back(id);
    return dense;
}
}

void World::add_volcanoes() {
    rng.map.set_stage("volcanoes");
    Grid boundary(N,4),ids;
    // Four extra rows/columns on each side remove all wrapping and clipping
    // from the ring tests. Zero is water or outside, one is unlabelled land.
    const int pitch=W+8;
    std::vector<unsigned char> padded(pitch*(H+8)),blocked(N);
    auto pos=[&](int i){return i+8*(i/W)+4*pitch+4;};
    for (int y=0;y<H;++y) {
        auto row=padded.data()+(y+4)*pitch+4;
        for (int x=0;x<W;++x) {
            int i=y*W+x;
            row[x]=water(i) ? 0 : continent[i]+2;
        }
        if (wraps) for (int j=0;j<4;++j) {
            row[j-4]=row[W+j-4];
            row[W+j]=row[j];
        }
    }
    // Concentric axial rings, selected by row parity.
    int offsets[2][36];
    for (int y=0;y<2;++y) {
        int k=0;
        for (int d=1;d<=3;++d)
            for (int r=-d;r<=d;++r) for (int q=-d;q<=d;++q)
                if (norm(q,r)==d) offsets[y][k++]=r*pitch+q+(y+4+r)/2-2;
    }
    auto border=[&](int i) {
        auto p=padded.data()+pos(i);
        if (*p<2) return 4;
        auto off=offsets[(i/W)&1];
        for (int k=0;k<36;++k) {
            auto v=p[off[k]];
            if (v && v!=*p) return k<6 ? 1 : k<18 ? 2 : 3;
        }
        return 4;
    };
    int lands = 0, borders = 0;
    for (int i = 0; i < N; ++i) {
        boundary[i] = border(i);
        if (boundary[i] <= 3) ++borders;
        if (plots[i] != ocean) ++lands;
        if (continent[i] >= 0 && std::find(ids.begin(),ids.end(),continent[i]) == ids.end())
            ids.push_back(continent[i]);
    }
    std::sort(ids.begin(),ids.end());
    ids = table_order(ids);
    const bool primal = options_.script==Script::primordial;
    const double desired = primal ? lands*4.0/(50*(5-age_/2)) : lands / (50.0*(8-age_));
    if (!lands) return;
    const double scale = borders / (desired * 2 / 3);
    const int bounds[] = {0, int(scale*.7), int(scale), int(scale*1.5)};
    constexpr int peaks[] = {0,42,24,6}, slopes[] = {0,50,40,30};
    constexpr std::string_view labels[] = {"","Volcano on boundary","Volcano 1 from boundary",
                                           "Volcano 2 from boundary"};
    int placed=0;
    auto place=[&](int i) {
        feature[i]=volcano;
        ++placed;
        // Mark the exclusion disks once instead of scanning all earlier
        // volcanoes at every tile. The second pass also excludes ring four.
        for (int q=-4;q<=4;++q) for (int r=-4;r<=4;++r) {
            int d=norm(q,r);
            if (d>4) continue;
            int j=offset(i,q,r);
            if (j>=0) blocked[j]|=d<=3 ? 3 : 1;
        }
    };
    std::array<Grid,43> lonely;
    int total = 0;
    columns([&](int i) {
        if (plots[i] == ocean || (blocked[i]&2)) return;
        int n = count(i,[&](int j){ return is_mountain(j); });
        if (n == 6) return;
        int d = boundary[i];
        if (d > 3) {
            if (continent[i]>=0 && plots[i] == mountain && (n == 0 || n == 2 || n == 3)) {
                lonely.at(continent[i]).push_back(i);
                ++total;
            }
            return;
        }
        int base = terrain[i] / 3 * 3;
        if (rng.map.get(bounds[d],labels[d]) == 0) {
            terrain[i] = base+2;
            place(i);
        } else if (rng.map.get(100,"Mountain near boundary") <
                   peaks[d]/(primal && any(i,[&](int j){return feature[j]==volcano;}) ? 2 : 1)) {
            terrain[i] = base+2;
        } else if (rng.map.get(100,"Hill near boundary") < slopes[d]) {
            terrain[i] = base+1;
        }
    });
    // Megadisasters changes only the second pass, after boundary RNG and terrain edits.
    const double remaining = (options_.apocalypse && !primal ? 2*desired + 2 : desired) - placed;
    if (remaining <= 0 || !total) return;
    for (int id : ids) {
        Grid& candidates = lonely[id];
        double quota = remaining*candidates.size()/total;
        shuffle(candidates);
        int added = 0;
        for (int i : candidates) {
            if (blocked[i]) continue;
            place(i);
            if (++added >= quota) break;
        }
    }
}
} // namespace civseed
