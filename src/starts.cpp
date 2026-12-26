#include "regions.hpp"

namespace civseed {
namespace {
// Map.GetPlotXY ignores the optional range argument. The loops are axial
// rectangles, with the q offset as the outer index.
Grid square(const World& w,int i, int radius, int trim = 0) {
    Grid out;
    int side=2*radius+1-trim;
    out.reserve(side*side);
    for (int x = -radius; x <= radius-trim; ++x)
        for (int y = -radius; y <= radius-trim; ++y) {
            int j = w.offset(i,x,y);
            if (j >= 0) out.push_back(j);
        }
    return out;
}

bool water_map(const World& w) {
    return script_info(w.options().script).water_map;
}

struct Selection {
    World& w;
    Grid majors, minors;
    bool adjacent(int i, bool major) const {
        int y = i/w.W;
        int pct = script_info(w.options().script).border_percent;
        int border = (w.H*pct+99)/100;
        if (major ? (border==0 || y <= border || y > w.H-border) : y == 0) return false;
        int block = 0, wet = 0;
        auto snowy = [&](int j){ return w.terrain[j] == 12 || w.terrain[j] == 13; };
        auto dry = [&](int j){ return w.terrain[j] == 6 || w.terrain[j] == 7; };
        int snow = snowy(i), sand = dry(i);
        for (int j : w.neighbors(i)) if (j >= 0) {
            block += w.impassable(j);
            wet += w.water(j);
            snow += snowy(j);
            sand += dry(j);
        }
        int mod = major ? -(w.options().start == 1) : 2;
        return block < 2+mod+(!major && water_map(w) ? 2 : 0) && (water_map(w) || wet+block < 4+mod) && wet < 3+mod &&
               (major ? snow <= 1+mod && sand <= 2+mod : snow <= 2);
    }

    void improve(int i) {
        Yield total;
        int best_food = 0, best_prod = 0;
        for (int j : w.neighbors(i)) if (j >= 0) {
            Yield y = yields(w,j);
            total += y;
            best_food = std::max(best_food,y.food);
            best_prod = std::max(best_prod,y.production);
        }
        // AddFood compares an index against a hash, so the candidate list is empty.
        if (total.food < 7 || best_food < 3) w.rng.map.get(6,"Random Direction");
        if (total.production >= 5 && best_prod >= 2) return;
        int dir = w.rng.map.get(6,"Random Direction");
        for (int d = 0; d < 6; ++d) {
            int j = w.adj(i,(dir+d)%6);
            if (j < 0) continue;
            Grid options{2,4,8};
            w.shuffle(options);
            for (int r : options) if (w.can_resource(j,r)) {
                w.set_resource(j,r);
                return;
            }
        }
    }

    int select(const std::vector<Ranked>& plots, bool major) {
        if (plots.empty()) return -1;
        int best = plots.front().index, level = -1;
        for (const auto& p : plots) {
            int i = p.index;
            auto accept = [&](int score){ if (score > level) { best = i; level = score; } };
            if (w.impassable(i)) continue;
            accept(0);
            if (w.water(i)) continue;
            accept(1);
            auto close = [&](const Grid& candidates,int radius){
                return std::any_of(candidates.begin(),candidates.end(),[&](int j){
                    return w.distance(i,j) <= radius;
                });
            };
            if (close(majors,major ? 10 : water_map(w) ? 5 : 6)) continue;
            accept(2);
            if (major) {
                auto nearby = square(w,i,2);
                if (std::none_of(nearby.begin(),nearby.end(),[&](int j){return w.luxury(w.resource[j]);}))
                    continue;
                accept(3);
                if (!w.fresh(i) && !w.coastal(i)) continue;
                accept(4);
            } else {
                if (close(minors,5)) continue;
                accept(3);
            }
            if (!adjacent(i,major)) continue;
            accept(major ? 5 : 4);
            if (w.options().start != 3) {
                auto nearby = square(w,i,major ? 2 : 3);
                if (std::any_of(nearby.begin(),nearby.end(),[&](int j){return w.wonder(w.feature[j]);}))
                    continue;
            }
            accept(major ? 6 : 5);
            if (w.resource[i] >= 0 && !w.bonus(w.resource[i])) continue;
            accept(major ? 7 : 6);
            if (w.feature[i] == w.oasis) continue;
            if (w.bonus(w.resource[i])) w.set_resource(i,-1);
            if (major) improve(i);
            return i;
        }
        return best;
    }
};

// Each tier shuffles one entry per matching rule, including duplicates.
// Player indices here refer to the compact land-major or minor list.
struct Biases {
    World& w;
    std::span<const Player> players;
    bool minor;
    std::vector<Grid> options;

    Biases(World& world, std::span<const Player> roster, bool city_states)
        : w(world), players(roster), minor(city_states), options(players.size()) {}

