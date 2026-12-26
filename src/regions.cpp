#include "regions.hpp"
#include "components.hpp"

namespace civseed {
namespace {
// XP2 yields compressed to food, production and the fertility-weighted sum
// (gold has weight one, every other yield has weight two).
constexpr Yield terrain_y[] = {
    {2,0,4},{2,1,6},{},{1,1,4},{1,2,6},{},{},{0,1,2},{},{1,0,2},{1,1,4},{},
    {},{0,1,2},{},{1,0,3},{1,0,2}
};
constexpr Yield resource_y[] = {
    {1,0,2},{1,0,2},{0,0,2},{0,0,2},{0,1,2},{1,0,2},{1,0,2},{1,0,2},{0,1,2},{1,0,2},
    {2,0,4},{0,0,3},{0,0,2},{0,0,3},{0,0,3},{0,0,2},{1,0,3},{0,1,3},{0,0,2},{0,1,3},
    {0,0,2},{0,0,2},{0,0,2},{0,0,2},{1,0,3},{0,0,2},{0,0,3},{2,0,4},{2,0,4},{0,0,2},
    {0,0,2},{0,0,3},{0,1,3},{1,0,3},{},{},{},{},{},{},
    {0,0,2},{0,2,4},{1,1,4},{0,0,2},{1,1,4},{0,3,6},{0,2,4},{},{},{0,0,2},
    {0,1,3},{0,0,2},{0,0,2},{2,0,4},{}
};
constexpr Yield feature_y[50] = {
    {2,0,4},{},{1,0,2},{0,1,2},{3,0,7},{1,0,2},{3,0,10},{2,0,13},{0,0,12},{0,0,8},
    {},{},{},{2,0,8},{},{},{},{},{3,1,10},{},
    {},{},{},{},{0,2,6},{0,1,8},{},{},{1,1,8},{},
    {1,1,4},{},{},{0,0,2},{},{},{1,2,8},{},{0,1,8},{},
    {},{},{0,0,8},{},{0,0,16}
};
constexpr Yield adjacent_y[50] = {
    {},{},{},{},{},{},{},{},{},{},
    {0,0,2},{0,0,4},{2,0,4},{},{0,0,3},{},{0,0,4},{1,0,5},{},{1,0,4},
    {0,1,2},{0,0,2},{0,0,8},{0,0,5},{},{},{0,0,2},{0,0,4},{},{},
    {},{},{},{},{},{},{},{0,1,4},{},{},
    {},{0,1,2},{},{0,0,10},{},{0,0,7}
};
} // namespace

Yield yields(const World& w, int i) {
    if (w.impassable(i)) return {};
    int f = w.feature[i], r = w.resource[i];
    Yield value;
    if (!w.wonder(f)) {
        value = terrain_y[w.terrain[i]];
        if (w.any(i,[&](int j){return w.feature[j] == 15;})) value += terrain_y[w.terrain[i]];
    }
    if (f >= 0) value += feature_y[f];
    if (r >= 0) value += resource_y[r];
    for (int j : w.neighbors(i)) if (j >= 0 && w.feature[j] >= 0) value += adjacent_y[w.feature[j]];
    return value;
}

bool World::fresh(int i) const {
    if (water(i) || impassable(i)) return false;
    auto source = [&](int p) {
        int f = feature[p];
        return lake(p) || f == oasis || f == 8 || f == 39 || f == 40 || f == 44;
    };
    return on_river(i) || source(i) || any(i,source);
}

int Regions::fertility(int i, const Region* r, int penalty) const {
    if (r) {
        int x = i%w.W, y = i/w.W;
        // All four cut checks in the reference compare the Y coordinate.
        if ((r->cut_n && y+4 > r->north) || (r->cut_s && y-4 < r->south) ||
            (r->cut_e && y+4 > r->east) || (r->cut_w && y-4 < r->west)) return 0;
        int mx = (r->west+r->east)/2, my = (r->north+r->south)/2;
        if (mx == r->east || my == r->north) return 0;
        penalty = std::abs((x-mx)*10/(r->east-mx)) + std::abs((y-my)*10/(r->north-my));
    }
    int base=initial_resource[i]==w.resource[i] ? initial_fertility[i] : w.plot_fertility(i);
    return (100-penalty)*base/100;
}

int World::plot_fertility(int i) const {
    int t = terrain[i], res = resource[i];
    if ((t >= snow && t < coast) || is_mountain(i)) return 0;
    int value = (luxury(res) || res == 42 || res == 43) ? 5 : 0;
    if (t/3 == 3) value -= 5;
    if (fresh(i)) value += 2;
    bool near_wonder = false;
    for (int j : neighbors(i)) if (j >= 0) {
        if (feature[j] == ice) return 0;
        if (wonder(feature[j])) near_wonder = true;
        if (is_mountain(j)) ++value;
    }
    value += near_wonder + on_river(i) + yields(*this,i).weighted;
    return std::max(0,value);
}

Regions::Regions(const World& world, unsigned major_count) : w(world) {
    initial_resource=w.resource;
    initial_fertility=w.grid(0);
    mass=w.grid();
    // Landmasses are cached before the wonders change any terrain.
    detail::Components bodies;
    std::vector<unsigned char> water(w.N);
    for (int i=0;i<w.N;++i) water[i]=w.water_size[i]!=0;
    bodies.build(w,water);
    bodies.visit([&](int i,int end,int first,int) {
        std::fill(mass.data()+i,mass.data()+end,first);
    });
    std::vector<Region> groups;
    for (int i = 0; i < w.N; ++i) {
        if (w.continent[i] < 0) continue;
        int x = i%w.W, y = i/w.W;
        auto it = std::find_if(groups.begin(),groups.end(),[&](const Region& g){return contains(g,i);});
        if (it == groups.end()) {
            groups.push_back({w.continent[i],mass[i],x,x,y,y});
            it = groups.end()-1;
        }
        initial_fertility[i]=w.plot_fertility(i);
        it->fertility+=initial_fertility[i];
        if (x < it->west) it->west = x;
        else if (x > it->east) it->east = x;
        else if (y < it->south) it->south = y;
        else if (y > it->north) it->north = y;
    }
    native_sort(groups,[](const auto& a,const auto& b){return a.fertility>b.fertility;});
    const auto script = w.options().script;
    const auto& settings = script_info(script);
    Grid area_sizes(w.N);
    for (int i=0;i<w.N;++i) if (!w.water_size[i]) ++area_sizes[mass[i]];
    int largest = int(std::max_element(area_sizes.begin(),area_sizes.end())-area_sizes.begin());
    for (auto r : groups) {
        if (r.fertility >= settings.major_fertility && (script!=Script::terra || r.mass==largest)) majors.push_back(r);
        else if (r.fertility >= settings.minor_fertility) minors.push_back(r);
    }
    divide(majors,major_count);
}

Region Regions::chop(Region& r, bool tall, unsigned percent) const {
    Region other{r.continent,r.mass,r.west,r.east,r.south,r.north};
    unsigned sum = 0, target = r.fertility*percent/100;
    int line = tall ? r.south : r.west;
    for (; line < (tall ? r.north : r.east) && sum < target; ++line) {
        for (int k = tall ? r.west : r.south; k <= (tall ? r.east : r.north); ++k) {
            int i = tall ? line*w.W+k : k*w.W+line;
            if (contains(r,i)) sum += fertility(i);
        }
    }
    if (tall) {
        r.north = line-1;
        other.south = line;
        r.cut_n = other.cut_s = true;
    } else {
        r.east = line-1;
        other.west = line;
        r.cut_e = other.cut_w = true;
    }
    other.fertility = r.fertility-sum;
    r.fertility = sum;
    return other;
}

void Regions::split(Region r, std::vector<Region>& out) const {
    if (r.divisions < 2) { out.push_back(r); return; }
    bool tall = r.east-r.west <= r.north-r.south;
    // Each entry is (branching factor, subdivisions of each child).
    constexpr unsigned plan[][2] = {
        {},{}, {2,1},{3,1},{2,2},{3,2},{3,2},{2,4},{2,4},{3,3},
        {3,4},{3,4},{3,4},{2,8},{2,8},{2,8},{2,8},{3,6},{3,6},{2,10},
        {2,10},{3,8},{3,8},{3,8},{3,8}
    };
    if (r.divisions >= std::size(plan)) return;
    bool thirds = plan[r.divisions][0] == 3;
    unsigned sub = plan[r.divisions][1];
    auto next = chop(r,tall,thirds ? 33 : 50);
    r.divisions = next.divisions = sub;
    split(r,out);
    if (thirds) {
        auto last = chop(next,tall,50);
        last.divisions = sub;
        split(next,out);
        split(last,out);
    } else split(next,out);
}

void Regions::divide(std::vector<Region>& parts, unsigned n) const {
    if (parts.empty()) return;
    for (unsigned i = 0; i < n; ++i) {
        native_sort(parts,[](const auto& a,const auto& b){
            return a.fertility/(a.divisions+1) > b.fertility/(b.divisions+1);
        });
        ++parts.front().divisions;
    }
    std::vector<Region> out;
    for (const auto& r : parts) split(r,out);
    native_sort(out,[](const auto& a,const auto& b){return a.fertility>b.fertility;});
    parts.swap(out);
}

void Regions::plan_minors() {
    Grid sorted = w.starts;
    std::sort(sorted.begin(),sorted.end());
    // Only a small disk around each assigned major changes the totals.
    // The sorted order determines the radius. Later cuts use unpenalized values.
    Grid penalty(w.N);
    int radius=6;
    for (int p:sorted) if (p>=0) {
        radius/=2;
        int d=radius+2;
        for (int q=-d;q<=d;++q) for (int r=-d;r<=d;++r) {
            int distance=w.norm(q,r);
            if (distance>d) continue;
            int i=w.offset(p,q,r);
            if (i>=0) penalty[i]=std::max(penalty[i],25*std::min(d+1-distance,4));
        }
    }
    minors.insert(minors.end(),majors.begin(),majors.end());
    for (Region& r : minors) {
        r.divisions = r.fertility = 0;
        for (int y = r.south; y <= r.north; ++y) for (int x = r.west; x <= r.east; ++x) {
            int i = y*w.W+x;
            if (contains(r,i)) r.fertility += fertility(i,nullptr,penalty[i]);
        }
    }
    divide(minors,static_cast<unsigned>(w.players.minors.size()));
}

std::vector<Ranked> Regions::candidates(bool major, int k) const {
    const auto& parts = major ? majors : minors;
    std::vector<Ranked> out;
    if (k >= static_cast<int>(parts.size())) return out;
    const auto& r = parts[k];
    for (int y = r.south; y <= r.north; ++y) for (int x = r.west; x <= r.east; ++x) {
        int i = y*w.W+x;
        if (contains(r,i)) out.push_back({i,double(fertility(i,major ? &r : nullptr))});
    }
    highest_first(out);
    return out;
}
} // namespace civseed
