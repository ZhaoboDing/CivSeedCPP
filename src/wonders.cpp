#include "batch.hpp"
#include "rings.hpp"
#include "civseed/order.hpp"
#include <bit>

namespace civseed {
namespace {
constexpr int bit(int i) { return 1 << i; }
constexpr int fertile = bit(0)|bit(1)|bit(3)|bit(4), warm = fertile|bit(6)|bit(7);
constexpr int cold = bit(9)|bit(10)|bit(12)|bit(13), woods = fertile|bit(9)|bit(10);
constexpr int peaks = bit(2)|bit(5)|bit(8)|bit(11)|bit(14);
constexpr int flats = bit(0)|bit(3), desert = bit(6)|bit(7);
enum Shape { normal, dover, east, fjord, causeway, elbow, line, south };
struct Rule {
    int id, size, valid;
    bool blocks;
    Shape shape = normal;
    int avoid = 0, require = 0, adjacent_feature = -1;
};
// Ordered XP2 placement constraints for the installed rules profile.
constexpr Rule rules[] = {
    {6,2,bit(15),false}, {7,2,bit(1)|bit(4),false,dover},
    {8,1,bit(3)|bit(9),false}, {9,2,bit(0)|bit(6),false,normal,peaks},
    {10,3,peaks-bit(14),true,normal,0,warm|cold}, {11,2,bit(15),true},
    {12,1,peaks-bit(14),true,normal,peaks}, {13,4,flats,false,normal,bit(12)},
    {14,3,fertile,true,fjord}, {15,2,woods,true,east,peaks|bit(6)|bit(12)},
    {16,1,woods,true,normal,peaks}, {17,2,bit(3)|bit(9),true,east,peaks,0,World::forest},
    {18,2,bit(15),false}, {19,2,cold,true,east,0,cold},
    {20,3,woods-bit(0)-bit(1),true,fjord}, {21,2,flats|bit(15),true,causeway},
    {22,1,desert,true,normal,peaks|fertile|cold}, {23,1,desert,true},
    {24,3,desert,false}, {25,2,flats,false}, {26,1,bit(2)|bit(5),true,normal,0,warm|cold},
    {27,4,63,true,elbow}, {28,4,bit(9)|bit(10),false}, {29,3,peaks,true,line},
    {36,4,63,false}, {37,1,woods|desert,true}, {38,3,56,false},
    {39,1,fertile,true,normal,0,0,World::jungle}, {40,2,warm,true},
    {41,1,bit(2)|bit(5),true,normal,0,warm|cold}, {42,4,desert|bit(8),false},
    {43,3,bit(16),false,normal,bit(15)}, {44,1,warm,false}, {45,3,warm,true,south}
};

using Mask = std::uint64_t;
static_assert(std::size(rules)<=64);
constexpr Mask flag(int id) {
    for (std::size_t k=0;k<std::size(rules);++k)
        if (rules[k].id==id) return Mask{1}<<k;
    return 0;
}
constexpr auto by_terrain=[] {
    std::array<Mask,World::deep+1> allow{};
    for (int t=0;t<=World::deep;++t)
        for (auto& r:rules) if (r.valid & bit(t)) allow[t]|=flag(r.id);
    return allow;
}();
// During the first candidate pass no earlier wonder can exclude a tile.
// Only rules with actual neighborhood requirements need additional().
constexpr Mask neighborhood=[] {
    Mask checks=flag(6)|flag(8)|flag(9)|flag(11)|flag(18)|flag(20)|flag(25);
    for (auto& r:rules)
        if (r.avoid || r.require || r.adjacent_feature>=0) checks|=flag(r.id);
    return checks;
}();
constexpr Mask on_lake=flag(8)|flag(9)|flag(25);
constexpr Mask near_coast=flag(7)|flag(14)|flag(20)|flag(21)|flag(41);
constexpr Mask ice_sensitive=flag(6)|flag(11)|flag(18)|flag(43);

struct Layout {
    int a=-1, b=-1, c=-1, d=-1;
    bool empty() const { return a<0; }
};

struct Wonders {
    World& w;
    Grid existing, near_ice;

