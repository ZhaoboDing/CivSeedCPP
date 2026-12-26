#include "region_filter.hpp"
#include "regions.hpp"

namespace civseed::detail {
namespace {
using Anchor=RegionFilter::Anchor;
using Layer=RegionFilter::Layer;

Grid ring(const World& w,const Grid& anchors,int radius) {
    Grid result;
    if (radius==1) {
        for (int a:anchors) for (int i:w.neighbors(a))
            if (i>=0 && std::find(anchors.begin(),anchors.end(),i)==anchors.end() &&
                std::find(result.begin(),result.end(),i)==result.end()) result.push_back(i);
    } else {
        for (int i=0;i<w.N;++i) {
            int d=w.N;
            for (int a:anchors) d=std::min(d,w.distance(i,a));
            if (d>0 && d<=radius) result.push_back(i);
        }
    }
    return result;
}

bool strategic_site(const World& w,int i,int id) {
    // Same bare terrain masks as XP2 resources 42 and 43. Fissures only
    // occupy previously bare tiles. Ignore other restrictions for a bound.
    const int t=w.terrain[i];
    return w.feature[i]<0 && (id==42 ? t==0 || t==3 : t==1 || t==4 || t==7 || t==10);
}

bool room(const World& w,const Grid& cells,int id,int minimum,const Grid* majors) {
    int have=0;
    Grid free;
    for (int i:cells) {
        int r=w.resource[i];
        if (r==id) ++have;
        else if (strategic_site(w,i,id) &&
                 (r<0 || w.options().start==1 || (!majors && World::bonus(r))))
            free.push_back(i);
    }
    if (have>=minimum) return true;
    // Balanced can clear any resource, Legendary only loses bonuses at
    // major selection. Both add at most one of each strategic per major.
    if (w.options().start==2 || have+int(free.size())<minimum) return false;
    if (!majors) return have+int(w.players.majors.size())>=minimum;
    for (int p:*majors) {
        // place_near traverses an axial square, not a hex disk.
        bool close=false;
        for (int x=-3;x<=3 && !close;++x) for (int y=-3;y<=3;++y) {
            int i=w.offset(p,x,y);
            if (i!=p && std::find(free.begin(),free.end(),i)!=free.end()) {close=true;break;}
        }
        if (close && ++have>=minimum) return true;
    }
    return false;
}
} // namespace

void validate_region(const RegionFilter& r,int wonder) {
    if (r.anchor==Anchor::wonder && wonder<0) throw std::invalid_argument("region requires a wonder");
    if (r.anchor!=Anchor::wonder && r.anchor!=Anchor::start) throw std::invalid_argument("invalid region anchor");
    int limit=r.layer==Layer::resource ? World::ley_line : r.layer==Layer::terrain ?
        int(World::deep) : r.layer==Layer::feature ? int(World::paititi) : -1;
    if (r.radius<1 || r.id<0 || r.id>limit || r.minimum<0)
        throw std::invalid_argument("expected positive radius, valid layer ID and nonnegative minimum");
}

bool RegionChecks::capacity(const World& w,const Grid& tiles) const {
    if (!q.prune) return true;
    for (auto r:q.regions) {
        if (r.anchor!=Anchor::wonder || !r.minimum) continue;
        if (r.layer==Layer::feature && (r.id==World::oasis || r.id==World::fissure)) continue;
        if (r.layer==Layer::resource && (r.radius==1 || (r.id!=42 && r.id!=43))) continue;
        int count=0;
        for (int j:ring(w,tiles,r.radius)) {
            if (r.layer==Layer::resource) count+=strategic_site(w,j,r.id);
            else count+=(r.layer==Layer::terrain ? w.terrain[j] : w.feature[j])==r.id;
        }
        if (count<r.minimum) return false;
    }
    if (!horses && !iron) return true;
    int h=0,i=0;
    for (int j:ring(w,tiles,1)) {
        h+=strategic_site(w,j,42);
        i+=strategic_site(w,j,43);
    }
    return h>=horses && i>=iron;
}

bool RegionChecks::matches(const World& w,const Grid& tiles,bool final) const {
    for (const auto& r:q.regions) {
        if (!r.minimum) continue;
        if (!final && (r.anchor!=Anchor::wonder || r.layer==Layer::resource)) continue;
        const auto& field=r.layer==Layer::resource ? w.resource : r.layer==Layer::terrain ? w.terrain : w.feature;
        auto cells=r.anchor==Anchor::start ? ring(w,{w.starts[0]},r.radius) : ring(w,tiles,r.radius);
        if (std::count_if(cells.begin(),cells.end(),[&](int i){return field[i]==r.id;})<r.minimum) return false;
    }
    return true;
}

bool RegionChecks::resources(const World& w,const Grid& tiles,const Grid* majors) const {
    if (!q.prune) return true;
    if (horses || iron) {
        auto cells=ring(w,tiles,1);
        if ((horses && !room(w,cells,42,horses,majors)) ||
            (iron && !room(w,cells,43,iron,majors))) return false;
    }
    for (const auto& r:q.regions) {
        if (r.anchor==Anchor::wonder && r.radius>1 && r.layer==Layer::resource &&
            (r.id==42 || r.id==43) && !room(w,ring(w,tiles,r.radius),r.id,r.minimum,majors)) return false;
    }
    return true;
}

bool RegionChecks::possible(const World& initial,const Grid& tiles,StartCache& cache) const {
    if (!q.prune) return true;
    const bool check_start=std::any_of(q.regions.begin(),q.regions.end(),
        [](auto r) {return r.anchor==Anchor::start;});
    if (!horses && !iron && !check_start && q.max_distance>=initial.N) return true;
    const bool mirror=q.options.script==Script::mirror;
    // Mirror can reflect a pick. Kupe can be placed outside the land pool.
    const bool check_picks=!mirror && q.setup.human!="random" && q.setup.human!="LEADER_KUPE";
    for (bool ocean:{false,true}) {
        if (mirror && ocean) break;
        World w=initial;
        cache.prepare(w,ocean);
        const auto& picks=(ocean ? cache.ocean : cache.land).majors;
        if (check_picks && std::none_of(picks.begin(),picks.end(),[&](int p) {
            if (q.wonder>=0 && std::none_of(tiles.begin(),tiles.end(),
                [&](int i){return w.distance(p,i)<=q.max_distance;})) return false;
            for (auto r:q.regions) {
                if (r.anchor!=Anchor::start || !r.minimum) continue;
                auto cells=ring(w,{p},r.radius);
                if (r.layer==Layer::resource) {
                    if ((r.id==42 || r.id==43) && !room(w,cells,r.id,r.minimum,&picks)) return false;
                } else {
                    const auto& grid=r.layer==Layer::terrain ? w.terrain : w.feature;
                    if (std::count_if(cells.begin(),cells.end(),[&](int i){return grid[i]==r.id;})<r.minimum)
                        return false;
                }
            }
            return true;
        })) continue;
        if (resources(w,tiles,&picks)) return true;
    }
    return false;
}
} // namespace civseed::detail
