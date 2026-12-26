#pragma once
#include "civseed/fractal.hpp"
#include <optional>

namespace civseed::detail {
struct Plate {
    int x, y, bias, direction, strength;
};
std::vector<Plate> place(Random&, int nx, int ny, int count);

// Suspend a non-Lakes script at its final independent ridge field(s).
// The rejection loop and any earlier relief passes stay on the CPU.
struct RidgeWork {
    std::optional<Fractal> h, m, lakes;
    RidgeSpec spec{};
    double age = 0;
    int extra = 0, ratio = 0, threshold = 0;
    bool islands = false;
    bool highlands() const { return lakes.has_value(); }
};
} // namespace civseed::detail
