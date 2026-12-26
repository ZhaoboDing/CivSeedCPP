#pragma once
#include "civseed/world.hpp"
#include "civseed/order.hpp"
#include <mutex>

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

struct RegionPlan {
    Grid mass;
    // Shared across splits and fixed-map rerolls. Only the resource on the
    // tile itself can change its base fertility during start placement.
    Grid initial_resource, initial_fertility;
    std::vector<Region> majors, minors;
};

// Private to one fixed resources checkpoint. The only roster-dependent input
// before major biases is whether Kupe takes an ocean slot.
struct detail::StartCache {
    struct Entry {
        std::once_flag ready;
        RegionPlan plan;
        Grid majors, resource, quantities;
        Random map{0};
    };
    Entry land, ocean;
    // Populate exactly the same land/ocean candidate lists used by assign_starts.
    // Both lists depend on map state and player count, never on leader biases.
    void prepare(World& w, bool ocean_slot);
    bool advance(World& w) { return w.advance_impl(this); }
};

class Regions : private RegionPlan {
    const World& w;
    int fertility(int i, const Region* region = nullptr, int penalty = 0) const;
    bool contains(const Region& r,int i) const {
        return w.continent[i] == r.continent && mass[i] == r.mass;
    }
    void divide(std::vector<Region>& parts, unsigned n) const;
    void split(Region r, std::vector<Region>& out) const;
    Region chop(Region& r, bool tall, unsigned percent) const;
public:
    Regions(const World& world, unsigned major_count);
    Regions(const World& world, const RegionPlan& plan) : RegionPlan(plan), w(world) {}
    const RegionPlan& snapshot() const { return *this; }
    void plan_minors();
    int minor_count() const { return static_cast<int>(minors.size()); }
    std::vector<Ranked> candidates(bool major, int k) const;
};
} // namespace civseed
