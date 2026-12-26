#pragma once
#include <algorithm>
#include <vector>

namespace civseed {
// table.sort comparison order, including the equal-key swaps observed in HKS.
template<class T, class Less>
void table_sort(std::vector<T>& a, Less less) {
    auto partition = [&](auto&& self, int l, int r) -> void {
        while (l < r) {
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

struct Ranked {
    int index;
    double score;
};
inline void highest_first(std::vector<Ranked>& rows) {
    table_sort(rows,[](auto a, auto b) {return a.score > b.score;});
}
} // namespace civseed
