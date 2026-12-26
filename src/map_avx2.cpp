#include "map_avx2.hpp"
#include "ridge_work.hpp"
#include <bit>
#include <immintrin.h>

namespace civseed::detail {
namespace {
// Each lane holds the end (exclusive) of one group of remaining entries.
// Remove the given rank, update all later ends and return its local rank.
int take(__m256i& ends,int& rank) {
    auto after=_mm256_cmpgt_epi16(ends,_mm256_set1_epi16(short(rank)));
    int group=std::countr_zero(unsigned(_mm256_movemask_epi8(after)))/2;
    ends=_mm256_add_epi16(ends,after);
    alignas(32) short bounds[16];
    _mm256_store_si256(reinterpret_cast<__m256i*>(bounds),ends);
    if (group) rank-=bounds[group-1];
    return group;
}
} // namespace

void shuffle_avx2(Random& rng,Grid& indices) {
    // Two levels of 16 groups select a block of 16. Within each block
    // shuffle just the original byte offsets. Unused tail slots are never
    // sampled because each draw is bounded by the actual remaining size.
    const auto identity=_mm_setr_epi8(0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15);
    const auto init=_mm256_setr_epi16(16,32,48,64,80,96,112,128,144,160,176,192,208,224,240,256);
    struct Page {
        __m256i ends, groups[16];
        __m128i blocks[256];
        int left;
    };
    Page pages[2];
    int n=int(indices.size());
    for (int k=0;k*4096<n;++k) {
        auto& p=pages[k];
        p.left=4096;
        p.ends=_mm256_slli_epi16(init,4);
        for (auto& g:p.groups) g=init;
        for (auto& b:p.blocks) b=identity;
    }
    const Grid pool=indices;
    for (int& dst:indices) {
        int pos=rng.get(n--,"Shuffling table entry - Lua");
        int page=pos>=pages[0].left;
        if (page) pos-=pages[0].left;
        auto& p=pages[page];
        --p.left;
        int group=take(p.ends,pos);
        int block=16*group+take(p.groups[group],pos);
        auto& offsets=p.blocks[block];
        auto selected=_mm_set1_epi8(char(pos));
        int slot=_mm_cvtsi128_si32(_mm_shuffle_epi8(offsets,selected))&255;
        dst=pool[4096*page+16*block+slot];
        auto keep=_mm_cmpgt_epi8(selected,identity);
        auto next=_mm_add_epi8(identity,_mm_andnot_si128(keep,_mm_set1_epi8(1)));
        offsets=_mm_shuffle_epi8(offsets,next);
    }
}

// In the last refinement, even columns interpolate only odd rows. Odd
// columns alternate a two-corner and a four-corner average. Both depend
// exclusively on even/even samples, including the refreshed outer border.
void refine_avx2(unsigned char* data,int ex,int ey,int ny,int span,unsigned draws,std::uint32_t state) {
    // At most (128*64*3/4 + 64 + 32) draws for the dispatched field sizes.
    alignas(32) short noise[6240];
    alignas(32) std::uint32_t first[8];
    for (auto& v:first) v=state=Jump::after(1)(state);
    auto a=_mm256_load_si256(reinterpret_cast<const __m256i*>(first));
    auto advance=[](__m256i s) {
        constexpr auto step=Jump::after(8);
        return _mm256_add_epi32(_mm256_mullo_epi32(s,_mm256_set1_epi32(step.mul)),_mm256_set1_epi32(step.add));
    };
    for (unsigned i=0;i<draws;i+=16) {
        auto b=advance(a);
        auto u=_mm256_packus_epi32(_mm256_srli_epi32(a,16),_mm256_srli_epi32(b,16));
        u=_mm256_permute4x64_epi64(u,0xd8);
        auto v=_mm256_sub_epi16(_mm256_mulhi_epu16(u,_mm256_set1_epi16(short(span))),_mm256_set1_epi16(short(span/2)));
        _mm256_store_si256(reinterpret_cast<__m256i*>(noise+i),v);
        a=advance(b);
    }
    const short* next=noise;
    auto perturb=[&](__m256i values) {
        auto n=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(next));
        next+=16;
        return _mm256_add_epi16(values,n);
    };
    auto load=[](const unsigned char* p) {
        return _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p));
    };
    const int pitch=ny+1;
    auto mask=_mm256_set1_epi16(255);
    for (int x=0;x<ex;++x) {
        auto col=data+x*pitch;
        for (int y=0;y<ny;y+=32) {
            auto p=col+y;
            __m256i output;
            if (!(x&1)) {
                auto lo=_mm256_and_si256(load(p),mask);
                auto hi=_mm256_srli_epi16(load(p+1),8);
                auto value=perturb(_mm256_srli_epi16(_mm256_add_epi16(lo,hi),1));
                value=_mm256_max_epi16(_mm256_setzero_si256(),_mm256_min_epi16(mask,value));
                output=_mm256_or_si256(lo,_mm256_slli_epi16(value,8));
            } else {
                auto lo=_mm256_add_epi16(_mm256_and_si256(load(p-pitch),mask),
                                         _mm256_and_si256(load(p+pitch),mask));
                auto hi=_mm256_add_epi16(_mm256_srli_epi16(load(p-pitch+1),8),
                                         _mm256_srli_epi16(load(p+pitch+1),8));
                auto even=_mm256_srli_epi16(lo,1);
                auto odd=_mm256_srli_epi16(_mm256_add_epi16(lo,hi),2);
                auto u=_mm256_unpacklo_epi16(even,odd), v=_mm256_unpackhi_epi16(even,odd);
                auto left=perturb(_mm256_permute2x128_si256(u,v,0x20));
                auto right=perturb(_mm256_permute2x128_si256(u,v,0x31));
                output=_mm256_permute4x64_epi64(_mm256_packus_epi16(left,right),0xd8);
            }
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(p),output);
        }
        if ((x&1) && ey>ny) {
            int average=(col[ny-pitch]+col[ny+pitch])/2;
            col[ny]=static_cast<unsigned char>(std::clamp(average+*next++,0,255));
        }
    }
}

