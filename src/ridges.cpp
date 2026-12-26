#include "civseed/fractal.hpp"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>

namespace civseed {
namespace {
struct Plate {
    int x, y, bias, direction, strength;
};

int distance(int dx, int dy) {
    return std::max({std::abs(dx), std::abs(dy), std::abs(dx + dy)});
}

int direction(int dx, int dy) {
    if (!dx && !dy) return -1;
    // Asymmetric sector boundaries measured in axial coordinates.
    if (dx > 0) {
        if (dy < 0) return 3*dx*dx > dy*dy ? 1 : 3;
        return dx*dx > 3*dy*dy ? 1 : 0;
    }
    if (dx*dx > 3*dy*dy) return 4;
    return dy > 0 ? 5 : 3;
}

std::vector<Plate> place(Random& rng, int nx, int ny, int count) {
    std::vector<Plate> plates;
    for (int i = 0; i < std::max(3, count); ++i) {
        int y = rng.get(ny, "Ridge Gen 1");
        int x = rng.get(nx, "Ridge Gen 2") - y / 2;
        int bias = 0, strength = 0;
        if (rng.get(7, "Ridge Gen 3") >= 3) bias = rng.get(7, "Ridge Gen 3") - 3;
        const int side = rng.get(6, "Ridge Gen 4");
        if (rng.get(8, "Ridge Gen 5") >= 4) strength = rng.get(8, "Ridge Gen 5") - 4;
        for (int trial = 0; ; ++trial) {
            if (trial == 10000) throw std::runtime_error("cannot fit ridge plates");
            if (std::none_of(plates.begin(), plates.end(), [&](const Plate& p) {
                return distance(x - p.x, y - p.y) <= 6;
            })) break;
            // Retries already produce axial x.
            x = rng.get(nx, "Ridge Gen 6");
            y = rng.get(ny, "Ridge Gen 7");
        }
        plates.push_back({x, y, bias, side, strength});
    }
    return plates;
}
} // namespace

void Fractal::build_ridges(Random& rng, RidgeSpec spec) {
    const std::int64_t a = spec.ridge_weight, b = spec.field_weight;
    if (a < 0 || b < 0 || a + b == 0)
        throw std::invalid_argument("invalid ridge weights");
    const auto plates = place(rng, nx_, ny_, spec.plates);
    for (int x = 0; x < nx_; ++x) {
        for (int y = 0; y < ny_; ++y) {
            int first = 1 << 30, second = first;
            for (const Plate& p : plates) {
                const int dx = x - y / 2 - p.x, dy = y - p.y;
                int d = distance(dx,dy);
                if (spec.flags) {
                    d += p.bias + rng.get(3, "Ridge Gen 8");
                    if (p.strength) {
                        const int side = direction(dx,dy);
                        if (side == p.direction) d += p.strength;
                        else if (side >= 0 && (side+3) % 6 == p.direction) d -= p.strength;
                    }
                    d = std::max(1, d);
                }
                if (d < first) {
                    second = first;
                    first = d;
                } else if (d < second) {
                    second = d;
                }
            }
            const int ridge = 255 * first / second;
            auto& cell = at(x,y);
            cell = static_cast<std::uint8_t>((ridge * a + cell * b) / (a+b));
        }
    }
    update_levels();
}
} // namespace civseed
