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
    Grid used = w.grid();
    using D = World::Dir;
    int id = 0, quadrant = -1;
    struct Stroke {int i, direction, channel;};
    std::vector<Stroke> strokes;
    int elevation(int i) const {
        return w.water(i) ? 1 : w.is_mountain(i) ? 4 : w.is_hill(i) ? 3 : 2;
    }
    int cost(int i) {
        int score = 20 * elevation(i);
        for (int j : w.neighbors(i))
            score += j < 0 ? 40 : elevation(j) + 4 * (w.terrain[j] == World::desert);
        if (quadrant>=0) {
            int x=i%w.W, y=i/w.W;
            if (quadrant==0 && x>w.W/2-4) score+=100+x;
            if (quadrant==1 && x<w.W/2+4) score+=100+w.W-x;
            if (y>w.H/2-4) score+=100+y;
        }
        return score + w.rng.map.get(10,"River Rand");
    }
    int inland_corner(int i) {
        int choices[] = {i,w.adj(i,D::NE),w.adj(i,D::NW),w.adj(i,D::West)};
        for (int k = 0; k < 4; ++k)
            std::swap(choices[k],choices[k+w.rng.map.get(4-k,"")]);
        for (int j : choices) {
            if (j < 0 || w.water(j)) continue;
            int east=w.adj(j,D::E);
            if (east>=0 && w.water(east)) continue;
            int se = w.adj(j,D::SE);
            if (se < 0 || !w.water(se)) return j;
        }
        return -1;
    }
    bool blocked(int i, int pass) const {
        int fresh = pass < 2 ? 4 : 2, sea = pass < 2 ? 3 : 1;
        if (quadrant>=0) fresh/=2;
        if (w.options().script==Script::wetlands) { fresh /= 2; sea /= 2; }
        int radius=std::max(fresh,sea);
        for (int q = -radius; q <= radius; ++q) for (int r = -radius; r <= radius; ++r) {
            int d = World::norm(q,r);
            if (d > radius) continue;
            int j = w.offset(i,q,r);
            if (j < 0) continue;
            if (w.water(j)) {
                if (d <= sea) return true;
            } else if (d<=fresh && !w.impassable(j) && (w.on_river(j) || w.any(j,[&](int p){return w.lake(p);}))) {
                return true;
            }
        }
        return false;
    }
    void mark(int i, int dir) {
        if (quadrant>=0) strokes.push_back({i,dir,id});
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
        case 1: return e>=0 && !w.water(e) && !west[i] && !ne[e];
        case 2: return se >= 0 && !w.water(se) && !nw[i] && sw >= 0 && !west[sw];
        case 3: return se >= 0 && !w.water(se) && !nw[i] && e>=0 && !ne[e];
        case 4: return sw >= 0 && !w.water(sw) && !west[sw] && !ne[i];
        default:
            i = w.adj(i,D::West);
            return i>=0 && !nw[i] && !west[i];
        }
    }
    void trace(int i, int original=-1) {
        if (original<0 && used[i]>=0) return;
        constexpr int direction[] = {D::NW,D::NE,D::E,D::SW,D::West,D::NW};
        int dir=original;
        for (int n = 0; n <= w.N*6; ++n) {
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
    // Inland Sea and Highlands start at a mouth and walk upstream.
    int upstream_cost(int i) {
        if (w.coastal(i)) return 1000;
        int score = 20*elevation(i);
        for (int j : w.neighbors(i)) score = j<0 ? 1000 : score+elevation(j);
        return score+w.rng.map.get(10,"River Rand");
    }
    bool touches_river(int i, int except) const {
        return w.any(i,[&](int j){ return used[j]>0 && used[j]!=except; });
    }
    bool touches_peak(int i) const {
        return w.any(i,[&](int j){ return w.plots[j]==World::mountain; });
    }
    void upstream(int i,int dir,int original) {
        constexpr int check[] = {D::NW,D::NE,D::E,D::SW,D::West,D::NW};
        const int length = 8+3*int(w.options().size);
        for (int n=1;;++n) {
            if (dir==0) i=w.adj(i,D::SW);
            if (dir==5) i=w.adj(i,D::E);
            if (i<0) return;
            int j=w.adj(i,dir%3+1);
            if (j<0 || w.river[dir%3][i] || w.water(i) || w.water(j)) {
                if (w.water(i)) mark(i,dir);
                return;
            }
            mark(i,dir);
            if (dir==2) i=w.adj(i,D::West);
            if (dir==3) i=w.adj(i,D::NE);
            if (i<0 || touches_river(i,id) || (n>length && touches_peak(i)) || n*2>length*3) return;
            used[i]=id;
            int best=-1, minimum=100000;
            for (int next=0;next<6;++next) {
                if ((next+3)%6==original || (next!=(dir+1)%6 && next!=(dir+5)%6)) continue;
                int p=w.adj(i,check[next]);
                if (p<0) continue;
                int score=upstream_cost(p)*(next==original ? 1 : 4);
                if (score<minimum) { minimum=score; best=next; }
            }
            if (best<0) {
                if (original==1) { mark(i,1); mark(i,0); }
                return;
            }
            dir=best;
        }
    }
    void mouths() {
        Grid sources;
        for (int i=w.W;i<w.N-w.W;++i) {
            if (std::find(w.neighbors(i).begin(),w.neighbors(i).end(),-1)!=w.neighbors(i).end()) continue;
            if (!w.coastal(i) || w.any(i,[&](int j){return w.on_river(j);})) continue;
            auto wet=[&](int d){return w.water(w.adj(i,d%6));};
            for (int d : {1,2,3,4,5,0}) {
                if (!wet(d) || wet(d+1) || wet(d+2) || wet(d+3)) continue;
                if ((i%w.W<w.W/2) != (d>=2 && d<=4)) break;
                if (i/w.W<w.H/2 ? d==1 || d==2 : d==4 || d==5) break;
                if (touches_peak(i) || touches_river(i,-1) ||
                    std::any_of(sources.begin(),sources.end(),[&](int j){return w.distance(i,j)<=4;})) break;
                sources.push_back(i);
                int turn=w.rng.map.get(2,"River First Turn Rand");
                constexpr int first[][2] = {{5,1},{0,2},{3,1},{4,2},{3,5},{4,0}};
                constexpr int owner[] = {-1,-1,-1,D::West,D::NW,D::NE};
                constexpr int cursor[] = {-1,-1,D::West,D::NW,D::NW,D::NE};
                mark(owner[d]<0 ? i : w.adj(i,owner[d]),d);
                upstream(cursor[d]<0 ? i : w.adj(i,cursor[d]),first[d][turn],d);
                ++id;
                break;
            }
        }
    }
    void mirrored() {
        for (quadrant=0; quadrant<2; ++quadrant) for (int pass=0;pass<3;++pass) {
            for (int y=2;y<w.H/2-2;++y) for (int x=2;x<w.W/2-2;++x) {
                int i=w.cell(x+quadrant*w.W/2,y);
                if (w.water(i)) continue;
                if (pass==1 ? w.coastal(i) : !w.is_hill(i) && !w.is_mountain(i)) continue;
                if (pass==2 && int(strokes.size())*12>=(w.region(i).size+3)*(quadrant+1)) continue;
                if (blocked(i,pass)) continue;
                int corner=inland_corner(i);
                if (corner>=0) { trace(corner,quadrant ? 2 : 4); ++id; }
            }
        }
        quadrant=-1;
        int offset=id;
        constexpr int owners[] = {D::West,D::NW,D::NE};
        for (auto [i,d,c] : strokes) {
            int dest=w.adj(w.N-1-i,owners[d%3]);
            id=c+offset;
            if (dest>=0) mark(dest,(d+3)%6);
        }
    }
public:
    explicit Rivers(World& world) : w(world) {}
    void run() {
        if (w.options().script==Script::mirror) return mirrored();
        if (w.options().script==Script::inlandsea || w.options().script==Script::highlands) return mouths();
        for (int pass = 0; pass < 4; ++pass) {
            for (int i = 0; i < w.N; ++i) {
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
    int limit = size_info().continents;
    switch (options_.script) {
    case Script::lakes: limit*=4; break;
    case Script::pangaea: limit=(3*limit+1)/2; break;
    case Script::highlands: case Script::archipelago: case Script::island_plates:
    case Script::inlandsea: limit=(limit+1)/2; break;
    default: break;
    }
    auto candidate = [&](int i) {
        return !water(i) && !coastal(i) && !on_river(i) && feature[i] != volcano &&
               !any(i,[&](int j){ return on_river(j); });
    };
    if (options_.script==Script::mirror) {
        auto reflect = [&](int i) {
            for (int row : {i/W,H-1-i/W}) for (int col : {i%W,W-1-i%W}) {
                int p=cell(col,row);
                if (on_river(p)) for (int d=0;d<6;++d) {
                    int j=adj(p,d);
                    if (j>=0) river[(d+2)%3][d>=1 && d<=3 ? p : j]=0;
                }
                terrain[p]=coast;
            }
        };
        for (int x=0;x<W/2;++x) for (int y=0;y<H/2;++y) {
            if (!candidate(cell(x,y)) || rng.map.get(40,"MapGenerator AddLakes")) continue;
            if (!large) {
                // AddMoreMirroredLake reads the last plot from the river pass.
                Grid extra;
                for (int j : neighbors(cell(W-3,H/2-3))) if (candidate(j) &&
                    rng.map.get(4+int(extra.size()),"MapGenerator AddLakes")<3) extra.push_back(j);
                for (int j : extra) reflect(j);
                if (extra.size()>2) large=4;
            }
            reflect(cell(x,y));
            ++added;
        }
        if (added) recalculate();
        return;
    }
    for (int i = 0; i < N; ++i) {
        // Lakes.lua replaces the generic AddLakes but keeps the generic AddMoreLake.
        if (options_.script!=Script::lakes && !candidate(i)) continue;
        if (water(i) || coastal(i) || on_river(i) || rng.map.get(40,"MapGenerator AddLakes")) continue;
        if (large < limit) {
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
