#pragma once
#include "civseed/profile.hpp"
#include "civseed/random.hpp"

namespace civseed::detail {
inline int temperature(Random& rng,int setting) {
    return setting==4 ? 1+rng.get(3,"Random Temperature- Lua") : setting;
}
inline int standard_age(Random& rng,int setting) {
    return setting==4 ? 2+rng.get(4,"Random World Age - Lua") :
        setting==1 ? 5 : setting==2 ? 3 : 2;
}
inline int sea_level(Random& rng,int setting,int lo,int mid,int hi) {
    return setting==4 ? lo+1+rng.get(hi-lo,"Random Sea Level - Lua") :
        setting==1 ? lo : setting==2 ? mid : hi;
}
inline int land_water(Random& rng,int setting,bool single) {
    return single ? sea_level(rng,setting,53,58,63) : sea_level(rng,setting,57,62,66);
}
} // namespace civseed::detail
