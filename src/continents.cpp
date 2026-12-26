#include "civseed/world.hpp"
#include "components.hpp"
#include "rings.hpp"
#include "map_avx2.hpp"
#include <numeric>
#include <stdexcept>

namespace civseed {

void detail::Components::assign_areas(World& w, bool update_water) const {
    w.areas.clear();
    const bool has_coast=std::any_of(w.water_size.begin(),w.water_size.end(),[](int n){return n>=10;});
    // Coast checks refer to the previous water sizes until all runs have
    // been classified, including cells visited after an adjacent water run.
    Grid sizes;
    if (update_water) sizes.resize(w.N);
    visit([&](int i,int end,int first,int size) {
        if (i==first) {
            int slot=int(w.areas.size());
            w.area[i]=((slot+1)<<16)|slot;
            w.areas.push_back({w.water(i),w.is_mountain(i),size});
        }
        int id=w.area[first];
        auto& group=w.areas[id&65535];
        int water_size=group.water ? size : 0;
        int rivers=0;
        for (;i<end;++i) {
            w.area[i]=id;
            if (update_water) sizes[i]=water_size;
            rivers+=(w.river[0][i] | w.river[1][i] | w.river[2][i])!=0;
            if (has_coast && !group.flat_coast && !group.water && w.terrain[i]%3==0 && w.coastal(i,10))
                group.flat_coast=true;
        }
        group.rivers+=rivers;
    });
    if (update_water) w.water_size.swap(sizes);
}

void World::recalculate() {
    detail::Components groups;
    std::vector<unsigned char> kind(N);
    // Before ice and wonders, terrain alone determines the components.
    // Reduce to an integer flag so the common pass can be vectorized.
    int special=0;
    for (int i=0;i<N;++i) {
        kind[i]=water(i) ? 2 : int(unsigned(terrain[i])%3==2 && terrain[i]>=0);
        special|=int(feature[i]!=-1) & int(feature[i]!=volcano);
    }
    bool split_water=false;
    if (special) for (int i=0;i<N;++i) if (feature[i]==ice || wonder(feature[i])) {
        kind[i]=2*int(water(i))+int(impassable(i));
        split_water=true;
    }
    groups.build(*this,kind);
    groups.assign_areas(*this,!split_water);
    // Ice and impassable wonders split areas but do not split bodies of water.
    if (split_water) {
        for (auto& k:kind) k>>=1;
        groups.build(*this,kind);
        groups.water_sizes(*this);
    }
}

namespace {
constexpr int outside = -1, unclaimed = -2;
// The engine's BFS tie order differs from the normal direction enum.
constexpr int flood_order[]{0,4,2,3,1,5};
void spread(const World& w, Grid& labels, Grid& queue) {
    for (std::size_t k = 0; k < queue.size(); ++k) {
        int i = queue[k];
        for (int d : flood_order) {
            int j = w.adj(i,d);
            if (j < 0 || labels[j] != unclaimed) continue;
            labels[j] = labels[i];
            queue.push_back(j);
        }
    }
}

bool edge(const World& w, const Grid& g, int i) {
    return w.any(i,[&](int j) { return g[j] == outside; });
}

// The last two floods cross any terrain. The nearest source on a hex ring
// wins, with the initial queue order breaking ties. Query only the tiles
// whose labels are read. A shortest path from a nearest source has no
// intervening source, so this also matches seeding just the boundary.
int nearest(const World& w,const detail::Rings& rings,int i,auto rank) {
    int best=w.N;
    int k=0;
    for (int d=1;d<=4;++d) {
        for (;k<detail::disk_end(d);++k) {
            int j=rings[i][k];
            if (j!=w.N) best=std::min(best,rank(j));
        }
        if (best<w.N) return best;
    }
    // Remote islands can be farther away than the cached four rings.
    for (int d=5;d<=w.W+w.H;++d) {
        for (int r=-d;r<=d;++r) {
            int lo=std::max(-d,-d-r), hi=std::min(d,d-r);
            int step=std::abs(r)==d ? 1 : hi-lo;
            for (int q=lo;q<=hi;q+=step) {
                int j=w.offset(i,q,r);
                if (j>=0) best=std::min(best,rank(j));
            }
        }
        if (best<w.N) break;
    }
    return best;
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
            seeds.reserve(N);
            spread(*this,g,seeds);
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
    if (!regions) return;
    const auto& rings=detail::rings(*this);
    if (has_islands) {
        // First pass orders sources by continent, ignoring impassable plots.
        // Compute every centroid against the same set of mainland labels.
        std::array<int,43> order;
        order.fill(N);
        for (int k=0;k<regions;++k) order[types[k]]=k;
        auto rank=[&](int j) {
            return continent[j]<0 || impassable(j) ? N : order[continent[j]];
        };
        for (int i=0;i<N;++i) {
            auto& c=centers[area[i]&65535];
            if (c.small) { c.q+=axial_x(i); c.r+=i/W; }
        }
        for (std::size_t k=cores;k<ids.size();++k) {
            auto& c=centers[ids[k]];
            if (!c.small) continue;
            int n=areas[ids[k]].size;
            int center=cell(c.q/n+(c.r/n)/2,c.r/n);
            if (center<0) continue;
            int code=rank(center);
            if (code==N) code=nearest(*this,rings,center,rank);
            if (code<N) c.label=types[code];
        }
        for (int i=0;i<N;++i)
            if (continent[i]<0) continent[i]=centers[area[i]&65535].label;
    }
    // Final pass uses plot index for ties. Newly assigned cells must not
    // become additional sources while processing the remaining plots.
    const Grid labels=continent;
    for (int i=0;i<N;++i) if (labels[i]<0 && (!water(i) || lake(i))) {
        int source=nearest(*this,rings,i,[&](int j){return labels[j]<0 ? N : j;});
        if (source<N) continent[i]=labels[source];
    }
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

// Water and off-map positions use zero, unlabelled land uses one.
std::vector<unsigned char> detail::borders(const World& w) {
    std::vector<unsigned char> result(w.N,4);
#ifdef CIVSEED_HAS_AVX2
    static const bool avx2=avx2_available();
    if (avx2 && w.W>=32) {
        const int width=w.W, pitch=width+8;
        std::vector<unsigned char> padded(pitch*(w.H+8));
        for (int y=0;y<w.H;++y) {
            auto row=padded.data()+(y+4)*pitch+4;
            for (int x=0;x<width;++x) {
                int i=y*width+x;
                row[x]=w.water(i) ? 0 : w.continent[i]+2;
            }
            if (w.wraps) for (int j=0;j<4;++j) {
                row[j-4]=row[width+j-4];
                row[width+j]=row[j];
            }
        }
        borders_avx2(padded.data(),result.data(),width,w.H);
        return result;
    }
#endif
    const auto& nearby=rings(w);
    std::vector<unsigned char> labels(w.N+1);
    for (int i=0;i<w.N;++i) labels[i]=w.water(i) ? 0 : w.continent[i]+2;
    for (int i=0;i<w.N;++i) if (labels[i]>=2) {
        for (int k=0;k<36;++k) {
            auto c=labels[nearby[i][k]];
            if (c && c!=labels[i]) {
                result[i]=k<6 ? 1 : k<18 ? 2 : 3;
                break;
            }
        }
    }
    return result;
}

void World::add_volcanoes() {
    rng.map.set_stage("volcanoes");
    auto boundary=detail::borders(*this);
    Grid ids;
    std::array<bool,43> seen{};
    const auto& rings=detail::rings(*this);
    std::vector<unsigned char> blocked(N+1);
    int lands = 0, borders = 0;
    for (int i = 0; i < N; ++i) {
        if (boundary[i] <= 3) ++borders;
        if (plots[i] != ocean) ++lands;
        if (continent[i]>=0) seen[continent[i]]=true;
    }
    for (int i=0;i<int(seen.size());++i) if (seen[i]) ids.push_back(i);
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
        blocked[i]=3;
        for (int k=0;k<60;++k) blocked[rings[i][k]]|=k<36 ? 3 : 1;
    };
    std::array<Grid,43> lonely;
    int total = 0;
    columns([&](int i) {
        if (plots[i] == ocean || (blocked[i]&2)) return;
        int d=boundary[i];
        if (d>3 && plots[i]!=mountain) return;
        int n=count(i,[&](int j){ return is_mountain(j); });
        if (n==6) return;
        if (d > 3) {
            if (continent[i]>=0 && (n == 0 || n == 2 || n == 3)) {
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
