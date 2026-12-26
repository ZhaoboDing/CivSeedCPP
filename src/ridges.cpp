#include "ridge_work.hpp"
#include "map_avx2.hpp"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>
#if defined(CIVSEED_HAS_AVX2) && defined(_MSC_VER)
#include <intrin.h>
#endif

namespace civseed {
#ifdef CIVSEED_HAS_AVX2
bool detail::avx2_available() {
#ifdef _MSC_VER
    int info[4];
    __cpuid(info,0);
    if (info[0]<7) return false;
    __cpuidex(info,1,0);
    constexpr int required=(1<<27)|(1<<28); // OSXSAVE and AVX
    if ((info[2]&required)!=required || (_xgetbv(0)&6)!=6) return false;
    __cpuidex(info,7,0);
    return (info[1]&(1<<5))!=0;
#else
    return __builtin_cpu_supports("avx2");
#endif
}
#endif

namespace {
using detail::Plate;
int distance(int dx, int dy) {
    return std::max({std::abs(dx), std::abs(dy), std::abs(dx + dy)});
}

} // namespace

int detail::ridge_direction(int dx, int dy) {
    if (!dx && !dy) return -1;
    // Asymmetric sector boundaries measured in axial coordinates.
    if (dx > 0) {
        if (dy < 0) return 3*dx*dx > dy*dy ? 1 : 3;
        return dx*dx > 3*dy*dy ? 1 : 0;
    }
    if (dx*dx > 3*dy*dy) return 4;
    return dy > 0 ? 5 : 3;
}

std::vector<Plate> detail::place(Random& rng, int nx, int ny, int count) {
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

void Fractal::build_ridges(Random& rng, RidgeSpec spec) {
    const std::int64_t a = spec.ridge_weight, b = spec.field_weight;
    if (a < 0 || b < 0 || a + b == 0)
        throw std::invalid_argument("invalid ridge weights");
    const auto plates = detail::place(rng, nx_, ny_, spec.plates);
#ifdef CIVSEED_HAS_AVX2
    static const bool avx2 = detail::avx2_available();
    if (avx2 && !rng.trace_ && nx_==2*ny_ && (ny_==32 || ny_==64)
        && plates.size()<=detail::max_plates && a+b<=16) {
        detail::ridge_avx2(data_.data(),nx_,ny_,spec,plates,rng.state());
        const auto draws=spec.flags ? std::uint32_t(nx_*ny_*plates.size()) : 0u;
        rng.state_=detail::Jump::after(draws)(rng.state_);
        rng.calls_+=draws;
        update_levels();
        return;
    }
#endif
    for (int x = 0; x < nx_; ++x) {
        for (int y = 0; y < ny_; ++y) {
            int first = 1 << 30, second = first;
            for (const Plate& p : plates) {
                const int dx = x - y / 2 - p.x, dy = y - p.y;
                int d = distance(dx,dy);
                if (spec.flags) {
                    d += p.bias + rng.get(3, "Ridge Gen 8");
                    if (p.strength) {
                        const int side = detail::ridge_direction(dx,dy);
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
