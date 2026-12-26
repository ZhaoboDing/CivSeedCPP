#include "civseed/world.hpp"
#include "ridge_work.hpp"
#include "land_options.hpp"
#include "components.hpp"
#include <cmath>
#include <optional>

namespace civseed {
namespace {
int shift(const Grid& totals, int radius) {
    const int n = static_cast<int>(totals.size());
    int sum=0, index=0;
    for (int j=-radius;j<=radius;++j) sum+=totals[(n+j)%n];
    int best=sum;
    for (int i=1;i<n;++i) {
        sum+=totals[(i+radius)%n]-totals[(n+i-radius-1)%n];
        if (sum<best) {
            best=sum;
            index=i;
        }
    }
    return index;
}

} // namespace

void World::shift_plots() {
    Grid cols(W), rows(H);
    for (int y=0;y<H;++y) for (int x=0;x<W;++x) {
        int dry=plots[y*W+x+1]!=ocean;
        cols[x]+=dry;
        rows[y]+=dry;
    }
    int dx = shift(cols,W/10), dy = shift(rows,H/15);
    if (!dx && !dy) return;
    Grid old = plots;
    for (int y=0;y<H;++y) {
        auto row=old.data()+((y+dy)%H)*W;
        auto out=plots.data()+y*W;
        std::copy_n(row+dx,W-dx,out);
        std::copy_n(row,dx,out+W-dx);
    }
    plots[N]=plots[0];
}

// The layer is sampled before translating the previous layers. Its tests for
// neighboring land use zero-based regional indices, but writes are one-based.
void World::overlay(const Fractal& f, int pct, int west, int width, bool carve, int exclusion) {
    if (!width) width = W;
    const Script id = options_.script;
    const bool lakes = id == Script::lakes;
    const bool plates = id == Script::island_plates || id == Script::shuffle;
    const bool tilted = id == Script::tilted_axis;
    const int threshold = f.height_from_percent(pct);
    Grid add;
    auto dry = [&](int j) { return plots[j] == land; };
    for (int y=0; y<H; ++y) for (int x=0; x<width; ++x) {
        const int i = y*width+x;
        if (lakes) {
            if (dry(i) || any(i,dry) || f.sample(x,y)>=threshold) continue;
        } else {
            if (f.sample(x,y)<=threshold || (!plates && (dry(i) || any(i,dry)))) continue;
        }
        if (tilted && distance(i,cell(W/2,H/2))<=exclusion) continue;
        if (id==Script::terra && distance(cell(x,y),0)<=H/10) continue;
        add.push_back(y*W+x+1+west);
    }
    if (id != Script::terra && !tilted) shift_plots();
    for (int i : add) plots[i] = carve ? ocean : land;
}

void World::relief(const Fractal& h, const Fractal& m, double age, int extra, bool islands, int ratio) {
    const int low1 = h.height_from_percent(int(28-age)), high1 = h.height_from_percent(int(28+age));
    const int low2 = h.height_from_percent(int(72-age)), high2 = h.height_from_percent(int(72+age));
    const int shoulder = int(91-age*2-extra);
    const int pass = h.height_from_percent(shoulder), foothill = m.height_from_percent(shoulder);
    const int peak = m.height_from_percent(int(97-age-extra));
    const int top = m.height_from_percent(100), high = m.height_from_percent(99);
    const int mid = m.height_from_percent(97), low = m.height_from_percent(95);
    for (int y=0;y<H;++y) for (int x=0;x<W;++x) {
        int i=y*W+x;
        int a=h.sample(x,y), b=m.sample(x,y);
        if (plots[i+1] == ocean) {
            if (islands) {
                if (b==top) plots[i+1] = mountain;
                else if (b==high) plots[i+1] = hills;
                else if (b==mid || b==low) plots[i+1] = land;
            }
            continue;
        }
        if (b >= peak && a < pass) plots[i+1] = mountain;
        else if (b >= foothill || (a >= low1 && a <= high1) || (a >= low2 && a <= high2))
            plots[i+1] = hills;
        else plots[i+1] = land;
    }
    if (ratio<0) return;
    rng.map.set_stage("coastal-mountains");
    columns([&](int i) {
        if (plots[i+1] == mountain && any(i,[&](int j) { return plots[j] == ocean; })
            && rng.map.get(10,"Coastal Mountain Removal") < 9) plots[i+1] = hills;
    });
    if (!ratio) return;
    Grid choices;
    choices.reserve(N);
    int peaks = 0;
    columns([&](int i) {
        if (plots[i] == mountain) ++peaks;
        else if (plots[i] != ocean) choices.push_back(i);
    });
    int quota = std::max(0,(static_cast<int>(choices.size())+peaks)/ratio - peaks);
    rng.map.set_stage("lonely-mountains");
    shuffle(choices);
    for (int i : choices) {
        if (std::find(neighbors(i).begin(),neighbors(i).end(),-1)!=neighbors(i).end()) continue;
        if (any(i,[&](int j) { return plots[j] == ocean || plots[j] == mountain; })) continue;
        plots[i] = mountain;
        if (--quota < 0) break; // Lua stops only after exceeding the quota.
    }
}

// Walk from one pole to the other, then translate the two banks in opposite
// directions. The first diagonal step overwrites the starting row's limits.
void World::center_rift() {
    auto draw = [&](int n) { return rng.map.get(n,"FractalWorld Center Rift Direction - Lua"); };
    int sign = rng.map.get(2,"FractalWorld Center Rift Lean - Lua") ? -1 : 1;
    int x = W/2-sign*(H/8), y = 0, limit = W/2+sign*(H/8);
    int forward = sign==1 ? NE : NW, backward = sign==1 ? NW : NE;
    int across = sign==1 ? E : West, dir = forward;
    Grid left(H), right(H);
    plots[x+1] = ocean;
    while (y<H-1) {
        int length = rng.map.get(1+H/(dir==forward ? 8 : dir==backward ? 11 : 14),
                                 "FractalWorld Center Rift Segment Length - Lua");
        int next = backward;
        if (sign*(x-limit)<0) {
            if (dir==across) next = draw(3)==1 ? backward : forward;
            else if (dir==backward) next = draw(4)==2 ? across : forward;
            else if (draw(2)==1 && y>H*.28) next = across;
        }
        while (length-- && y<H-1) {
            if (dir==across) x += sign;
            else {
                x = adj(cell(x,y),dir)%W;
                ++y;
            }
            if (y>0) {
                if (dir!=E) left[y-1] = x-1;
                if (dir!=West) right[y-1] = x+1;
            }
            plots[cell(x,y)+1] = ocean;
        }
        dir = next;
    }
    left.back() = x-1;
    right.back() = x+1;
    int dy = 2*sign;
    for (int side : {-1,1}) {
        int step = dy*side/2;
        for (int row=step>0 ? 2 : H-3; row>=0 && row<H; row+=step) {
            int first = side<0 ? 3 : right[row];
            int last = side<0 ? left[row] : W-4;
            if (first<0 || last>=W) {
                for (int col=first;col<=last;++col)
                    plots[cell(col+3*side,row-dy*side)+1]=plots[cell(col,row)+1];
            } else if (first<=last) {
                // The two rows differ by two and the source leaves a three-cell margin.
                std::copy_n(plots.data()+row*W+first+1,last-first+1,
                            plots.data()+(row-dy*side)*W+first+3*side+1);
            }
        }
    }
    for (int row=0; row<H; ++row) {
        int l = row-dy, r = row+dy;
        int first = l<0 || l>=H ? 0 : r<0 || r>=H ? right[row] : left[l]-2;
        int last = r<0 || r>=H ? W-1 : l<0 || l>=H ? left[row] : right[r]+2;
        for (int col=first;col<=last;++col) plots[cell(col,row)+1] = ocean;
    }
}

World::World(Streams streams,const PlayerSetup& setup,ResourceSet resources,MapOptions options)
    : HexGrid(options.size,script_info(options.script).wraps),rng(streams),
      players(resolve_players(rng.game,setup,options.size)),
      resource_set_(resources),options_(options),temperature_(options.temperature),age_(5) {
    starts.assign(players.majors.size()+players.minors.size(),-1);
    plots.assign(N+1,-1);
    rng.map.set_stage("options");
    if (options.script!=Script::shuffle) temperature_=detail::temperature(rng.map,temperature_);
}

World::World(std::uint32_t seed, std::uint32_t game, const PlayerSetup& setup, Trace* trace,
             ResourceSet resources, MapOptions options, detail::RidgeWork* deferred)
    : World(Streams(seed,game,trace),setup,resources,options) {
    if (deferred) {
        generate_plots(*deferred);
        return;
    }
    detail::RidgeWork work;
    generate_plots(work);
    work.h->build_ridges(rng.map,work.spec);
    if (!work.highlands()) work.m->build_ridges(rng.map,work.spec);
    finish_plots(work);
}

void World::finish_plots(const detail::RidgeWork& work) {
    if (work.highlands()) {
        const auto& passes = *work.h;
        const auto& relief = *work.m;
        const auto& lakes_field = *work.lakes;
        const int threshold = work.threshold;
        int wet = lakes_field.height_from_percent(85);
        int high = relief.height_from_percent(75), mid = relief.height_from_percent(43);
        for (int i=0;i<N;++i) {
            int x=i%W,y=i/W,h=relief.sample(x,y);
            plots[i+1] = lakes_field.sample(x,y)>=wet ? ocean :
                         h>=high && passes.sample(x,y)<threshold ? mountain : h>=mid ? hills : land;
        }
    } else {
        relief(*work.h,*work.m,work.age,work.extra,work.islands,work.ratio);
        // Pangaea and Mirror consume the direction even when no plot shifts.
        if (options_.script==Script::pangaea || options_.script==Script::mirror)
            rng.map.get(2,"Pangaea shift");
    }
    if (options_.script==Script::shuffle) temperature_ = 1+rng.map.get(3,"Random Temperature- Lua");
    plots.resize(N);
}

void World::generate_plots(detail::RidgeWork& work) {
    auto tectonics = [&](double age, int extra, int ratio, int blend=10,
                         int weight=5, int multiplier=2, bool islands=false) {
        rng.map.set_stage("tectonics");
        FieldSpec field{W,H,3,fractal_flags()};
        work.h.emplace(rng.map,field);
        work.m.emplace(rng.map,field);
        work.spec = {int(9*multiplier*(age<3 ? .75 : age>3 ? 1.5 : 1.)),fractal_flags(),blend,weight};
        work.age=age;
        work.extra=extra;
        work.ratio=ratio;
        work.islands=islands;
    };
    using enum Script;
    Script id = options_.script;
    auto& random = rng.map;
    const bool mixed = id==Script::shuffle;
    if (mixed) {
        int type = random.get(10,"Shuffle map type");
        id = type<5 ? fractal : type<8 ? island_plates : continents;
    }
    const bool arch = id==archipelago, plates = id==island_plates;
    auto age_choice = [&] {
        int a = mixed ? 4 : options_.world_age;
        if (a==4) return arch || plates ? 1+random.get(3,"Random World Age - Lua")
                                        : detail::standard_age(random,a);
        if (arch || plates || id==terra) return 4-a;
        if (id==primordial) return 9-2*a;
        return detail::standard_age(random,a);
    };
    int age = id==highlands || id==wetlands ? 5 : age_choice();
    age_ = mixed ? 3 : age;
    if (id==primordial && options_.temperature==4)
        temperature_ = 1+random.get(3,"Random Temperature- Lua");
    int level = mixed ? 4 : options_.sea_level;
    auto sea = [&](int lo,int mid,int hi) {
        return detail::sea_level(random,level,lo,mid,hi);
    };
    auto layer = [&](int grain, int pct, int exp=7, int west=0, int width=0, bool carve=false) {
        random.set_stage("islands");
        Fractal f(random,{W,H,grain,fractal_flags(),exp,exp-1});
        int exclusion = tilted_axis==id ? H/(grain==3 ? 10 : grain==4 ? 15 : 19) : 0;
        overlay(f,pct,west,width,carve,exclusion);
    };
    // Script tables use string keys for map sizes but the lookup uses a
    // numeric size index, selecting the fallback value of four plates.
    auto field = [&](int grain,int rift) {
        random.set_stage("landmass");
        std::optional<Fractal> r;
        if (rift) r.emplace(random,FieldSpec{W,H,rift,0,6,5});
        Fractal f(random,{W,H,grain,polar,6,5},r ? &*r : nullptr);
        f.build_ridges(random,{4,0,1,2});
        return f;
    };
    if (id==highlands || id==inlandsea) recalculate();
    if (id==highlands) {
        FieldSpec field_spec{W,H,5,0,6,5};
        work.m.emplace(random,field_spec);
        work.lakes.emplace(random,FieldSpec{W,H,3,0,6,5});
        work.h.emplace(random,field_spec);
        work.threshold = work.h->height_from_percent(85);
        work.spec = {4,0,1,2};
        return;
    }
    if (id==inlandsea) {
        int west=int(W*.18)-1, south=int(H*.28)-1;
        int width=int(std::ceil(W*.82))-1-west, height=int(std::ceil(H*.72))-1-south;
        Fractal f(random,{width,height,1+random.get(2,"Inland Sea grain"),polar});
        int cut = f.height_from_percent(60);
        double cx=W/2-1, cy=H/2-1, a=cx/2, b=cy*.35;
        for (int i=0;i<N;++i) {
            int x=i%W-west, y=i/W-south;
            double dx=i%W-cx, dy=i/W-cy;
            bool sea_plot = dx*dx/(a*a)+dy*dy/(b*b)<=1 ||
                (x>=0 && y>=0 && x<width && y<height && f.sample(x,y)>=cut);
            plots[i+1] = sea_plot ? ocean : land;
        }
        tectonics(age,7-age,13+age,10,1);
        return;
    }
    if (arch || plates) {
        std::fill(plots.begin()+1,plots.end(),ocean);
        int offset = (level==1 ? -4 : sea(-5,0,4));
        if (arch) {
            layer(3,75+offset,6);
            layer(4,85+offset);
            layer(5,95+offset);
            tectonics(1.25,0,8,5);
        } else {
            layer(3,65+offset);
            layer(4,95+offset);
            layer(4,90+offset,7,0,0,true);
            tectonics(age+(mixed ? 0 : .25),0,mixed ? 0 : 2+2*age,5);
        }
        return;
    }
    if (id==fractal || id==primordial || id==splintered_fractal) {
        int water = id==fractal ? sea(59,62,68) : sea(65,72,78);
        int offset = id==fractal ? 0 : level==4 ? sea(-5,0,4) : level==1 ? -4 : level==2 ? 4 : 0;
        Fractal f = field(3,-1);
        int cut = f.height_from_percent(water);
        for (int i=0;i<N;++i)
            plots[i+(id!=fractal)] = f.sample(i%W,i/W)<=cut ? ocean : land;
        if (id==fractal) {
            for (int i=0;i<N;++i) terrain[i] = plots[i]==ocean ? deep : desert;
            recalculate();
            shift_plots();
            tectonics(age,5,11+2*age,10,1,2,true);
        } else {
            Fractal h(random,{W,H,3,0,6,5});
            Fractal m(random,{W,H,3,0,6,5});
            h.build_ridges(random,{4,fractal_flags(),1,2});
            m.build_ridges(random,{2,fractal_flags(),6,1});
            relief(h,m,age,0,true,-1);
            terrain[0] = deep;
            for (int i=1;i<N;++i) terrain[i] = plots[i]==ocean ? deep : desert;
            recalculate();
            shift_plots();
            if (id==primordial) {
                layer(3,68+offset,6);
                layer(3,77+offset,6);
                layer(4,86+offset);
                layer(5,95+offset);
            } else layer(3,75+offset,6);
            shift_plots();
            tectonics(age,10,11+2*age,10,1);
        }
        return;
    }
    bool single = id==pangaea || id==mirror, small = id==small_continents, tilted = id==tilted_axis;
    int water = id==seven_seas ? 56 : small ? sea(64,69,74) : detail::land_water(random,level,single);
    int mod = level==4 ? (small ? sea(-5,0,4) : 0) : 4*(level-2);
    if (id==wetlands) age = age_choice();
    detail::Components landmasses;
    for (int attempt=0;;++attempt) {
        if (attempt>=1024) throw std::runtime_error("landmass rejection limit exceeded");
        random.set_stage("landmass");
        bool fixed = small || id==seven_seas;
        int grain = fixed ? 3 : (random.get(7,"Continental grain")<4)==single ? 1 : 2;
        int rift = fixed ? 0 : random.get(3,"Continental rift");
        Fractal f = field(grain,rift);
        int cut = f.height_from_percent(water), total=0;
        for (int x=0;x<W;++x) for (int y=0;y<H;++y) {
            int i=y*W+x, value=f.sample(x,y);
            bool dry = value>=cut;
            if (id==seven_seas) dry = value<=cut;
            else if (single) dry = value>cut;
            else if (!small) {
                int d = tilted ? distance(i,cell(W/2,H/2)) : std::min(y,H-1-y);
                int buffer = tilted ? H/8 : H/13;
                if (d<=buffer) dry = false;
                else if (!mixed && dry && d<=buffer+buffer/2)
                    dry = random.get(d-buffer+1,"Polar land") == 0;
            }
            plots[i] = dry ? land : ocean;
            terrain[i] = dry ? desert : deep;
            total += dry;
        }
        if (!single && !tilted) shift_plots();
        if (id==seven_seas) break;
        if (!single && !small && !tilted) center_rift();
        // Only pre-shift connectivity matters for rejection. Retain the prior
        // water sizes because the next accepted map reads them for flat coasts.
        landmasses.build(*this,terrain);
        int largest=landmasses.largest_land(*this);
        bool accepted=single ? largest>=total*.84 :
            id==terra ? largest>=total*.55 && largest<=total*.648 :
            largest<=total*(small ? .34 : tilted ? .50 : .64);
        if (accepted) {
            landmasses.assign_areas(*this,true);
            break;
        }
        landmasses.water_sizes(*this);
    }
    if (single) {
        tectonics(age,4,0,10,1);
        return;
    }
    if (id==seven_seas || small) {
        layer(4,85+(small ? mod : 0));
        layer(5,95+(small ? mod : water));
        tectonics(age,10,8+age*3,10,1,3);
        return;
    }
    if (id==continents_islands || tilted || id==terra) {
        for (int half=0;half<(id==terra ? 2 : 1);++half) {
            for (int g=3;g<=5;++g) {
                int padding = W/(2*g+4);
                int west = id==terra ? half*W/2+padding : 0;
                int width = id==terra ? W/2-2*padding : W;
                layer(g,(g==3 ? 82 : g==4 ? 87 : 95)+mod,g==3 ? 6 : 7,west,width);
            }
        }
    } else if (id==wetlands) layer(4,87+mod);
    double adjustment = id==continents ? age : tilted ? age+.25 : age+1;
    tectonics(adjustment,5,mixed ? 17 : 8+age*3,10,mixed ? 1 : 5);
}
} // namespace civseed
