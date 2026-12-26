#pragma once
#include "civseed/world.hpp"
#include "civseed/order.hpp"

namespace civseed {
struct Yield {
    int food = 0, production = 0, weighted = 0;
    Yield& operator+=(const Yield& y) {
        food += y.food;
        production += y.production;
        weighted += y.weighted;
        return *this;
    }
};
Yield yields(const World& w, int i);

struct Region {
    int continent, mass, west, east, south, north;
    std::uint32_t fertility = 0, divisions = 0;
    bool cut_w = false, cut_e = false, cut_s = false, cut_n = false;
};

class Regions {
    const World& w;
    Grid mass = World::grid();
    std::vector<Region> majors, minors;
    int fertility(int i, const Region* region = nullptr, bool exclude = false) const;
    bool contains(const Region& r,int i) const {
        return w.continent[i] == r.continent && mass[i] == r.mass;
    }
    void divide(std::vector<Region>& parts, unsigned n) const;
    void split(Region r, std::vector<Region>& out) const;
    Region chop(Region& r, bool tall, unsigned percent) const;
public:
    Regions(const World& world, unsigned major_count);
    void plan_minors();
    int minor_count() const { return static_cast<int>(minors.size()); }
    std::vector<Ranked> candidates(bool major, int k) const;
};
} // namespace civseed
