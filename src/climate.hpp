#pragma once
namespace civseed::detail {
// Latitude comparisons must use the same binary64 arithmetic on both paths.
struct ClimateLines {
    double snow, tundra, desert, grass;
    explicit ClimateLines(int temperature,bool primordial=false) {
        bool hot=temperature==1, cool=temperature==3;
        snow=.8+(primordial ? .05 : 0)+(hot ? .05 : 0);
        tundra=.65+(primordial ? .1 : 0)+(hot ? .1 : cool ? -.1*1.5 : 0);
        desert=hot ? .5+.1 : cool ? .5-.1 : .5;
        grass=.1-(primordial ? .05 : 0)-(temperature==2 ? 0 : .05);
    }
};
} // namespace civseed::detail
