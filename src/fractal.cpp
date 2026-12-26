#include "civseed/fractal.hpp"
#include "map_avx2.hpp"
#include "ridge_work.hpp"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>

namespace civseed {

Fractal::Fractal(Random& rng, FieldSpec spec, const Fractal* rifts) : spec_(spec) {
    const int xe = spec.xexp < 0 ? 7 : spec.xexp;
    const int ye = spec.yexp < 0 ? 6 : spec.yexp;
    if (width() <= 0 || height() <= 0 || xe > 7 || ye > 7)
        throw std::invalid_argument("expected positive dimensions and grid exponents <= 7");
    nx_ = 1 << xe;
    ny_ = 1 << ye;
    if (rifts && (nx_ < 32 || nx_ != rifts->nx_ || ny_ != rifts->ny_))
        throw std::invalid_argument("rifts require matching grids at least 32 columns wide");
    dx_ = 1000 * nx_ / width();
    dy_ = 1000 * ny_ / height();
    data_.resize((nx_ + 1) * (ny_ + 1));

    const int ex = nx_ + !(spec.flags & wrap_x);
    const int ey = ny_ + !(spec.flags & wrap_y);
    int step = 1 << std::max(0, std::min(xe, ye) - std::max(0, spec.grain));
    for (int x = 0; x < ex; x += step)
        for (int y = 0; y < ey; y += step)
            at(x,y) = static_cast<std::uint8_t>(rng.get(256, "Fractal Gen"));

    for (int span = 128; step > 1; span /= 2) {
        // Refresh before refinement only. The final edge can differ from column zero.
        refresh_border(true);
        refresh_border(false);
        step /= 2;
#ifdef CIVSEED_HAS_AVX2
        static const bool avx2=detail::avx2_available();
        if (step==1 && avx2 && !rng.trace_ && (ny_==32 || ny_==64)) {
            unsigned draws=(ex-nx_/2)*(ny_/2)+(nx_/2)*ey;
            detail::refine_avx2(data_.data(),ex,ey,ny_,span,draws,rng.state_);
            rng.state_=detail::Jump::after(draws)(rng.state_);
            rng.calls_+=draws;
            continue;
        }
#endif
        for (int x = 0; x < ex; x += step) {
            for (int y = 0; y < ey; y += step) {
                int value;
                std::string_view label;
                if ((x & step) && (y & step)) {
                    value = (at(x-step,y-step) + at(x-step,y+step)
                           + at(x+step,y-step) + at(x+step,y+step)) / 4;
                    label = "Fractal Gen 2";
                } else if (x & step) {
                    value = (at(x-step,y) + at(x+step,y)) / 2;
                    label = "Fractal Gen 3";
                } else if (y & step) {
                    value = (at(x,y-step) + at(x,y+step)) / 2;
                    label = "Fractal Gen 4";
                } else {
                    continue;
                }
                value += rng.get(span, label) - span / 2;
                at(x,y) = static_cast<std::uint8_t>(std::clamp(value, 0, 255));
            }
        }
    }

    if (rifts) {
        for (int y = 0; y <= ny_; ++y) {
            const int center = (rifts->at(3 * nx_ / 4, y) - 128) * nx_ / 1024;
            for (int offset = -15; offset <= 15; ++offset) {
                auto& v = at((nx_ + center + offset) % nx_, y);
                v = static_cast<std::uint8_t>(v * std::abs(offset) / 16);
            }
            at(nx_,y) = at(0,y);
        }
    }
    if (spec.flags & invert)
        for (int x = 0; x < nx_; ++x)
            for (int y = 0; y < ny_; ++y)
                at(x,y) = static_cast<std::uint8_t>(255 - at(x,y));
    update_levels();
}

void Fractal::refresh_border(bool x_axis) {
    const int size = x_axis ? nx_ : ny_;
    const int other = x_axis ? ny_ : nx_;
    auto cell = [&](int i, int j) -> auto& { return x_axis ? at(i,j) : at(j,i); };
    if (spec_.flags & (x_axis ? wrap_x : wrap_y)) {
        for (int j = 0; j <= other; ++j) cell(size,j) = cell(0,j);
        if (spec_.flags & center_rift) {
            for (int start : {0, size / 2}) {
                for (int i = 0; i < size / 6; ++i) {
                    const int d = 1 + std::abs(i - size / 12);
                    for (int j = 0; j <= other; ++j) cell(start+i,j) /= d;
                }
            }
        }
    } else if (spec_.flags & polar) {
        for (int j = 0; j <= other; ++j) cell(0,j) = cell(size,j) = 0;
    }
}

int Fractal::get_height(int x, int y) const {
    if (x < 0 || y < 0 || x >= width() || y >= height())
        throw std::out_of_range("plot outside field");
    return sample(x,y);
}

std::vector<std::uint8_t> Fractal::height_map() const {
    std::vector<std::uint8_t> result(static_cast<std::size_t>(width()) * height());
    auto out = result.begin();
    for (int y = 0; y < height(); ++y)
        for (int x = 0; x < width(); ++x)
            *out++ = static_cast<std::uint8_t>(get_height(x,y));
    return result;
}

void Fractal::update_levels() {
    levels_.fill(0);
    for (int x = 0; x < nx_; ++x)
        for (int y = 0; y < ny_; ++y)
            ++levels_[at(x,y)];
    int count = 0;
    for (int& level : levels_) {
        count += level;
        level = count * 100 / (nx_ * ny_);
    }
}

int Fractal::height_from_percent(int pct) const {
    if (pct <= 0) return 0;
    if (pct >= 100) return 255;
    auto it = std::upper_bound(levels_.begin(), levels_.end(), pct);
    return std::min(254, static_cast<int>(it - levels_.begin()));
}

} // namespace civseed
