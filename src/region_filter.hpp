#pragma once
#include "civseed/scan.hpp"

namespace civseed::detail {
void validate_region(const RegionFilter&,int wonder);
struct RegionChecks {
    const Search& q;
    const int horses=q.adjacent_minimum(42),iron=q.adjacent_minimum(43);
    bool capacity(const World&,const Grid&) const;
    bool matches(const World&,const Grid&,bool final) const;
    bool resources(const World&,const Grid&,const Grid* majors=nullptr) const;
    bool possible(const World&,const Grid&,StartCache&) const;
};
} // namespace civseed::detail
