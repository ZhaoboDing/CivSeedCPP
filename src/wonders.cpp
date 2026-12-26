#include "civseed/world.hpp"
#include "civseed/order.hpp"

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

struct Wonders {
    World& w;
    Grid existing, frozen;
    bool valid(int i, const Rule& r, bool ignore) const {
        if (i < 0 || (!ignore && w.feature[i] >= 0)) return false;
        const int f = r.id;
        bool special = w.wonder_lake(f);
        if (w.lake(i) ? !special : !(bit(w.terrain[i]) & r.valid)) return false;
        if (f != 18 && w.near_river(i)) return false;
        if (w.coastal(i,10)) {
            if (f != 7 && f != 14 && f != 20 && f != 21 && f != 41) return false;
        } else if (f == 7) return false;
        if (special && w.any(i,[&](int j){return w.lake(j);})) return false;
        if ((f == 9 || f == 20) && w.any(i,[&](int j){return w.feature[j] >= 0;})) return false;
        if (r.avoid && w.any(i,[&](int j){return r.avoid & bit(w.terrain[j]);})) return false;
        if (r.require && !w.any(i,[&](int j){return r.require & bit(w.terrain[j]);})) return false;
        if (r.adjacent_feature >= 0 && !w.any(i,[&](int j){return w.feature[j] == r.adjacent_feature;}))
            return false;
        if (f == 6 || f == 18 || f == 11 || f == 43) {
            for (int p : frozen) if (w.distance(i,p) <= std::min(w.N/256,24)) return false;
            if (f != 43) {
                bool touches = w.any(i,[&](int j){return !w.water(j);});
                if (f != 11) return touches && far_enough(i);
                if (touches) return false;
                bool found = false;
                for (int x = -3; x <= 3; ++x) for (int y = -3; y <= 3; ++y) {
                    int j = w.offset(i,x,y);
                    if (j >= 0 && w.norm(x,y) <= 3 && !w.water(j)) found = true;
                }
                if (!found) return false;
            }
        }
        return far_enough(i);
    }
    bool far_enough(int i) const {
        for (int p : existing) if (w.distance(i,p) <= 8) return false;
        return true;
    }
    Grid layout(int i, const Rule& r, bool ignore = false) const {
        if (!valid(i,r,ignore)) return {};
        if (r.size == 1) return {i};
        const auto& a = w.neighbors(i);
        auto ok = [&](int j){ return valid(j,r,ignore); };
        auto wet = [&](int j){ return j >= 0 && w.water(j); };
        auto salt = [&](int j){ return wet(j) && !w.lake(j); };
        if (r.shape == east) return ok(a[1]) ? Grid{i,a[1]} : Grid{};
        if (r.shape == south) return ok(a[2]) && ok(a[3]) ? Grid{i,a[2],a[3]} : Grid{};
        if (r.shape == dover) {
            int j = -1;
            if (salt(a[4]) && wet(a[3])) j = a[2];
            else if (salt(a[3]) && salt(a[2])) j = a[1];
            else if (salt(a[2]) && salt(a[1])) j = a[0];
            return ok(j) ? Grid{i,j} : Grid{};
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
        // The engine searches again with IgnoreExisting for standard multi-tile wonders.
        Grid tiles = layout(i,r,r.shape == normal && r.size > 1);
        for (int p : tiles) {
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

bool World::impassable(int i) const {
    int f = feature[i];
    if (wonder(f)) return rules[f < 30 ? f-6 : f-12].blocks;
    return is_mountain(i) || f == ice;
}

void World::add_wonders() {
    rng.map.set_stage("wonders");
    Wonders placement{*this,{},{}};
    for (int i = 0; i < N; ++i) if (feature[i] == ice) placement.frozen.push_back(i);
    if (options_.script==Script::mirror) {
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
    std::array<Grid,std::size(rules)> candidates;
    std::vector<Ranked> choices;
    for (int k = 0; k < static_cast<int>(std::size(rules)); ++k) {
        for (int i = 0; i < N; ++i)
            if (!placement.layout(i,rules[k]).empty()) candidates[k].push_back(i);
        if (!candidates[k].empty())
            choices.push_back({k,double(rng.map.get(100,"Natural Wonder Selection Roll"))});
    }
    highest_first(choices);
    Grid centers;
    for (const auto& choice : choices) {
        const Rule& rule = rules[choice.index];
        std::vector<Ranked> scores;
        for (int i : candidates[choice.index]) {
            int closest = 1000000;
            for (int j : centers) closest = std::min(closest,distance(i,j));
            int score = closest <= 10 ? 100*closest : 990+closest;
            scores.push_back({i,double(score+rng.map.get(100,"Natural Wonder Placement Score Adjust"))});
        }
        highest_first(scores);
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
            if (feature[i] < 0 && (boundary_distance(i) <= 3) == boundary) candidates.push_back(i);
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
    std::vector<Ranked> scores;
    bool primal = options_.script==Script::primordial;
    for (int i = 0; i < N; ++i) {
        bool nearby_lake = any(i,[&](int j){return lake(j) || wonder_lake(feature[j]);});
        if (terrain[i]%3 || wonder(feature[i]) || !(primal && nearby_lake ? !lake(i) : coastal(i))) continue;
        if ((!primal && nearby_lake) || any(i,[&](int j){return feature[j]==volcano;})) continue;
        if (floodplain(feature[i])) continue;
        int score = 1000;
        if (primal || feature[i] != marsh) {
            score = on_river(i) ? 700 : 500;
            if (primal && nearby_lake && feature[i]!=marsh) score+=250;
            for (int j : neighbors(i)) {
                if (j < 0) continue;
                if ((primal || water(j)) && wonder(feature[j])) { score = 0; break; }
                if (feature[j] == marsh || floodplain(feature[j])) score += 50;
                if (is_hill(j)) score -= primal ? 25 : 50;
                if (is_mountain(j)) score -= 50;
                if (water(j)) score += 50;
            }
        }
        if (score > 0) scores.push_back({i,double(score)});
    }
    highest_first(scores);
    int n = static_cast<int>(scores.size())*(options_.script==Script::primordial ? 68 : 45)/100;
    for (int i = 1; i <= n; ++i) lowland[scores[i-1].index] = (3*i-1)/n;
}
} // namespace civseed
