#pragma once

#include "random.hpp"
#include <array>
#include <span>
#include <vector>

namespace civseed {
namespace detail { struct BatchItem; }

enum Flag {
    wrap_x = 1, wrap_y = 2, percent = 4, polar = 8, center_rift = 16, invert = 32
};

struct FieldSpec {
    int width, height, grain;
    int flags = 0, xexp = -1, yexp = -1;
};

struct RidgeSpec {
    int plates, flags, ridge_weight, field_weight;
};

class Fractal {
public:
    Fractal(Random& rng, FieldSpec spec, const Fractal* rifts = nullptr);
    void build_ridges(Random& rng, RidgeSpec spec);

    // Internal grid is column major, including the extra interpolation edges.
    std::span<const std::uint8_t> grid() const { return data_; }
    int nx() const { return nx_; }
    int ny() const { return ny_; }
    int width() const { return spec_.width; }
    int height() const { return spec_.height; }
    int get_height(int x, int y) const;
    int height_from_percent(int pct) const;
    std::vector<std::uint8_t> height_map() const; // row major

private:
    friend struct detail::BatchItem;
    FieldSpec spec_;
    int nx_, ny_, dx_, dy_;
    std::vector<std::uint8_t> data_;
    std::array<int, 256> levels_{};

    int index(int x, int y) const { return x * (ny_ + 1) + y; }
    std::uint8_t& at(int x, int y) { return data_[index(x,y)]; }
    int at(int x, int y) const { return data_[index(x,y)]; }
    friend class World;
    // Internal sampling loops already iterate inside the field rectangle.
    int sample(int x, int y) const {
        const int i=x*dx_/1000, u=x*dx_%1000;
        const int j=y*dy_/1000, v=y*dy_%1000;
        const int low=at(i,j)*(1000-u)+at(i+1,j)*u;
        const int high=at(i,j+1)*(1000-u)+at(i+1,j+1)*u;
        const int h=(low*(1000-v)+high*v)/1000000;
        return spec_.flags & percent ? h*100/256 : h;
    }
    void refresh_border(bool x_axis);
    void update_levels();
};

} // namespace civseed
