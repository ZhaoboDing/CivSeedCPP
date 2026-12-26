#pragma once
#include "civseed/world.hpp"

namespace civseed::detail {
#ifdef CIVSEED_HAS_AVX2
bool avx2_available();
void shuffle_avx2(Random& rng, Grid& indices);
void refine_avx2(unsigned char* data,int ex,int ey,int ny,int span,unsigned draws,std::uint32_t state);
void borders_avx2(const unsigned char* padded, unsigned char* out, int width, int height);
#endif
} // namespace civseed::detail