void borders_avx2(const unsigned char* padded,unsigned char* out,int width,int height) {
    int pitch=width+8;
    int offsets[2][36];
    for (int parity=0;parity<2;++parity) {
        int k=0;
        for (int d=1;d<=3;++d) for (int r=-d;r<=d;++r) for (int q=-d;q<=d;++q)
            if (HexGrid::norm(q,r)==d) offsets[parity][k++]=r*pitch+q+(parity+4+r)/2-2;
    }
    // Width is at least 44. Overlap the last full vector with its predecessor
    // so that neither the load nor the result crosses a row boundary.
    for (int y=0;y<height;++y) for (int x=0;x<width;x+=32) {
        x=std::min(x,width-32);
        auto row=padded+(y+4)*pitch+4+x;
        auto load=[&](int off) {
            return _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row+off));
        };
        auto center=load(0), valid=_mm256_cmpgt_epi8(center,_mm256_set1_epi8(1));
        auto result=_mm256_set1_epi8(4);
        int k=0;
        for (int d=1;d<=3;++d) {
            auto different=_mm256_setzero_si256();
            for (;k<3*d*(d+1);++k) {
                auto other=load(offsets[y&1][k]);
                different=_mm256_or_si256(different,_mm256_andnot_si256(_mm256_cmpeq_epi8(other,center),other));
            }
            auto match=_mm256_cmpgt_epi8(different,_mm256_setzero_si256());
            result=_mm256_blendv_epi8(result,_mm256_set1_epi8(char(d)),_mm256_and_si256(valid,match));
            valid=_mm256_andnot_si256(match,valid);
        }
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(out+y*width+x),result);
    }
}
} // namespace civseed::detail