    // Apply the common constraints once per tile. During placement, terrain
    // and features can change, so recheck the selected rule against live data.
    Mask allowed(int i, Mask mask, bool ignore, const std::uint8_t* rivers) const {
        if (i<0 || (!ignore && w.feature[i]>=0)) return 0;
        mask &= w.lake(i) ? on_lake : by_terrain[w.terrain[i]];
        if (near_ice[i]) mask &= ~ice_sensitive;
        if (!mask) return 0;
        bool near = rivers ? (rivers[i] || w.any(i,[&](int j){return rivers[j];})) : w.near_river(i);
        if (near) mask &= flag(18);
        if (!mask) return 0;
        mask &= w.coastal(i,10) ? near_coast : ~flag(7);
        for (Mask left=existing.empty() ? mask&neighborhood : mask;left;left&=left-1) {
            int k=std::countr_zero(left);
            if (!additional(i,rules[k])) mask &= ~(Mask{1}<<k);
        }
        return mask;
    }
    bool valid(int i, const Rule& r, bool ignore) const {
        return allowed(i,Mask{1}<<(&r-rules),ignore,nullptr)!=0;
    }
    bool additional(int i, const Rule& r) const {
        int f=r.id;
        if (w.wonder_lake(f) && w.any(i,[&](int j){return w.lake(j);})) return false;
        if ((f == 9 || f == 20) && w.any(i,[&](int j){return w.feature[j] >= 0;})) return false;
        if (r.avoid && w.any(i,[&](int j){return r.avoid & bit(w.terrain[j]);})) return false;
        if (r.require && !w.any(i,[&](int j){return r.require & bit(w.terrain[j]);})) return false;
        if (r.adjacent_feature >= 0 && !w.any(i,[&](int j){return w.feature[j] == r.adjacent_feature;}))
            return false;
        if (f == 6 || f == 18 || f == 11) {
            bool touches = w.any(i,[&](int j){return !w.water(j);});
            if (f != 11) return touches && far_enough(i);
            if (touches) return false;
            for (int x = -3; x <= 3; ++x) for (int y = -3; y <= 3; ++y) {
                int j = w.offset(i,x,y);
                if (j >= 0 && w.norm(x,y) <= 3 && !w.water(j)) return far_enough(i);
            }
            return false;
        }
        return far_enough(i);
    }
    bool far_enough(int i) const {
        for (int p : existing) if (w.distance(i,p) <= 8) return false;
        return true;
    }
    Layout layout(int i, const Rule& r, bool ignore = false) const {
        if (!valid(i,r,ignore)) return {};
        return shape(i,r,[&](int j){return valid(j,r,ignore);});
    }
    Layout shape(int i, const Rule& r, auto ok) const {
        if (r.size == 1) return {i};
        const auto& a = w.neighbors(i);
        auto wet = [&](int j){ return j >= 0 && w.water(j); };
        auto salt = [&](int j){ return wet(j) && !w.lake(j); };
        if (r.shape == east) return ok(a[1]) ? Layout{i,a[1]} : Layout{};
        if (r.shape == south) return ok(a[2]) && ok(a[3]) ? Layout{i,a[2],a[3]} : Layout{};
        if (r.shape == dover) {
            int j = -1;
            if (salt(a[4]) && wet(a[3])) j = a[2];
            else if (salt(a[3]) && salt(a[2])) j = a[1];
            else if (salt(a[2]) && salt(a[1])) j = a[0];
            return ok(j) ? Layout{i,j} : Layout{};
        }
        if (r.shape == causeway) {
            if (!w.water(i) && !w.is_hill(i))
                for (int d : {3,2,4,1,5,0}) if (salt(a[d])) return {i,a[d]};
            return {};
        }
        if (r.shape == fjord) {
            for (int p : a) if (p < 0 || wet(p)) return {};
            for (int d : {2,1,3,4,0,5}) {
                int e = (d+1)%6;
                if (!ok(a[d]) || !ok(a[e])) continue;
                if (wet(w.adj(a[d],d)) && wet(w.adj(a[e],d)) && wet(w.adj(a[e],e)))
                    return {i,a[d],a[e]};
                break;
            }
            return {};
        }
        for (int d = 0; d < 6; ++d) {
            int j = a[d];
            if (!ok(j)) continue;
            if (r.size == 2) return {i,j};
            int k = r.shape == elbow || r.shape == line ? w.adj(j,d) : a[(d+1)%6];
            if (!ok(k)) continue;
            if (r.size == 3) return {i,j,k};
            int l = r.shape == elbow ? a[(d+5)%6] : w.adj(k,d);
            if (ok(l)) return {i,j,k,l};
        }
        return {};
    }

