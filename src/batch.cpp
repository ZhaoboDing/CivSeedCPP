#include "batch.hpp"
#include "land_options.hpp"
#include <cstring>

namespace civseed::detail {
#ifndef CIVSEED_D3D11
std::unique_ptr<DeviceBatch> create_device(int) {
    throw std::runtime_error("GPU backend unavailable in this build");
}
#endif

#ifndef CIVSEED_TERRAIN_GPU
std::unique_ptr<TerrainDevice> create_terrain(int, const Search&, bool) {
    throw std::runtime_error("resident terrain requires a native Windows DirectCompute build");
}
#endif

void BatchItem::skip(Random& rng, std::uint32_t draws) {
    rng.calls_+=draws;
    std::uint32_t a=1103515245u,b=12345u;
    for (;draws;draws>>=1) {
        if (draws&1) rng.state_=rng.state_*a+b;
        b*=a+1;
        a*=a;
    }
}

namespace {
using enum Script;
// Resolve the short, option-only prefix in script order. The GPU consumes
// everything from the first fractal through the end of coast expansion.
// Age is stored in quarter units to preserve truncation in relief cutoffs.
TerrainSeed resolve(Random& rng,const MapOptions& options,int& temp,int& world_age,int minimum) {
    Script kind=options.script;
    const bool mixed=kind==shuffle;
    if (mixed) {
        int type=rng.get(10,"Shuffle map type");
        kind=type<5 ? fractal : type<8 ? island_plates : continents;
    }
    const bool islands=kind==archipelago || kind==island_plates;
    auto choose_age=[&]{
        int v=mixed ? 4 : options.world_age;
        if (v==4) return islands ? 1+rng.get(3,"Random World Age - Lua") : standard_age(rng,v);
        if (islands || kind==terra) return 4-v;
        return kind==primordial ? 9-2*v : standard_age(rng,v);
    };
    int age=kind==highlands || kind==wetlands ? 5 : choose_age();
    world_age=mixed ? 3 : age;
    if (kind==primordial) temp=temperature(rng,options.temperature);
    int level=mixed ? 4 : options.sea_level;
    auto sea=[&](int a,int b,int c){return sea_level(rng,level,a,b,c);};
    int offset=4*(level-2), water=0, grain=0;
    if (kind==inlandsea) grain=1+rng.get(2,"Inland Sea grain");
    else if (islands) offset=level==1 ? -4 : sea(-5,0,4);
    else if (kind==fractal) water=sea(59,62,68);
    else if (kind==primordial || kind==splintered_fractal) {
        water=sea(65,72,78);
        offset=level==4 ? sea(-5,0,4) : level==1 ? -4 : level==2 ? 4 : 0;
    } else if (kind!=highlands) {
        water=kind==seven_seas ? 56 : kind==small_continents ? sea(64,69,74) :
            land_water(rng,level,kind==pangaea || kind==mirror);
        if (level==4) offset=kind==small_continents ? sea(-5,0,4) : 0;
        if (kind==wetlands) age=choose_age();
    }
    int quarter=age*4,extra=5,ratio=8+age*3,blend=10,weight=5,multiplier=2;
    switch (kind) {
    case archipelago: quarter=5;extra=0;ratio=8;blend=5;break;
    case island_plates: quarter+=!mixed;extra=0;ratio=mixed ? 0 : 2+2*age;blend=5;break;
    case inlandsea: extra=7-age;ratio=13+age;weight=1;break;
    case fractal: case primordial: case splintered_fractal:
        extra=kind==fractal ? 5 : 10;ratio=11+2*age;weight=1;break;
    case mirror: case pangaea: extra=4;ratio=0;weight=1;break;
    case seven_seas: case small_continents: extra=10;multiplier=3;weight=1;break;
    case tilted_axis: ++quarter;break;
    case continents: if (mixed) {ratio=17;weight=1;} break;
    default: quarter+=4;break;
    }
    const auto& size=profile(options.size);
    int count=9*multiplier*(quarter<12 ? 3 : quarter>12 ? 6 : 4)/4;
    return {rng.state(),unsigned(temp),unsigned(water),unsigned(size.width),unsigned(size.height),
            unsigned(minimum),unsigned(kind),unsigned(quarter),unsigned(offset+16),unsigned(count),
            unsigned(extra),unsigned(ratio),unsigned(blend),unsigned(weight),unsigned(grain),0};
}
}
TerrainSeed BatchItem::terrain_seed(const Search& q,std::uint32_t seed,int minimum) {
    if (q.options.script!=Script::lakes) {
        Random rng(seed);
        int temp=q.options.script==Script::shuffle ? 0 : temperature(rng,q.options.temperature),age;
        return resolve(rng,q.options,temp,age,minimum);
    }
    LakesPrefix p(seed,static_cast<std::uint32_t>(q.game_seed),nullptr,q.options);
    p.resolve_options();
    return {p.rng().map.state(),unsigned(p.temperature()),unsigned(p.water_shift()+4),
            unsigned(p.width),unsigned(p.height),unsigned(minimum),0,4,16,13,5,11,10,5,0,0};
}

World BatchItem::restore_plots(const Search& q,std::uint32_t seed,const std::uint8_t* data,std::uint32_t draws) {
    if (q.options.script!=Script::lakes) {
        World w(Streams(seed,static_cast<std::uint32_t>(q.game_seed)),q.setup,q.resource_set,q.options);
        auto config=resolve(w.rng.map,q.options,w.temperature_,w.age_,0);
        Script kind=Script(config.kind);
        bool has_land=kind!=highlands && kind!=inlandsea && kind!=archipelago && kind!=island_plates;
        w.plots.resize(w.N);
        for (int i=0;i<w.N;++i) {
            // Mirror needs the entire original plot class. Other scripts
            // preserve the previous water-size test and one exception bit.
            int v=data[i]>>3;
            if (has_land) w.terrain[i]=(data[i]&1) ? World::desert : World::deep;
            if (kind==mirror) {
                w.plots[i]=(data[i]>>1)&3;
                w.water_size[i]=data[w.N+i] ? 10 : 0;
            }
            else {
                w.water_size[i]=(data[i]&2) ? 10 : 0;
                w.plots[i]=v>=World::coast ? World::ocean : 2-v%3;
                if (data[i]&4) w.plots[i]=kind==pangaea || kind==terra ? World::mountain : -1;
            }
        }
        if (kind!=seven_seas && kind!=archipelago && kind!=island_plates) w.recalculate();
        bool mixed=q.options.script==shuffle;
        skip(w.rng.map,draws-unsigned(mixed));
        if (mixed) w.temperature_=temperature(w.rng.map,4);
        w.rng.map.set_stage(config.ratio ? "lonely-mountains" : "coastal-mountains");
        return w;
    }
    LakesPrefix p(seed,static_cast<std::uint32_t>(q.game_seed),nullptr,q.options);
    p.resolve_options();
    auto roster=resolve_players(p.game_stream(),q.setup,q.options.size);
    World w(p,std::move(roster),q.resource_set,true);
    w.starts.assign(w.players.majors.size()+w.players.minors.size(),-1);
    for (int i=0;i<w.N;++i) w.plots[i]=int(data[i]&7)-1;
    skip(w.rng.map,draws);
    w.rng.map.set_stage("lonely-mountains");
    return w;
}

void BatchItem::restore_base(World& w,const std::uint8_t* data,std::uint32_t draws) {
    for (int i=0;i<w.N;++i) {
        w.terrain[i]=data[i]>>3;
        if (w.options_.script==Script::mirror) {
            int v=w.terrain[i];
            w.plots[i]=v>=World::coast ? World::ocean : 2-v%3;
            if (v<World::coast) w.continent[i]=int((draws>>(i%w.W<=w.W/2 ? 16 : 24))&255);
        } else if ((w.options_.script==Script::pangaea || w.options_.script==Script::terra) &&
                   (data[i]&4)) w.plots[i]=World::hills;
    }
    skip(w.rng.map,draws&65535u);
    w.rng.map.set_stage("coasts");
    ++w.step_;
}

void BatchItem::prepare(const Search& q, std::uint32_t seed, Packet* packets) {
    auto game = static_cast<std::uint32_t>(q.game_seed);
    auto pack = [&](Fractal& f, Random& rng, RidgeSpec spec, Packet& out) {
        if (spec.plates>max_plates || (f.nx()!=128 && f.nx()!=64) ||
            f.ny()!=f.nx()/2 || (f.nx()==64 && spec.flags) || rng.trace_)
            throw std::logic_error("unsupported GPU ridge parameters");
        const auto plates = place(rng,f.nx(),f.ny(),spec.plates);
        out.count = static_cast<std::uint32_t>(plates.size());
        out.state = rng.state();
        out.flags = spec.flags;
        out.blend = spec.ridge_weight;
        out.weight = spec.field_weight;
        for (std::size_t i=0;i<plates.size();++i) {
            auto p=plates[i];
            out.plate[i]={p.x,p.y,p.bias,p.direction+8*p.strength};
        }
        for (int x=0;x<f.nx();++x)
            std::memcpy(out.field+x*64,f.data_.data()+x*(f.ny()+1),f.ny());
        // Each flagged cell consumes one LCG draw per plate. Compose the
        // entire affine jump modulo 2^32 without changing the trace path.
        if (spec.flags) {
            auto draws = out.count * f.nx() * f.ny();
            skip(rng,draws);
        }
    };
    if (q.options.script==Script::lakes) {
        prefix.emplace(seed,game,nullptr,q.options);
        for (int i=0;i<5;++i) prefix->advance();
        for (int i=0;i<2;++i) {
            prefix->rng_.map.set_stage(LakesPrefix::stages[5+i]);
            pack(prefix->fields_[3+i],prefix->rng_.map,{13,1,10,5},packets[i]);
        }
    } else {
        world.emplace(World(seed,game,q.setup,nullptr,q.resource_set,q.options,&work));
        pack(*work.h,world->rng.map,work.spec,packets[0]);
        if (!work.highlands()) pack(*work.m,world->rng.map,work.spec,packets[1]);
    }
}

World BatchItem::finish(const Search& q, const Output* outputs) {
    auto restore = [](Fractal& f, const Output& out) {
        for (int x=0;x<f.nx();++x)
            std::memcpy(f.data_.data()+x*(f.ny()+1),out.data()+x*64,f.ny());
        f.update_levels();
    };
    if (prefix) {
        for (int i=0;i<2;++i) restore(prefix->fields_[3+i],outputs[i]);
        prefix->completed_ = LakesPrefix::stages.size();
        return World(*prefix,q.setup,q.resource_set);
    }
    restore(*work.h,outputs[0]);
    if (!work.highlands()) restore(*work.m,outputs[1]);
    world->finish_plots(work);
    return std::move(*world);
}
} // namespace civseed::detail
