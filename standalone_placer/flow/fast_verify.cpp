#include <algorithm>
#include <cstdint>
#include <vector>

using I = int64_t;
struct Rect { I lo, hi; };

extern "C" int verify_placement(
    I n, I rows, I nets, I blocks, const I* coords,
    const I* rx, const I* ry, const I* rh, const I* sitew, const I* sites,
    const I* row_type, const I* row_o, const I* cw, const I* ch,
    const I* cell_type, const I* sym, const I* movable, const I* fixed_row, const I* fixed_o,
    const I* xy, const I* core, const I* obstacles, const I* pad,
    const I* ptr, const I* pins, const double* dx, const double* dy, const double* weights, const double* terminal_xy,
    double* score) {
    std::vector<std::vector<Rect>> used(rows);
    std::vector<I> x(n), y(n), o(n);
    for (I i=0;i<n;++i) {
        const int m=movable[i];
        const I row=m ? coords[3*i] : fixed_row[i];
        if (row<0 || row>=rows) return 1;
        const I s=m ? coords[3*i+1] : (xy[2*i]-rx[row])/sitew[row];
        o[i]=m ? coords[3*i+2] : fixed_o[i];
        const I orientation=o[i];
        if (orientation<0 || orientation>3 || (orientation&1)!=row_o[row]
            || ((orientation&1) && !(sym[i]&1)) || ((orientation&2) && !(sym[i]&2))) return 2;
        if (s<0 || s>=sites[row] || cw[i]%sitew[row] || ch[i]!=rh[row] || cell_type[i]!=row_type[row]) return 1;
        if (s<pad[0] || cw[i]/sitew[row]+pad[1]>sites[row]-s) return 1;
        x[i]=rx[row]+s*sitew[row]; y[i]=ry[row];
        const I l=x[i]-pad[0]*sitew[row], h=x[i]+cw[i]+pad[1]*sitew[row];
        if (l<core[0] || y[i]<core[1] || h>core[2] || y[i]+ch[i]>core[3]) return 3;
        for (I j=0;j<blocks;++j)
            if (l<obstacles[4*j+2] && h>obstacles[4*j] && y[i]<obstacles[4*j+3]
                && y[i]+ch[i]>obstacles[4*j+1]) return 4;
        used[row].push_back({l,h});
    }
    // The normalized format rejects geometrically overlapping row fragments.
    for (auto& intervals : used) {
        std::sort(intervals.begin(),intervals.end(),[](Rect a,Rect b){return a.lo<b.lo;});
        for (size_t j=1;j<intervals.size();++j)
            if (intervals[j-1].hi>intervals[j].lo) return 5;
    }
    double total=0;
    for (I net=0;net<nets;++net) {
        double lx=0,ly=0,hx=0,hy=0;
        for (I p=ptr[net];p<ptr[net+1];++p) {
            const I c=pins[p];
            double px,py;
            if (c<n) {
                px=x[c]+((o[c]&2) ? cw[c]-dx[p] : dx[p]);
                py=y[c]+((o[c]&1) ? ch[c]-dy[p] : dy[p]);
            } else {
                px=terminal_xy[2*(c-n)]; py=terminal_xy[2*(c-n)+1];
            }
            if (p==ptr[net]) { lx=hx=px; ly=hy=py; }
            else { lx=std::min(lx,px); ly=std::min(ly,py); hx=std::max(hx,px); hy=std::max(hy,py); }
        }
        total+=(hx-lx+hy-ly)*weights[net];
    }
    *score=total;
    return 0;
}