    void claim(int player, int plot) {
        for (int k = 0; k < int(players.size()); ++k) if (player != k) {
            auto& list = options[k];
            auto it = std::find(list.begin(),list.end(),plot);
            if (it == list.end()) continue;
            list.erase(it);
            if (list.size() == 1) claim(k,list[0]);
        }
    }
    void filter(int player, BiasKind kind, const Grid& targets) {
        if (targets.empty()) return;
        auto& list = options[player];
        const bool resource = kind == BiasKind::resource;
        const bool river = kind == BiasKind::river;
        auto match = [&](int i) {
            if (river) return w.on_river(i);
            int id = resource ? w.resource[i] : kind == BiasKind::terrain ? w.terrain[i] : w.feature[i];
            return std::find(targets.begin(),targets.end(),id) != targets.end();
        };
        std::vector<Ranked> accepted;
        auto collect = [&](int radius) {
            for (int p : list) {
                int value = 0;
                for (int i : square(w,p,radius,resource ? 0 : 1)) value += match(i);
                // Terrain excludes the center only for eligibility. Feature
                // includes it for eligibility but excludes it from the score.
                if (value <= int(kind == BiasKind::terrain && match(p))) continue;
                if (kind == BiasKind::feature && match(p)) --value;
                accepted.push_back({p,double(value)});
            }
        };
        if (river) {
            collect(1);
            if (!minor && accepted.empty()) collect(3);
        } else collect((resource ? 2 : 3)-int(minor));
        if (accepted.empty()) return;
        if (!resource && !river)
            std::stable_sort(accepted.begin(),accepted.end(),[](auto a,auto b){return a.score>b.score;});
        list.clear();
        for (auto v : accepted) list.push_back(v.index);
        if (list.size() == 1) claim(player,list[0]);
    }

