#pragma once
#include "civseed/fractal.hpp"
#include <optional>

namespace civseed::detail {
constexpr int max_plates = 40;
// Composition of map RNG steps in unsigned 32-bit arithmetic.
struct Jump {
    std::uint32_t mul, add;
    constexpr std::uint32_t operator()(std::uint32_t state) const { return state*mul+add; }
    static constexpr Jump after(std::uint32_t draws) {
        Jump result{1,0}, step{1103515245u,12345u};
        for (; draws; draws>>=1) {
            if (draws&1) result={result.mul*step.mul,step(result.add)};
            step={step.mul*step.mul,step(step.add)};
        }
        return result;
    }
};

struct Plate {
    int x, y, bias, direction, strength;
};
std::vector<Plate> place(Random&, int nx, int ny, int count);
int ridge_direction(int dx, int dy);

#ifdef CIVSEED_HAS_AVX2
void ridge_avx2(std::uint8_t* data, int nx, int ny, RidgeSpec spec,
                std::span<const Plate> plates, std::uint32_t state);
#endif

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
