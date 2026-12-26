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
} // namespace civseed::detail