    Grid assign(const Grid& picks) {
        const int n = static_cast<int>(players.size());
        options.assign(n,picks);
        for (int tier = 1; tier <= 5; ++tier) {
            Grid order;
            std::vector<std::array<Grid,4>> rules(n);
            for (int p = 0; p < n; ++p)
                for (const auto& rule : start_biases())
                    if (rule.tier == tier && rule.civ == players[p].civ) {
                        order.push_back(p);
                        rules[p][int(rule.kind)].push_back(rule.index);
                    }
            w.shuffle(order);
            for (int p : order)
                for (int k = 0; k < 4; ++k) filter(p,BiasKind(k),rules[p][k]);
            if (tier < 5) {
                for (int p : order) if (options[p].size() > 1) claim(p,options[p][0]);
            } else {
                for (int p = 0; p < n; ++p) if (options[p].size() > 1) {
                    Grid remaining = options[p];
                    for (int i : remaining)
                        if (std::find(options[p].begin(),options[p].end(),i) != options[p].end()) claim(p,i);
                }
            }
        }
        Grid rest = picks, result(n,-1);
        for (int k = 0; k < n; ++k) if (!options[k].empty()) {
            result[k] = options[k][0];
            auto it = std::find(rest.begin(),rest.end(),result[k]);
            if (it != rest.end()) rest.erase(it);
        }
        for (int& i : result) if (i < 0 && !rest.empty()) {
            i = rest.front();
            rest.erase(rest.begin());
        }
        return result;
    }
};

bool place_near(World& w, int p, int r, int radius) {
    for (int i : square(w,p,radius)) if (i != p && w.can_resource(i,r) &&
        std::find(w.starts.begin(),w.starts.end(),i) == w.starts.end()) {
        w.set_resource(i,r);
        return true;
    }
    return false;
}

void legendary(World& w, const Grid& majors) {
    int extras = 5, luxuries = 3;
    // Each bonus appears in a contiguous run of 93 TypeTag entries. A failed
    // placement cannot succeed on a repeat until the map changes. Keep just
    // the first occurrence of each type, consuming every original shuffle draw.
    Grid bonus;
    for (int r=0;r<=52;++r) if (w.bonus(r)) bonus.push_back(r);
    Grid remaining(bonus.size()), order;
    auto shuffle_bonus=[&] {
        std::fill(remaining.begin(),remaining.end(),93);
        order.clear();
        for (int n=93*int(bonus.size());n>0;--n) {
            int pos=w.rng.map.get(n,"Shuffling table entry - Lua");
            if (order.size()==bonus.size()) continue;
            int k=0;
            while (pos>=remaining[k]) pos-=remaining[k++];
            if (remaining[k]--==93) order.push_back(bonus[k]);
        }
    };
    for (int p : majors) {
        // Hash-vs-index comparisons in the script always miss both existing
        // strategics and nearby luxuries. The latter produces an empty list.
        for (int r : {42,43}) if (!place_near(w,p,r,2)) place_near(w,p,r,3);
        auto around = square(w,p,4);
        if (std::any_of(around.begin(),around.end(),[&](int j){return w.continent[j] != w.continent[p];}))
            --luxuries;
        extras += 2*luxuries;
        while (extras > 0) {
            shuffle_bonus();
            if (std::none_of(order.begin(),order.end(),[&](int r){return place_near(w,p,r,2);})) break;
            --extras;
        }
    }
}
// Runs cross row boundaries in plot-index order.
Grid ocean_candidates(const World& w, int k) {
    Grid candidates;
    int run = 0;
    for (int i = 0; i < w.N; ++i) {
        if (w.terrain[i] == w.deep && w.feature[i] == -1) {
            if (++run > 2*k) candidates.push_back(i-k);
        } else run = 0;
    }
    return candidates;
}

int ocean_start(const World& w, const Grid& candidates, const Grid& land) {
    for (int radius = water_map(w) ? 1 : 3; radius >= 0; --radius) {
        std::vector<Ranked> ranked;
        for (int i : candidates) {
            auto clear = [&] {
                for (int x = -radius; x <= radius; ++x)
                    for (int y = -radius; y <= radius; ++y) {
                        if (w.norm(x,y) > radius) continue;
                        int j = w.offset(i,x,y);
                        if (j >= 0 && (w.terrain[j] != w.deep || w.feature[j] != -1)) return false;
                    }
                return true;
            };
            if (!clear()) continue;
            int nearest = w.N;
            for (int p : land) if (p >= 0) nearest = std::min(nearest,w.distance(i,p));
            ranked.push_back({i,double(nearest)});
        }
        native_sort(ranked,[](auto a,auto b){return a.score>b.score;});
        if (!ranked.empty()) return ranked.front().index;
    }
    return -1;
}
void reflect_starts(World& w, int majors) {
    std::vector<Ranked> origins;
    const int W=w.W,H=w.H;
    for (int k=0;k<majors;++k) {
        int p=w.starts[k];
        if (p<0) continue;
        int x=p%W,y=p/W;
        int dx=x<W/2 ? std::min(W/2-1-x,x) : std::min(x-W/2,W-x);
        int dy=y<H/2 ? H/2-1-y : y-H/2;
        origins.push_back({p,double(std::min(dx,dy))});
    }
    if (origins.empty()) return;
    highest_first(origins);
    int p=origins.front().index;
    int x=std::min(p%W,W-1-p%W),y=std::min(p/W,H-1-p/W);
    for (int k=0;k<majors;++k) w.starts[k]=w.cell(k%2 ? W-1-x : x,k>=2 ? H-1-y : y);
    // The only supported Mirror dimensions are 60 by 38. Candidate pairs
    // straddle the middle row or column and are tried in script order.
    constexpr int axes[][4]={{14,18,0,1},{29,9,1,0},{6,19,0,-1},{22,18,0,1},
                              {30,4,-1,0},{29,14,1,0},{10,19,0,-1},{18,18,0,1},{26,19,0,-1}};
    int k=majors;
    auto clear=[&](int i,int n) {
        for (int j=0;j<n;++j) if (w.starts[j]>=0 && w.distance(i,w.starts[j])<=(j<majors ? 6 : 5)) return false;
        return true;
    };
    Grid old=w.starts;
    for (auto [cx,cy,dx,dy] : axes) {
        if (k>=int(w.starts.size())) return;
        for (int i : {w.cell(cx,cy),w.cell(cx+dx,cy+dy)}) {
            if (w.water(i) || w.impassable(i) || !clear(i,majors)) continue;
            w.starts[k++]=i;
            if (k<int(w.starts.size()))
                w.starts[k++]=H-2*(i/W)<=2 ? w.cell(W-1-i%W,i/W) : w.cell(i%W,H-1-i/W);
            break;
        }
    }
    if (k<int(w.starts.size())) for (int i : old) if (i>=0 && clear(i,k)) {
        w.starts[k++]=i;
        if (k<int(w.starts.size())) w.starts[k]=w.N-1-i;
        break;
    }
}
Regions choose_majors(World& w, int n, Selection& selection) {
    Regions regions(w,n);
    for (int k=n-1;k>=0;--k) {
        int p=selection.select(regions.candidates(true,k),true);
        if (p>=0) selection.majors.push_back(p);
    }
    return regions;
}
} // namespace

void detail::StartCache::prepare(World& w,bool ocean_slot) {
    auto& entry=ocean_slot ? ocean : land;
    std::call_once(entry.ready,[&] {
        Selection selection{w,{},{}};
        auto initial=choose_majors(w,int(w.players.majors.size())-int(ocean_slot),selection);
        entry.plan=initial.snapshot();
        entry.majors=std::move(selection.majors);
        entry.resource=w.resource;
        entry.quantities=w.resource_count;
        entry.map=w.rng.map;
    });
}

void World::assign_starts() { assign_starts_impl(nullptr); }

void World::assign_starts_impl(detail::StartCache* cache) {
    rng.map.set_stage("major-starts");
    const bool mirror=options_.script==Script::mirror;
    const bool reflected=mirror && options_.start==1;
    int kupe = -1;
    const int major_count = static_cast<int>(players.majors.size());
    for (int i = 0; i < major_count; ++i)
        if (!mirror && players.majors[i].leader == "LEADER_KUPE") kupe = i;
    Grid candidates = kupe < 0 ? Grid{} : ocean_candidates(*this,water_map(*this) ? 1 : 3);
    const bool ocean_slot = kupe>=0 && (water_map(*this) ? !ocean_candidates(*this,2).empty() : candidates.size()>=8);
    Grid ids;
    std::vector<Player> land_players;
    for (int i = 0; i < major_count; ++i) {
        if (i == kupe && ocean_slot) continue;
        ids.push_back(i);
        land_players.push_back(players.majors[i]);
    }
    const int n = static_cast<int>(ids.size());
    Selection selection{*this,{},{}};
    auto reuse = [&] {
        cache->prepare(*this,ocean_slot);
        auto& entry=ocean_slot ? cache->ocean : cache->land;
        selection.majors=entry.majors;
        resource=entry.resource;
        resource_count=entry.quantities;
        rng.map=entry.map;
        return Regions(*this,entry.plan);
    };
    Regions regions=cache ? reuse() : choose_majors(*this,n,selection);
    rng.map.set_stage("biases");
    auto assignments = reflected ? selection.majors : Biases(*this,land_players,false).assign(selection.majors);
    assignments.resize(n,-1);
    if (options_.start == 3) {
        rng.map.set_stage("legendary");
        legendary(*this,selection.majors);
    } else if (options_.start == 1) {
        rng.map.set_stage("balanced");
        for (int p : selection.majors) {
            // Live XP2 includes resource 0 (bananas) in the removal pass.
            // Keep the first plot in axial traversal order for ties.
            int remove = -1;
            for (int j : square(*this,p,3))
                if (resource[j] >= 0 && (remove < 0 || resource[j] < resource[remove])) remove = j;
            if (remove >= 0) set_resource(remove,-1);
            for (int r : {42,43}) if (!place_near(*this,p,r,2)) place_near(*this,p,r,3);
        }
        // XP2 Tiny single-plot fertility is below the first 75-point bonus.
    }
    for (int i = 0; i < n; ++i) if (assignments[i] >= 0) {
        if (resource_set() == ResourceSet::secret_societies) {
            Grid lines{ley_line};
            shuffle(lines);
            place_near(*this,assignments[i],lines.front(),2);
        }
        starts[ids[i]] = assignments[i];
    }
    rng.map.set_stage("minor-starts");
    regions.plan_minors();
    for (int k = 0; k < regions.minor_count() && selection.minors.size() < players.minors.size(); ++k) {
        int p = selection.select(regions.candidates(false,k),false);
        if (p >= 0) selection.minors.push_back(p);
    }
    rng.map.set_stage("minor-biases");
    auto minors = reflected ? selection.minors : Biases(*this,players.minors,true).assign(selection.minors);
    std::copy(minors.begin(),minors.end(),starts.begin()+major_count);
    if (reflected) reflect_starts(*this,major_count);
    // The script still attempts water placement after its <8 candidate fallback.
    if (kupe >= 0 && !candidates.empty()) {
        int water_plot = ocean_start(*this,candidates,assignments);
        if (water_plot >= 0) starts[kupe] = water_plot;
    }
}

void World::add_goodies() {
    rng.map.set_stage("goodies");
    int tiles = 0, huts = 0;
    columns([&](int i){
        int visited = tiles++;
        if (huts && visited <= 128*huts) return;
        int f = feature[i];
        if (water(i) || impassable(i) || resource[i] >= 0 ||
            (f >= 0 && f != jungle && f != forest && f != marsh && !floodplain(f))) return;
        for (int x = -3; x <= 3; ++x) for (int y = -3; y <= 3; ++y) {
            int j = offset(i,x,y);
            if (j < 0) continue;
            int d = norm(x,y);
            if (x < 3 && y < 3 && d <= 3 && improvement[j] == 9) return;
            if (d <= 4 && std::find(starts.begin(),starts.end(),j) != starts.end()) return;
        }
        if (rng.map.get(2,"Goody Hut - LUA Goody Hut")) {
            improvement[i] = 9;
            ++huts;
        }
    });
}
} // namespace civseed
