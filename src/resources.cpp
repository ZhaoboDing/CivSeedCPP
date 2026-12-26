#include "civseed/world.hpp"
#include "civseed/order.hpp"
#include <bit>

namespace civseed {
namespace {
using Mask = std::uint64_t;
constexpr Mask bits(auto... ids) { return ((Mask{1} << ids) | ...); }
struct Resource { int land, sea; Mask terrain, feature; };
constexpr Mask flat = bits(0,3), slope = bits(1,4,7,10), tropical = bits(2,3), wet = bits(31,32);
constexpr Mask shore = bits(15);
// XP2 resource index order. Entries without a placement frequency keep their index.
constexpr Resource rules[] = {
    {4,0,0,bits(2)}, {6,0,bits(0),0}, {4,0,slope|bits(13),0}, {0,17,shore,0},
    {4,0,bits(9,10),bits(3)}, {0,23,shore,bits(30)}, {6,0,bits(0),bits(5,31)},
    {4,0,slope,0}, {10,0,bits(0,1),0}, {10,0,bits(3),bits(0,32)},
    {2,0,flat,0}, {2,0,0,bits(2)}, {2,0,bits(0),bits(2)}, {2,0,flat,wet|bits(0)},
    {2,0,slope,bits(2)}, {2,0,0,tropical}, {2,0,bits(9),bits(3)}, {2,0,bits(3,4,7,10),0},
    {2,0,bits(3,6),0}, {2,0,bits(3,4,6),tropical}, {2,0,bits(0,3,9),0}, {2,0,bits(0,1,4),0},
    {2,0,bits(3),0}, {0,1,shore,0}, {2,0,bits(3,6,9),0}, {2,0,0,bits(3)},
    {2,0,bits(6,7,9,10),0}, {2,0,0,tropical}, {2,0,0,wet|bits(0,5)}, {2,0,bits(0,1),0},
    {2,0,flat,tropical}, {2,0,0,tropical|bits(5)}, {0,1,shore,0}, {2,0,flat,bits(3)},
    {},{},{},{},{},{},
    {7,0,bits(3,6,7),bits(2)}, {10,0,bits(1,4),bits(3)}, {11,0,flat,0}, {10,0,slope,0},
    {10,0,flat|bits(6,9),wet}, {10,8,bits(6,9,12,15),bits(0,5)},
    {5,0,flat|slope|bits(6,9,12,13),tropical}, {},{},
    {2,1,shore,tropical}, {2,0,bits(0),0}, {0,5,0,bits(30)}, {6,0,flat,wet},
    {2,0,flat,0}, {10,0,flat|slope|bits(6,9),0}
};
constexpr std::string_view label = "Resource Placement Score Adjust";
enum Kind { lux, strat, other };
// Standard XP2 ends at honey. Secret Societies appends one extra resource.
static_assert(std::size(rules) == World::ley_line + 1);
constexpr int rule_count(ResourceSet set) {
    return World::ley_line + int(set == ResourceSet::secret_societies);
}
Grid types(Kind kind, bool sea, ResourceSet set) {
    Grid result;
    for (int r = 0; r < rule_count(set); ++r) {
        Kind category = World::luxury(r) ? lux : World::strategic(r) ? strat : other;
        if (category == kind && (sea ? rules[r].sea : rules[r].land)) result.push_back(r);
    }
    return result;
}

// Invert the rule table once. Resource placement can only remove eligibility
// from a tile, while its adjacent resource count changes independently.
constexpr auto eligible = [] {
    struct Index { Mask terrain[64]{}, feature[64]{}; } index;
    for (int r=0;r<int(std::size(rules));++r) for (int k=0;k<64;++k) {
        if (rules[r].terrain & bits(k)) index.terrain[k]|=bits(r);
        if (rules[r].feature & bits(k)) index.feature[k]|=bits(r);
    }
    return index;
}();

struct Generator {
    World& w;
    int target;
    std::vector<Mask> allowed;
    Grid adjacent, offshore_tiles[2];
    int water=0;
    std::vector<Ranked> scores;
    double density() const { return target/100.0; }
    Generator(World& world, int amount)
        : w(world), target(amount), allowed(w.N), adjacent(w.N) {
        std::vector<unsigned char> blocked(w.N), cold(w.N);
        for (int i=0;i<w.N;++i) {
            if (w.feature[i]==15 || w.feature[i]==World::ice) {
                auto& mask=w.feature[i]==15 ? blocked : cold;
                for (int j:w.neighbors(i)) if (j>=0) mask[j]=1;
            }
            if (w.resource_count[i]) for (int j:w.neighbors(i))
                if (j>=0) adjacent[j]+=w.resource_count[i];
        }
        Mask luxuries=0;
        for (int r=0;r<rule_count(w.resource_set());++r) if (World::luxury(r)) luxuries|=bits(r);
        w.columns([&](int i) {
            if (w.terrain[i]==World::coast && !cold[i]) ++water;
            if (blocked[i] || w.resource[i]!=-1) return;
            int f=w.feature[i];
            auto mask=f<0 ? eligible.terrain[w.terrain[i]] : eligible.feature[f];
            if (cold[i]) mask&=~luxuries;
            if (w.lake(i)) mask&=~bits(32);
            if ((mask & bits(49)) && !w.any(i,[&](int j){return !w.water(j);})) mask&=~bits(49);
            allowed[i]=mask;
            if (!mask || !w.water(i) || cold[i]) return;
            double lat=std::abs(i/w.W-w.H/2)*200.0/w.H;
            if (lat>35.1 && lat<100) offshore_tiles[1].push_back(i);
            if (lat>0 && lat<35) offshore_tiles[0].push_back(i);
        });
    }
    void put(int i, int r) {
        w.set_resource(i,r);
        allowed[i]=0;
        for (int j:w.neighbors(i)) if (j>=0) ++adjacent[j];
    }
    void place(int r, int n, Kind kind, const Grid& plots) {
        scores.clear();
        const double strategic_factor = target > 30 ? 20.0 : target < 30 ? 10.0 : 15.0;
        double factor = kind == lux ? 3.75 : kind == strat ? strategic_factor : 1.1;
        for (int i : plots) {
            if (!(allowed[i]&bits(r))) continue;
            int near = adjacent[i];
            double score = 500/((near+1)*factor) + w.rng.map.get(100,label);
            if (kind == other || near <= 1) scores.push_back({i,score});
        }
        highest_first(scores,n);
        for (int k = 0; k < n && k < static_cast<int>(scores.size()); ++k)
            put(scores[k].index,r);
    }
    void offshore(Kind kind) {
        auto resources = types(kind,true,w.resource_set());
        w.shuffle(resources);
        constexpr int amounts[][6] = {{0,0,0,0,0,0},{1,1,1,2,2,2},{1,2,2,2,3,3},{2,2,3,3,4,4}};
        int water_type=script_info(w.options().script).sea_resources-1;
        const int amount = kind == lux ? amounts[water_type][int(w.options().size)] : int(water_type!=0);
        if (!amount) return;
        bool odd = amount%2;
        const int passes = (amount+1)/2;
        const double frequency = density() * water * (kind == lux ? 19.33 : 21.7) / 100 / passes / (kind == lux ? 2 : 12);
        const double factor = target > 30 ? 1.5 : target == 30 ? 3.0 : kind == lux ? 4.0 : 2.5;
        for (bool high : {true,false}) for (int k=0;k<passes;++k) {
            if (k >= int(resources.size())) return;
            const int r = resources[k];
            const int multiplier = kind == lux ? rules[r].sea : 1;
            int placed = 0;
            for (int i:offshore_tiles[high]) {
                if (placed > frequency*multiplier) break;
                if (!(allowed[i]&bits(r))) continue;
                double score = w.rng.map.get(int(15*frequency+300),label) / ((1+adjacent[i])*factor);
                if (score*multiplier >= 85+5*frequency) {
                    put(i,r);
                    ++placed;
                }
            }
            if (placed) {
                if (!odd) resources.erase(resources.begin());
                odd = false;
            }
        }
    }
    void bonuses(bool sea) {
        auto resources = types(other,sea,w.resource_set());
        w.shuffle(resources);
        int available = 0, total = 0;
        std::array<Grid,std::size(rules)> plots;
        Mask choices=0;
        for (int r:resources) choices|=bits(r);
        w.columns([&](int i) {
            Mask valid=allowed[i]&choices;
            available+=valid!=0;
            for (;valid;valid&=valid-1) plots[std::countr_zero(valid)].push_back(i);
        });
        auto freq = [sea](int r){return sea ? rules[r].sea : rules[r].land;};
        std::vector<Ranked> order;
        for (int r : resources) {
            total += freq(r);
            // Table keys use the 1-based loop counter here, not the shuffled resource id.
            order.push_back({r,double(plots[order.size()+1].size())});
        }
        table_sort(order,[](auto a, auto b){ return a.score < b.score; });
        double factor = density() * available * (100-21.7-19.33) / 100 / total * (sea && w.options().script!=Script::inlandsea && w.options().script!=Script::highlands ? 1.25 : 1);
        for (auto [r,score] : order) place(r,int(factor*freq(r)),other,plots[r]);
    }
};
} // namespace

bool World::can_resource(int i, int r) const {
    if (r < 0 || r >= rule_count(resource_set())) return false;
    if (i < 0 || resource[i] != -1 || (r == 32 && lake(i))) return false;
    int f = feature[i];
    if (f < 0 ? !(rules[r].terrain & bits(terrain[i])) : !(rules[r].feature & bits(f))) return false;
    if (r == 49 && !any(i,[&](int j){return !water(j);})) return false;
    return !any(i,[&](int j){return feature[j] == 15;});
}

void World::add_resources() {
    bool inland = options_.script==Script::inlandsea || options_.script==Script::highlands;
    if (options_.script==Script::highlands || options_.script==Script::wetlands) recalculate();
    rng.map.set_stage("resources");
    const int target = options_.resources == 4 ? 26+rng.map.get(9,"Random Resources - Lua")
                                               : 30+3*(options_.resources-2);
    Generator gen{*this,target};
    std::array<Grid,43> regions;
    for (int i = 0; i < N; ++i) if (continent[i] >= 0) regions[continent[i]].push_back(i);
    rng.map.set_stage("luxuries");
    Grid luxuries = types(lux,false,resource_set());
    shuffle(luxuries);
    for (const auto& plots : regions) if (!plots.empty()) {
        int n = std::max(1,int(gen.density() * plots.size() * 19.33 / 100 / (inland && options_.start!=3 ? 8 : 4)));
        int index=0;
        for (int k = 0; k < 4 && !luxuries.empty(); ++k) {
            int r = luxuries.at(index);
            luxuries.erase(luxuries.begin()+index);
            if (++index >= int(luxuries.size())) index = 0;
            gen.place(r,n,lux,plots);
        }
    }
    gen.offshore(lux);

    rng.map.set_stage("strategics");
    Grid strategic_types = types(strat,false,resource_set());
    const auto continents = std::count_if(regions.begin(),regions.end(),[](const Grid& g){ return !g.empty(); });
    Grid weights(options_.start == 1 ? continents : 7,1);
    shuffle(weights);
    int total = 0;
    for (int r : strategic_types) total += rules[r].land;
    for (const auto& plots : regions) if (!plots.empty()) {
        shuffle(strategic_types);
        auto order = strategic_types;
        // Slots 1..7 in the strategic candidate table are empty (IDs 40..46).
        table_sort(order,[](int,int){return false;});
        for (int r : order) {
            int n = int(plots.size()*gen.density()*(21.7/100)*(double(rules[r].land)/total));
            gen.place(r,std::max(1,n),strat,plots);
        }
    }
    gen.offshore(strat);
    rng.map.set_stage("bonuses");
    gen.bonuses(false);
    gen.bonuses(true);
    columns([&](int i){
        int r = resource[i];
        if (r >= 0 && !strategic(r) && !luxury(r) &&
            count(i,[&](int j){return resource[j] == r;}) >= 2) set_resource(i,-1);
    });
}
} // namespace civseed
