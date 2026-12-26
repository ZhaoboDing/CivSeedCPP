#pragma once
#include <algorithm>
#include <vector>

namespace civseed {
// table.sort comparison order, including the equal-key swaps observed in HKS.
template<class T, class Less>
// Disjoint partitions past the requested prefix cannot change a tie in it.
// Still perform the original swaps in every partition touching the prefix.
void table_sort(std::vector<T>& a, Less less, int prefix = -1) {
    if (prefix<0) prefix=static_cast<int>(a.size());
    auto partition = [&](auto&& self, int l, int r) -> void {
        while (l < r && l < prefix) {
            if (less(a[r],a[l])) std::swap(a[l],a[r]);
            if (r-l == 1) return;
            const int m = (l+r)/2;
            if (!less(a[l],a[m])) std::swap(a[l],a[m]);
            else if (!less(a[m],a[r])) std::swap(a[m],a[r]);
            if (r-l == 2) return;
            const T pivot = a[m];
            int i = l+1, j = r-1;
            while (i <= j) {
                while (less(a[i],pivot)) ++i;
                while (less(pivot,a[j])) --j;
                if (i > j) break;
                if (i < j) std::swap(a[i],a[j]);
                ++i;
                --j;
            }
            if (j-l < r-i) {
                self(self,l,j);
                l = i;
            } else {
                self(self,i,r);
                r = j;
            }
        }
    };
    partition(partition,0,static_cast<int>(a.size())-1);
}

// Region and ocean-start candidates use native introsort. Equal scores
// retain the partition order after the final insertion pass.
template<class T, class Before>
void native_sort(std::vector<T>& a, Before before) {
    auto sort_range = [&](auto&& self, int lo, int hi, int depth) -> void {
        if (hi-lo<=28) return;
        if (!depth) {
            std::make_heap(a.begin()+lo,a.begin()+hi,before);
            std::sort_heap(a.begin()+lo,a.begin()+hi,before);
            return;
        }
        T x=a[lo], y=a[(lo+hi)/2], z=a[hi-1];
        if (before(y,x)) std::swap(x,y);
        if (before(z,y)) y=before(z,x) ? x : z;
        int l=lo, r=hi-1;
        for (;;) {
            while (before(a[l],y)) ++l;
            while (before(y,a[r])) --r;
            if (l>=r) break;
            std::swap(a[l++],a[r--]);
        }
        self(self,lo,l,depth-1);
        self(self,l,hi,depth-1);
    };
    int depth=0;
    for (auto n=a.size();n>1;n/=2) depth+=2;
    sort_range(sort_range,0,int(a.size()),depth);
    for (std::size_t i=1;i<a.size();++i) {
        auto item=a[i];
        auto j=i;
        while (j && before(item,a[j-1])) { a[j]=a[j-1]; --j; }
        a[j]=item;
    }
}

struct Ranked {
    int index;
    double score;
};
inline void highest_first(std::vector<Ranked>& rows, int prefix = -1) {
    table_sort(rows,[](auto a, auto b) {return a.score > b.score;},prefix);
}
} // namespace civseed
