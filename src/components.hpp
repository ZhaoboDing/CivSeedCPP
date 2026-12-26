#pragma once
#include "civseed/world.hpp"

namespace civseed::detail {
// Union horizontal runs instead of visiting six links per cell. A root
// always belongs to the earliest run, preserving row-major area IDs.
class Components {
    struct Run { int first, end, root, size; };
    std::vector<Run> runs;
    int root(int a) {
        while (runs[a].root!=a) {
            runs[a].root=runs[runs[a].root].root;
            a=runs[a].root;
        }
        return a;
    }
    void join(int a, int b) {
        a=root(a);
        b=root(b);
        if (a==b) return;
        if (a>b) std::swap(a,b);
        runs[b].root=a;
        runs[a].size+=runs[b].size;
    }
public:
    template<class Cells>
    void build(const HexGrid& grid, const Cells& kind) {
        runs.clear();
        const int width=grid.W;
        // Record the ends before linking runs. The conditional increment
        // avoids a data-dependent loop exit for every change of terrain.
        Grid ends(grid.N);
        int count=0;
        for (int y=0;y<grid.H;++y) {
            int end=(y+1)*width;
            for (int i=end-width+1;i<end;++i) {
                ends[count]=i;
                count+=kind[i]!=kind[i-1];
            }
            ends[count++]=end;
        }
        runs.reserve(count);
        int previous=0;
        for (int y=0;y<grid.H;++y) {
            int row=int(runs.size()), above=previous;
            const int begin=y*width, end=begin+width;
            for (int i=begin;i<end;) {
                int k=int(runs.size()), j=ends[k];
                runs.push_back({i,j,k,j-i});
                if (y) {
                    // Previous row overlaps [x-1,x] for even y and [x,x+1] for odd y.
                    int left=i-width-1+(y&1), right=j-width+(y&1);
                    while (runs[above].end<=left) ++above;
                    for (int t=above;t<row && runs[t].first<right;++t)
                        if (kind[runs[t].first]==kind[i]) join(k,t);
                }
                i=j;
            }
            if (grid.wraps) {
                int last=int(runs.size())-1;
                if (row!=last && kind[begin]==kind[end-1]) join(row,last);
                if (y) {
                    int a=(y&1) ? last : row, b=(y&1) ? previous : row-1;
                    if (kind[runs[a].first]==kind[runs[b].first]) join(a,b);
                }
            }
            previous=row;
        }
        // Parents precede their children, so one forward pass flattens the forest.
        for (auto& r:runs) r.root=runs[r.root].root;
    }

    void visit(auto process) const {
        for (const auto& r:runs) {
            const auto& group=runs[r.root];
            process(r.first,r.end,group.first,group.size);
        }
    }
    int largest_land(const World& w) const {
        int largest=0;
        for (const auto& r:runs)
            if (r.size>largest && !w.water(r.first)) largest=r.size;
        return largest;
    }
    void water_sizes(World& w) const {
        visit([&](int i,int end,int,int size) {
            std::fill(w.water_size.data()+i,w.water_size.data()+end,w.water(i) ? size : 0);
        });
    }
    void assign_areas(World& w, bool update_water) const;
};
} // namespace civseed::detail