    void set(int i, const Rule& r) {
        // The single-tile setter writes directly. Mirror can clear a required
        // neighbor between collecting its center choices and applying one.
        Layout tiles = r.size == 1 ? Layout{i} : layout(i,r,r.shape == normal);
        // The ordinary placement path resets the anchor even when an earlier
        // wonder now excludes part of the footprint. No new feature is set.
        if (tiles.empty() && r.shape == normal && !w.water(i))
            w.terrain[i] -= w.terrain[i]%3;
        for (int p : {tiles.a,tiles.b,tiles.c,tiles.d}) {
            if (p<0) break;
            existing.push_back(p);
            w.feature[p] = r.id;
            if (w.wonder_lake(r.id)) {
                if (!w.water(p)) for (int d = 0; d < 6; ++d) {
                    int j = w.adj(p,d);
                    if (j >= 0) w.cliff[(d+2)%3][d >= 1 && d <= 3 ? p : j] = 0;
                }
                w.terrain[p] = World::coast;
            }
            if (r.shape != normal) for (int d = 0; d < 6; ++d) {
                int j = w.adj(p,d);
                if (j >= 0 && w.water(j)) w.cliff[(d+2)%3][d >= 1 && d <= 3 ? p : j] = 1;
            }
            if (!w.water(p)) w.terrain[p] -= w.terrain[p]%3;
        }
    }
};
} // namespace

static bool blocks_movement(int feature, bool mountain) {
    if (World::wonder(feature)) return rules[feature<30 ? feature-6 : feature-12].blocks;
    return mountain || feature==World::ice;
}

bool World::impassable(int i) const {
    return blocks_movement(feature[i],is_mountain(i));
}

// Export the same terrain masks and ordered rules used by CPU placement.
// Each mask uses two words. Six words per rule follow the twenty masks.
std::vector<std::uint32_t> detail::wonder_rules() {
    static_assert(std::size(rules)==34 && World::deep==16);
    std::vector<std::uint32_t> table;
    auto mask=[&](Mask v){table.push_back(std::uint32_t(v));table.push_back(std::uint32_t(v>>32));};
    for (auto v:by_terrain) mask(v);
    mask(on_lake);mask(near_coast);mask(ice_sensitive);
    for (auto& r:rules) {
        for (int v:{r.id,r.size,int(r.shape),r.avoid,r.require,r.adjacent_feature+1}) table.push_back(v);
    }
    return table;
}

void World::add_wonders() { place_wonders({}); }

void detail::BatchItem::restore_wonders(World& w,std::span<const std::uint32_t> packed) {
    w.place_wonders(packed);
    ++w.step_;
}

static Grid ice_mask(World& w) {
    int N=w.N;
    Grid near_ice(N);
    // The ice exclusion radius is identical for all four water wonders.
    Grid queue;
    for (int i=0; i<N; ++i) if (w.feature[i]==World::ice) {
        near_ice[i]=1;
        queue.push_back(i);
    }
    std::size_t head=0;
    for (int d=0; d<std::min(N/256,24) && head<queue.size(); ++d) {
        const auto end=queue.size();
        while (head<end) {
            int i=queue[head++];
            for (int j : w.neighbors(i)) if (j>=0 && !near_ice[j]) {
                near_ice[j]=1;
                queue.push_back(j);
            }
        }
    }
    return near_ice;
}

detail::WonderCandidates detail::wonder_candidates(World& w,std::span<const std::uint32_t> packed,Grid& near_ice) {
    const int W=w.W,H=w.H,N=w.N;
    WonderCandidates candidates;
    Wonders placement{w,{},{}};
    if (!packed.empty()) {
        const int stride=(W+31)/32;
        if (packed.size()<std::size_t(stride*H) || (packed.size()-stride*H)%2)
            throw std::runtime_error("invalid GPU candidate row");
        placement.near_ice.resize(N);
        for (int i=0;i<N;++i)
            placement.near_ice[i]=(packed[i/W*stride+(i%W)/32]>>((i%W)%32))&1;
        for (std::size_t p=stride*H;p<packed.size();p+=2) {
            int i=packed[p]&8191;
            Mask mask=(Mask(packed[p]>>13)<<32)|packed[p+1];
            if (i>=N || (mask>>std::size(rules))) throw std::runtime_error("invalid GPU candidate");
            for (;mask;mask&=mask-1) candidates[std::countr_zero(mask)].push_back(i);
        }
    } else {
        placement.near_ice=ice_mask(w);
        auto rivers=banks(w);
        std::vector<Mask> masks(N);
        for (int i=0;i<N;++i) masks[i]=placement.allowed(i,~Mask{0},false,rivers.data());
        // Tile-major traversal keeps each rule's candidates in the original order.
        for (int i=0;i<N;++i) for (Mask left=masks[i];left;left&=left-1) {
            int k=std::countr_zero(left);
            auto ok=[&](int j){return j>=0 && (masks[j] & (Mask{1}<<k));};
            if (!placement.shape(i,rules[k],ok).empty()) candidates[k].push_back(i);
        }
    }
    near_ice=std::move(placement.near_ice);
    return candidates;
}

void World::place_wonders(std::span<const std::uint32_t> packed) {
    rng.map.set_stage("wonders");
    Wonders placement{*this,{},{}};
    if (options_.script==Script::mirror) {
        placement.near_ice=ice_mask(*this);
        std::vector<std::pair<int,const Rule*>> choices;
        for (int x : {W/2-1,W/2}) for (int y : {H/2-1,H/2}) {
            int i=cell(x,y);
            feature[i]=-1;
            for (const auto& rule : rules)
                if (!placement.layout(i,rule).empty()) choices.emplace_back(i,&rule);
        }
        if (!choices.empty()) {
            auto [i,rule]=choices[rng.map.get(choices.size(),"Centered natural wonder")];
            placement.set(i,*rule);
        }
        return;
    }
    auto candidates=detail::wonder_candidates(*this,packed,placement.near_ice);
    // Placement rechecks the live world after each earlier wonder.
    std::vector<Ranked> choices;
    for (int k = 0; k < static_cast<int>(std::size(rules)); ++k) {
        if (!candidates[k].empty())
            choices.push_back({k,double(rng.map.get(100,"Natural Wonder Selection Roll"))});
    }
    highest_first(choices);
    Grid centers;
    for (const auto& choice : choices) {
        const Rule& rule = rules[choice.index];
        std::vector<Ranked> scores;
        scores.reserve(candidates[choice.index].size());
        for (int i : candidates[choice.index]) {
            int closest = 1000000;
            for (int j : centers) closest = std::min(closest,distance(i,j));
            int score = closest <= 10 ? 100*closest : 990+closest;
            scores.push_back({i,double(score+rng.map.get(100,"Natural Wonder Placement Score Adjust"))});
        }
        highest_first(scores,1);
        int p = scores.front().index;
        if (!placement.valid(p,rule,false)) continue;
        placement.set(p,rule);
        centers.push_back(p);
        if (int(centers.size()) == size_info().wonders) break;
    }
}

void World::add_fissures() {
    rng.map.set_stage("fissures");
    int oases = 0, placed = 0;
    auto distances=detail::borders(*this);
    for (bool boundary : {true,false}) {
        if (!boundary && 200*placed >= vegetation_land) break;
        Grid candidates;
        for (int i = 0; i < N; ++i) {
            if (impassable(i) || feature[i] >= 0 || water(i)) continue;
            if (boundary && terrain[i] == desert && !near_river(i) && !coastal(i,10)
                && !any(i,[&](int j){ return feature[j] >= 0; }) && 100*oases <= oasis_percent_*vegetation_land
                && rng.map.get(4,"Oasis Random") == 1) {
                feature[i] = oasis;
                ++oases;
            }
            if (feature[i] < 0 && (distances[i]<=3)==boundary) candidates.push_back(i);
        }
        if (!vegetation_land) break;
        shuffle(candidates);
        for (int i : candidates) {
            feature[i] = fissure;
            if (200*++placed >= vegetation_land) break;
        }
    }
}

void World::mark_lowlands() {
    // The ordinary script excludes lakes. Primordial accepts lake neighbors
    // and can even score a coastal water tile, so it needs a separate test.
    const bool primal=options_.script==Script::primordial;
    enum { open_water=1, local_lake=2, eruption=4, flat=16, sea=32, is_lake=64 };
    // Build the terrain/feature rules once. A wonder lake may already
    // count as a lake even when water sizes have not been refreshed.
    struct Tile {
        unsigned char flags;
        bool water_wonder, any_wonder;
        int ordinary, primordial;
    };
    static const auto tiles=[] {
        std::array<std::array<Tile,paititi+2>,deep+1> table{};
        for (int t=0;t<=deep;++t) for (int f=-1;f<=paititi;++f) {
            bool wet=t>=coast;
            bool blocked=blocks_movement(f,false);
            auto& tile=table[t][f+1];
            tile.flags=(wet && !blocked ? open_water : 0) | (wonder_lake(f) ? local_lake : 0) |
                       (f==volcano ? eruption : 0) | (wet ? sea : 0) |
                       (t%3==0 && !wonder(f) && !floodplain(f) ? flat : 0);
            int base=50*(int(f==marsh || floodplain(f))+int(wet));
            tile.any_wonder=wonder(f);
            tile.water_wonder=wet && tile.any_wonder;
            tile.ordinary=base-50*int(!wet && t%3!=0);
            tile.primordial=base-(wet ? 0 : 25*(t%3));
        }
        return table;
    }();
    auto tile=[&](int i) -> const Tile& {
        int f=feature[i]+1;
        static constexpr Tile empty{};
        if (unsigned(terrain[i])>deep) return empty;
        return tiles[terrain[i]][unsigned(f)<tiles[0].size() ? f : 0];
    };
    std::vector<unsigned char> flags(N);
    for (int i=0;i<N;++i) flags[i]=tile(i).flags | (lake(i) ? local_lake|is_lake : 0);
    detail::neighbor_flags(*this,flags);
    struct Rating { int index, score; };
    std::vector<Rating> scores;
    scores.reserve(N/16);
    for (int i=0;i<N;++i) {
        int mask=flags[i];
        bool nearby_lake=mask&local_lake;
        if (primal) {
            if (!(mask&flat) || (mask&eruption)) continue;
            if (nearby_lake ? (mask&is_lake) : (mask&(sea|open_water))!=open_water) continue;
        } else if ((mask&(flat|sea|open_water|local_lake|eruption))!=(flat|open_water)) continue;
        int score = 1000;
        if (primal || feature[i] != marsh) {
            score = on_river(i) ? 700 : 500;
            if (primal && nearby_lake && feature[i]!=marsh) score+=250;
            for (int j : neighbors(i)) {
                if (j < 0) continue;
                const auto& neighbor=tile(j);
                if (primal ? neighbor.any_wonder : neighbor.water_wonder) { score=0; break; }
                score+=primal ? neighbor.primordial : neighbor.ordinary;
            }
        }
        if (score>0) scores.push_back({i,score});
    }
    int n=int(scores.size())*(primal ? 68 : 45)/100;
    table_sort(scores,[](auto a,auto b){return a.score>b.score;},n);
    for (int i = 1; i <= n; ++i) lowland[scores[i-1].index] = (3*i-1)/n;
}
} // namespace civseed
