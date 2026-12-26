// Adapted from legengen/Civ6SeedLab-CPP (MIT), see THIRD_PARTY_NOTICES.md.
#include "ridge_work.hpp"
#include <algorithm>
#include <cstdlib>
#include <immintrin.h>

namespace civseed::detail {
namespace {
using Byte = std::uint8_t;

// A retried plate's x is already axial. Its column can reach 127+31.
// For either center-row parity the 128 entries cover dy=-64..63.
struct Geometry {
    static constexpr int index(int column, int parity, int dy) {
        return ((column+158)*2+parity)*128 + dy+64;
    }
    Byte distance[286*2*128], direction[286*2*128];
    Byte ratio[256][256]{};

    Geometry() {
        for (int col=-158;col<=127;++col) for (int parity=0;parity<2;++parity)
            for (int dy=-64;dy<64;++dy) {
                const int dx=col-((dy+parity)>>1);
                const int i=index(col,parity,dy);
                distance[i]=Byte(std::max({std::abs(dx),std::abs(dy),std::abs(dx+dy)}));
                direction[i]=Byte(1+ridge_direction(dx,dy));
            }
        for (int hi=1;hi<256;++hi) for (int lo=1;lo<=hi;++lo)
            ratio[hi][lo]=Byte(255*lo/hi);
    }
};
} // namespace

void ridge_avx2(Byte* data, int nx, int ny, RidgeSpec spec,
                std::span<const Plate> plates, std::uint32_t state) {
    static const Geometry table;
    struct Center {
        __m256i adjustment;
        int base;
    };
    Center centers[max_plates];
    const int count=int(plates.size());
    for (int i=0;i<count;++i) {
        const Plate& p=plates[i];
        centers[i].base=Geometry::index(-p.x-p.y/2,p.y&1,-p.y);
        // Shift by 8 so that bias and strength cannot underflow. Index 0
        // means coincident points and has no directional correction.
        alignas(16) Byte offsets[16];
        std::fill_n(offsets,16,Byte(8+p.bias));
        offsets[1+p.direction]+=p.strength;
        offsets[1+(p.direction+3)%6]-=p.strength;
        centers[i].adjustment=_mm256_broadcastsi128_si256(
            _mm_load_si128(reinterpret_cast<const __m128i*>(offsets)));
    }

    // The initial landmass field uses unperturbed distances. There are no
    // noise draws, no directional bias and a plate center may have distance 0.
    if (!spec.flags) {
        const unsigned weight=spec.ridge_weight+spec.field_weight;
        const unsigned reciprocal=(65536+weight-1)/weight;
        for (int x=0;x<nx;++x) for (int y=0;y<ny;y+=32) {
            auto lo=_mm256_set1_epi8(-1), hi=lo;
            for (int k=0;k<count;++k) {
                auto pos=table.distance+centers[k].base+x*256+y;
                auto d=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(pos));
                hi=_mm256_min_epu8(hi,_mm256_max_epu8(lo,d));
                lo=_mm256_min_epu8(lo,d);
            }
            alignas(32) Byte first[32], second[32];
            _mm256_store_si256(reinterpret_cast<__m256i*>(first),lo);
            _mm256_store_si256(reinterpret_cast<__m256i*>(second),hi);
            Byte* out=data+x*(ny+1)+y;
            for (int i=0;i<32;++i) {
                int ridge=table.ratio[second[i]][first[i]];
                out[i]=Byte(((ridge*spec.ridge_weight+out[i]*spec.field_weight)*reciprocal)>>16);
            }
        }
        return;
    }

    // Pack instructions work independently in each 128-bit half. Arrange
    // the initial states so the packed noise bytes are in column order.
    const auto next_cell=Jump::after(count);
    alignas(32) std::uint32_t initial[4][8];
    for (int lane=0;lane<32;++lane) {
        initial[(lane/4)%4][(lane/16)*4+lane%4]=state;
        state=next_cell(state);
    }
    __m256i states[4];
    for (int i=0;i<4;++i)
        states[i]=_mm256_load_si256(reinterpret_cast<const __m256i*>(initial[i]));
    constexpr auto step=Jump::after(1);
    const auto skip=Jump::after(31*count);
    const auto three=_mm256_set1_epi16(3);
    const auto nine=_mm256_set1_epi8(9);
    const unsigned weight=spec.ridge_weight+spec.field_weight;
    // For weight <= 16 and a numerator <= 255*weight, rounding this
    // reciprocal up adds less than 1/weight, preserving integer division.
    const unsigned reciprocal=(65536+weight-1)/weight;
    for (int x=0;x<nx;++x) for (int y=0;y<ny;y+=32) {
        auto lo=_mm256_set1_epi8(-1), hi=lo;
        for (int k=0;k<count;++k) {
            for (auto& v:states)
                v=_mm256_add_epi32(_mm256_mullo_epi32(v,_mm256_set1_epi32(step.mul)),
                                   _mm256_set1_epi32(step.add));
            auto a=_mm256_packus_epi32(_mm256_srli_epi32(states[0],16),_mm256_srli_epi32(states[1],16));
            auto b=_mm256_packus_epi32(_mm256_srli_epi32(states[2],16),_mm256_srli_epi32(states[3],16));
            auto noise=_mm256_packus_epi16(_mm256_mulhi_epu16(a,three),_mm256_mulhi_epu16(b,three));
            const int pos=centers[k].base+x*256+y;
            auto dir=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(table.direction+pos));
            auto dist=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(table.distance+pos));
            auto d=_mm256_add_epi8(_mm256_add_epi8(dist,noise),_mm256_shuffle_epi8(centers[k].adjustment,dir));
            hi=_mm256_min_epu8(hi,_mm256_max_epu8(lo,d));
            lo=_mm256_min_epu8(lo,d);
        }
        // Each lane consumed one cell. Skip the other 31 in its block.
        for (auto& v:states)
            v=_mm256_add_epi32(_mm256_mullo_epi32(v,_mm256_set1_epi32(skip.mul)),
                               _mm256_set1_epi32(skip.add));
        alignas(32) Byte first[32], second[32];
        _mm256_store_si256(reinterpret_cast<__m256i*>(first),_mm256_max_epu8(lo,nine));
        _mm256_store_si256(reinterpret_cast<__m256i*>(second),_mm256_max_epu8(hi,nine));
        Byte* out=data+x*(ny+1)+y; // leave the interpolation border untouched
        for (int i=0;i<32;++i) {
            const int ridge=table.ratio[second[i]-8][first[i]-8];
            out[i]=Byte(((ridge*spec.ridge_weight+out[i]*spec.field_weight)*reciprocal)>>16);
        }
    }
}
} // namespace civseed::detail
