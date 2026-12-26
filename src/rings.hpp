#pragma once
#include "civseed/world.hpp"

namespace civseed::detail {
// Consecutive rings 1..4. The sentinel N addresses a neutral entry in
// temporary masks even on clipped and non-wrapping maps.
using Rings = std::vector<std::array<std::uint16_t,60>>;
constexpr int disk_end(int radius) { return 3*radius*(radius+1); }
const Rings& rings(const World& w);
std::vector<unsigned char> borders(const World& w);
std::vector<unsigned char> banks(const World& w);

// Combine per-cell flags with the union of the six neighboring flags.
// Keep the high nibble for the cell itself and replace the low nibble.
// Padding makes both diagonals contiguous, including at a horizontal seam.
inline void neighbor_flags(const HexGrid& grid, std::vector<unsigned char>& flags) {
    const int width=grid.W, pitch=width+2;
    std::vector<unsigned char> rows(pitch*(grid.H+2));
    for (int y=0;y<grid.H;++y) {
        auto row=rows.data()+(y+1)*pitch+1;
        std::copy_n(flags.data()+y*width,width,row);
        if (grid.wraps) {
            row[-1]=row[width-1];
            row[width]=row[0];
        }
    }
    for (int y=0;y<grid.H;++y) {
        auto row=rows.data()+(y+1)*pitch+1;
        auto above=row-pitch-1+(y&1);
        auto below=row+pitch-1+(y&1);
        auto out=flags.data()+y*width;
        for (int x=0;x<width;++x) {
            int adj=row[x-1]|row[x+1]|above[x]|above[x+1]|below[x]|below[x+1];
            out[x]=(row[x]&0xf0)|(adj&0x0f);
        }
    }
}
} // namespace civseed::detail
