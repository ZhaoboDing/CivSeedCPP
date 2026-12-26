#include "civseed/world.hpp"
#include <stdexcept>

namespace civseed {

bool World::on_river(int i) const {
    return river_crossings(i) > 0;
}

int World::river_crossings(int i) const {
    int n = 0;
    for (int d = 0; d < 6; ++d) {
        int j = adj(i,d);
        if (j >= 0 && (water(i) || water(j))) continue;
        int owner = d >= 1 && d <= 3 ? i : j;
        if (owner >= 0 && river[(d+2)%3][owner]) ++n;
    }
    return n;
}

namespace {
class Rivers {
    World& w;
    Grid used = World::grid();
    using D = World::Dir;
    int id = 0;
    int elevation(int i) const {
        return w.water(i) ? 1 : w.is_mountain(i) ? 4 : w.is_hill(i) ? 3 : 2;
    }
    int cost(int i) {
        int score = 20 * elevation(i);
        for (int j : w.neighbors(i))
            score += j < 0 ? 40 : elevation(j) + 4 * (w.terrain[j] == World::desert);
        return score + w.rng.map.get(10,"River Rand");
    }
    int inland_corner(int i) {
        int choices[] = {i,w.adj(i,D::NE),w.adj(i,D::NW),w.adj(i,D::West)};
        for (int k = 0; k < 4; ++k)
            std::swap(choices[k],choices[k+w.rng.map.get(4-k,"")]);
        for (int j : choices) {
            if (j < 0 || w.water(j) || w.water(w.adj(j,D::E))) continue;
            int se = w.adj(j,D::SE);
            if (se < 0 || !w.water(se)) return j;
        }
        return -1;
    }
    bool blocked(int i, int pass) const {
        const int fresh = pass < 2 ? 4 : 2, sea = pass < 2 ? 3 : 1;
        for (int q = -fresh; q <= fresh; ++q) for (int r = -fresh; r <= fresh; ++r) {
            int d = World::norm(q,r);
            if (d > fresh) continue;
            int j = w.offset(i,q,r);
            if (j < 0) continue;
            if (w.water(j)) {
                if (d <= sea) return true;
            } else if (!w.impassable(j) && (w.on_river(j) || w.any(j,[&](int p){return w.lake(p);}))) {
                return true;
            }
        }
        return false;
    }
    void mark(int i, int dir) {
        const int edge = dir%3;
        if (!w.river[edge][i]) ++w.region(i).rivers;
        w.river[edge][i] = 1;
        w.flow[edge][i] = dir;
        if (static_cast<int>(w.channels.size()) <= id) w.channels.resize(id+1);
        w.channels[id].emplace_back(i,w.adj(i,edge+1));
    }
    // The cursor is a SE corner. Each flow direction has a different owner
    // for the stored edge and a different pair of possible confluences.
    bool step(int& i, int dir) {
        if (dir == 2) i = w.adj(i,D::E);
        if (dir == 3) i = w.adj(i,D::SW);
        if (i < 0) return false;
        used[i] = id;
        mark(i,dir);
        const auto& [west,nw,ne] = w.river;
        int e = w.adj(i,D::E), se = w.adj(i,D::SE), sw = w.adj(i,D::SW);
        switch (dir) {
        case 0:
            i = w.adj(i,D::NE);
            return i >= 0 && !ne[i] && !nw[i];
        case 1: return !w.water(e) && !west[i] && !ne[e];
        case 2: return se >= 0 && !w.water(se) && !nw[i] && sw >= 0 && !west[sw];
        case 3: return se >= 0 && !w.water(se) && !nw[i] && !ne[e];
        case 4: return sw >= 0 && !w.water(sw) && !west[sw] && !ne[i];
        default:
            i = w.adj(i,D::West);
            return !nw[i] && !west[i];
        }
    }
    void trace(int i) {
        if (used[i] >= 0) return;
        constexpr int direction[] = {D::NW,D::NE,D::E,D::SW,D::West,D::NW};
        int original = -1, dir = -1;
        for (int n = 0; n <= World::N*6; ++n) {
            if (dir >= 0 && !step(i,dir)) return;
            if (w.water(i)) return;
            int best = -1, minimum = 100000;
            for (int next = 0; next < 6; ++next) {
                if ((next+3)%6 == original) continue;
                if (dir >= 0 && next != (dir+1)%6 && next != (dir+5)%6) continue;
                int j = w.adj(i,direction[next]);
                if (j < 0) continue;
                int score = cost(j) * (next == original ? 11 : 12);
                if (score < minimum) { minimum = score; best = next; }
            }
            if (best < 0) {
                if (original == 1) { mark(i,1); mark(i,0); }
                return;
            }
            if (original < 0) original = best;
            dir = best;
        }
        throw std::runtime_error("river failed to terminate");
    }
public:
    explicit Rivers(World& world) : w(world) {}
    void run() {
        for (int pass = 0; pass < 4; ++pass) {
            for (int i = 0; i < World::N; ++i) {
                if (w.water(i)) continue;
                if (pass%2 == 0 && !w.is_hill(i) && !w.is_mountain(i)) continue;
                if (pass == 1 && (w.coastal(i) || w.rng.map.get(8,"MapGenerator AddRivers") != 0)) continue;
                const auto& area = w.region(i);
                if (pass >= 2 && area.rivers*12 >= area.size+12) continue;
                if (blocked(i,pass)) continue;
                int corner = inland_corner(i);
                if (corner >= 0) { trace(corner); ++id; }
            }
        }
    }
};
} // namespace

void World::add_rivers() {
    rng.map.set_stage("rivers");
    recalculate();
    Rivers(*this).run();
}

void World::add_lakes() {
    rng.map.set_stage("lakes");
    int large = 0, added = 0;
    auto candidate = [&](int i) {
        return !water(i) && !coastal(i) && !on_river(i) && feature[i] != volcano &&
               !any(i,[&](int j){ return on_river(j); });
    };
    for (int i = 0; i < N; ++i) {
        // Lakes.lua replaces the generic AddLakes but keeps the generic AddMoreLake.
        if (water(i) || coastal(i) || on_river(i) || rng.map.get(40,"MapGenerator AddLakes")) continue;
        if (large < 8) {
            Grid extra;
            for (int j : neighbors(i))
                if (j >= 0 && candidate(j) &&
                    rng.map.get(4+static_cast<int>(extra.size()),"MapGenerator AddLakes") < 3)
                    extra.push_back(j);
            for (int j : extra) terrain[j] = coast;
            if (extra.size() > 2) ++large;
        }
        terrain[i] = coast;
        ++added;
    }
    if (added) recalculate();
}
} // namespace civseed
