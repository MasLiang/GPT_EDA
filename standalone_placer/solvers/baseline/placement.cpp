#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <numeric>
#include <random>
#include <set>
#include <stdexcept>
#include <tuple>
#include <vector>

using I = int64_t;
using Range = std::pair<I, I>;
constexpr I INFTY = std::numeric_limits<I>::max() / 8;
double now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
I floorDiv(I a, I b) {
    I q = a / b;
    return q - (a % b < 0);
}
I ceilDiv(I a, I b) { return -floorDiv(-a, b); }

template<class T> std::vector<T> readVector() {
    uint64_t n = 0;
    if (!std::cin.read(reinterpret_cast<char*>(&n), sizeof(n)))
        throw std::runtime_error("missing input field");
    std::vector<T> data(n);
    if (n && !std::cin.read(reinterpret_cast<char*>(data.data()), n * sizeof(T)))
        throw std::runtime_error("truncated input field");
    return data;
}

struct Point { double x = 0, y = 0; };
struct Rect { I x0, y0, x1, y1; };
struct Row {
    I x, y, h, p, end, type, orient;
    int slab;
};
struct Cell {
    I w, h, type, symmetry;
    bool movable;
    I initialRow, initialOrient, x, y;
    int group = -1;
};
struct Placement { I row = -1, site = -1, orient = -1; };
struct Model {
    Rect bounds;
    std::vector<Row> rows;
    std::vector<Cell> cells;
    std::vector<Rect> blocked;
    std::vector<Point> terminals, offsets;
    std::vector<I> ptr, pins;
    std::vector<double> weight;
    std::vector<int> movable;
    I padL, padR;

    Model() {
        auto die = readVector<I>(), core = readVector<I>();
        bounds = {std::max(die[0], core[0]), std::max(die[1], core[1]),
                  std::min(die[2], core[2]), std::min(die[3], core[3])};
        auto rx = readVector<I>(), ry = readVector<I>(), rh = readVector<I>();
        auto sw = readVector<I>(), rs = readVector<I>(), rt = readVector<I>(), ro = readVector<I>();
        rows.reserve(rx.size());
        for (size_t r = 0; r < rx.size(); ++r)
            rows.push_back({rx[r], ry[r], rh[r], sw[r], rx[r] + sw[r] * rs[r], rt[r], ro[r], -1});
        auto cw = readVector<I>(), ch = readVector<I>(), ct = readVector<I>(), sy = readVector<I>();
        auto mv = readVector<I>(), xy = readVector<I>(), ir = readVector<I>(), io = readVector<I>();
        cells.reserve(cw.size());
        for (size_t i = 0; i < cw.size(); ++i) {
            cells.push_back({cw[i], ch[i], ct[i], sy[i], bool(mv[i]), ir[i], io[i], xy[2*i], xy[2*i+1]});
            if (mv[i]) movable.push_back(i);
            else blocked.push_back({xy[2*i], xy[2*i+1], xy[2*i]+cw[i], xy[2*i+1]+ch[i]});
        }
        ptr = readVector<I>();
        pins = readVector<I>();
        auto obstacles = readVector<I>(), pad = readVector<I>();
        for (size_t j = 0; j < obstacles.size(); j += 4)
            blocked.push_back({obstacles[j], obstacles[j+1], obstacles[j+2], obstacles[j+3]});
        padL = pad.empty() ? 0 : pad[0];
        padR = pad.size() < 2 ? 0 : pad[1];
        auto term = readVector<double>(), dx = readVector<double>(), dy = readVector<double>();
        weight = readVector<double>();
        terminals.reserve(term.size()/2);
        offsets.reserve(dx.size());
        for (size_t j = 0; j < term.size(); j += 2) terminals.push_back({term[j], term[j+1]});
        for (size_t j = 0; j < dx.size(); ++j) offsets.push_back({dx[j], dy[j]});
    }

    Point position(const Placement& p) const {
        const Row& r = rows[p.row];
        return {double(r.x + p.site * r.p), double(r.y)};
    }

    Point pinOffset(I k, I orientation) const {
        const Cell& c = cells[pins[k]];
        Point d = offsets[k];
        if (orientation & 2) d.x = c.w - d.x;
        if (orientation & 1) d.y = c.h - d.y;
        return d;
    }

    Point pinPosition(I k, const std::vector<Point>& xy, const std::vector<I>& orient) const {
        const I i = pins[k], n = cells.size();
        if (i >= n) return terminals[i-n];
        Point d = pinOffset(k, orient[i]);
        return {xy[i].x + d.x, xy[i].y + d.y};
    }
};

struct Free {
    std::map<I, I> intervals;
    std::multiset<I> lengths;

    void insert(I l, I r) {
        if (l >= r) return;
        intervals.emplace(l, r);
        lengths.insert(r-l);
    }
    auto erase(std::map<I, I>::iterator it) {
        lengths.erase(lengths.find(it->second-it->first));
        return intervals.erase(it);
    }
    void cut(I l, I r) {
        if (l >= r) return;
        auto it = intervals.upper_bound(l);
        if (it != intervals.begin()) --it;
        while (it != intervals.end() && it->first < r) {
            auto [a, b] = *it;
            if (b <= l) { ++it; continue; }
            it = erase(it);
            insert(a, l);
            if (b > r) { insert(r, b); break; }
        }
    }
    void release(I l, I r) {
        auto next = intervals.lower_bound(l);
        if (next != intervals.begin()) {
            auto prev = std::prev(next);
            if (prev->second == l) { l = prev->first; erase(prev); }
        }
        if (next != intervals.end() && next->first == r) {
            r = next->second;
            erase(next);
        }
        insert(l, r);
    }
    I largest() const { return lengths.empty() ? 0 : *lengths.rbegin(); }
    bool contains(I l, I r) const {
        auto it = intervals.upper_bound(l);
        return it != intervals.begin() && std::prev(it)->second >= r;
    }
    I containingLength(I x) const {
        auto it = intervals.upper_bound(x);
        return it == intervals.begin() ? 0 : std::prev(it)->second-std::prev(it)->first;
    }
    I right(I x, I span, I bound) const {
        if (largest() < span) return INFTY;
        auto it = intervals.upper_bound(x);
        if (it != intervals.begin()) --it;
        for (; it != intervals.end() && it->first <= bound; ++it) {
            I a = std::max(x, it->first);
            if (a <= bound && a + span <= it->second) return a;
        }
        return INFTY;
    }
    I left(I x, I span, I bound) const {
        if (largest() < span) return -INFTY;
        auto it = intervals.upper_bound(x);
        while (it != intervals.begin()) {
            --it;
            I a = std::min(x, it->second-span);
            if (a < bound) return -INFTY;
            if (a >= it->first) return a;
        }
        return -INFTY;
    }
};

std::vector<Range> mergeRanges(std::vector<Range> v) {
    std::sort(v.begin(), v.end());
    std::vector<Range> out;
    for (auto [l, r] : v) {
        if (l >= r) continue;
        if (!out.empty() && out.back().second >= l) out.back().second = std::max(out.back().second, r);
        else out.emplace_back(l, r);
    }
    return out;
}

std::vector<Range> intersect(const std::vector<Range>& a, const std::vector<Range>& b) {
    std::vector<Range> out;
    for (size_t i = 0, j = 0; i < a.size() && j < b.size();) {
        I l = std::max(a[i].first,b[j].first), r = std::min(a[i].second,b[j].second);
        if (l < r) out.emplace_back(l, r);
        if (a[i].second < b[j].second) ++i;
        else ++j;
    }
    return out;
}

struct Slot {
    int row, endSlab;
    std::vector<Range> segments;
};
struct Legalizer {
    Model& m;
    std::vector<I> edges;
    std::vector<Free> base, available;
    std::vector<std::vector<Slot>> groups;
    std::vector<unsigned> groupOrientations;
    std::vector<int> sortedRows;
    Legalizer(Model& model) : m(model) {
        for (const Row& r : m.rows) {
            edges.push_back(r.y);
            edges.push_back(r.y+r.h);
        }
        std::sort(edges.begin(), edges.end());
        edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
        if (edges.size() > 1) base.resize(edges.size()-1);
        std::vector<std::vector<Range>> support(base.size());
        sortedRows.resize(m.rows.size());
        std::iota(sortedRows.begin(), sortedRows.end(), 0);
        std::stable_sort(sortedRows.begin(), sortedRows.end(), [&](int a, int b) {
            return m.rows[a].y < m.rows[b].y;
        });
        for (Row& r : m.rows) {
            r.slab = slabAt(r.y);
            for (int j = r.slab; j < int(base.size()) && edges[j] < r.y+r.h; ++j)
                support[j].emplace_back(std::max(m.bounds.x0,r.x), std::min(m.bounds.x1,r.end));
        }
        for (size_t j = 0; j < base.size(); ++j)
            for (auto [l, r] : mergeRanges(std::move(support[j]))) base[j].insert(l,r);
        for (const Rect& b : m.blocked) {
            int j = std::max(0, int(std::upper_bound(edges.begin(), edges.end(), b.y0)-edges.begin())-1);
            for (; j < int(base.size()) && edges[j] < b.y1; ++j)
                if (edges[j+1] > b.y0) base[j].cut(b.x0,b.x1);
        }
        std::map<std::pair<I,I>, int> shape;
        for (int i : m.movable) {
            Cell& c = m.cells[i];
            auto [it, fresh] = shape.try_emplace({c.type,c.h}, groups.size());
            c.group = it->second;
            if (fresh) {
                groups.push_back(makeGroup(c.type,c.h));
                unsigned mask = 0;
                for (const Slot& slot : groups.back()) mask |= 1u << (m.rows[slot.row].orient&3);
                groupOrientations.push_back(mask);
            }
        }
    }

    int slabAt(I y) const {
        return std::lower_bound(edges.begin(),edges.end(),y)-edges.begin();
    }
    std::vector<Slot> makeGroup(I type, I height) const {
        std::vector<Slot> slots;
        for (int id : sortedRows) {
            const Row& r = m.rows[id];
            if (r.type != type || r.p <= 0 || r.h <= 0 || height < r.h ||
                r.y < m.bounds.y0 || r.y+height > m.bounds.y1) continue;
            int end = slabAt(r.y+height);
            if (end == int(edges.size()) || edges[end] != r.y+height) continue;
            std::vector<Range> segments{{std::max(r.x,m.bounds.x0),std::min(r.end,m.bounds.x1)}};
            for (I y = r.y+r.h; y < r.y+height && !segments.empty();) {
                auto first = std::lower_bound(sortedRows.begin(),sortedRows.end(),y,
                    [&](int a, I yy) { return m.rows[a].y < yy; });
                std::vector<Range> upper;
                I slice = 0;
                for (auto it = first; it != sortedRows.end() && m.rows[*it].y == y; ++it) {
                    const Row& u = m.rows[*it];
                    if (u.h != r.h || y+u.h > r.y+height || u.type != type ||
                        u.p != r.p || (u.x-r.x)%r.p != 0) continue;
                    slice = u.h;
                    upper.emplace_back(u.x,u.end);
                }
                if (!slice) { segments.clear(); break; }
                segments = intersect(segments,mergeRanges(std::move(upper)));
                y += slice;
            }
            if (!segments.empty() && segments.front().first < segments.front().second)
                slots.push_back({id,end,std::move(segments)});
        }
        return slots;
    }

    void reset() { available = base; }

    void change(int i, const Placement& p, bool put) {
        const Row& r = m.rows[p.row];
        const Cell& c = m.cells[i];
        I x = r.x + p.site*r.p;
        I lo = x-m.padL*r.p, hi = x+c.w+m.padR*r.p;
        for (int j = r.slab; j < int(edges.size())-1 && edges[j] < r.y+c.h; ++j) {
            if (put) available[j].cut(lo,hi);
            else available[j].release(lo,hi);
        }
    }

    Placement near(int i, const Slot& slot, double wantX, int side = 0) const {
        const Cell& c = m.cells[i];
        const Row& r = m.rows[slot.row];
        I span = c.w + (m.padL+m.padR)*r.p;
        for (int j = r.slab; j < slot.endSlab; ++j)
            if (available[j].largest() < span) return {};
        double desired = wantX-m.padL*r.p;
        I best = INFTY;
        double distance = std::numeric_limits<double>::infinity();
        for (auto [a, b] : slot.segments) {
            I low = r.x+ceilDiv(a-r.x,r.p)*r.p;
            I high = r.x+floorDiv(b-span-r.x,r.p)*r.p;
            if (high < low) continue;
            double target = std::clamp(desired, double(low), double(high));
            I down = r.x+floorDiv(I(std::floor(target))-r.x,r.p)*r.p;
            I up = r.x+ceilDiv(I(std::ceil(target))-r.x,r.p)*r.p;
            for (int direction : {-1,1}) {
                if (side && (direction != side || (side < 0 && desired < low) ||
                                                  (side > 0 && desired > high))) continue;
                I x = direction == 1 ? up : down;
                while (x >= low && x <= high && std::abs(double(x)-desired) < distance) {
                    I next = x;
                    for (int j = r.slab; j < slot.endSlab; ++j) {
                        if (direction == 1) next = std::max(next,available[j].right(x,span,high));
                        else next = std::min(next,available[j].left(x,span,low));
                    }
                    if (next == x) { best = x; distance = std::abs(double(x)-desired); break; }
                    if (next == INFTY || next == -INFTY) break;
                    x = r.x+(direction == 1 ? ceilDiv(next-r.x,r.p) : floorDiv(next-r.x,r.p))*r.p;
                }
            }
        }
        return best == INFTY ? Placement{} : Placement{slot.row,(best-r.x)/r.p+m.padL,r.orient};
    }

    const Slot* findSlot(int i, const Placement& p) const {
        const auto& slots = groups[m.cells[i].group];
        I y = m.rows[p.row].y;
        int s = around(slots,y);
        for (; s < int(slots.size()) && m.rows[slots[s].row].y == y; ++s)
            if (slots[s].row == p.row) return &slots[s];
        return nullptr;
    }

    bool fits(int i, const Slot& slot, const Placement& p) const {
        const Row& row = m.rows[slot.row];
        if (p.row != slot.row || p.orient != row.orient || p.site < m.padL ||
            p.site > (row.end-row.x)/row.p) return false;
        I l = row.x+(p.site-m.padL)*row.p;
        I r = row.x+p.site*row.p+m.cells[i].w+m.padR*row.p;
        auto seg = std::upper_bound(slot.segments.begin(),slot.segments.end(),l,
                                  [](I x, const Range& interval) { return x < interval.first; });
        if (seg == slot.segments.begin() || std::prev(seg)->second < r) return false;
        for (int s = row.slab; s < slot.endSlab; ++s)
            if (!available[s].contains(l,r)) return false;
        return true;
    }

    int around(const std::vector<Slot>& slots, double y) const {
        return std::lower_bound(slots.begin(),slots.end(),y,[&](const Slot& s, double yy) {
            return m.rows[s.row].y < yy;
        })-slots.begin();
    }

    bool pack(const std::vector<Point>& target, std::vector<Placement>& solution, int mode,
              double deadline, std::mt19937_64& rng) {
        reset();
        solution.assign(m.cells.size(),{});
        std::vector<int> order = m.movable;
        if (mode == 3) std::shuffle(order.begin(),order.end(),rng);
        std::vector<double> widthPriority;
        if (mode == 6) {
            widthPriority.resize(m.cells.size());
            std::uniform_real_distribution<double> jitter(0.82,1.18);
            for (int i : order) widthPriority[i] = m.cells[i].w*jitter(rng);
        }
        std::stable_sort(order.begin(),order.end(),[&](int a, int b) {
            const Cell& x = m.cells[a];
            const Cell& y = m.cells[b];
            if (x.h != y.h) return x.h > y.h;
            if (mode >= 4 && groups[x.group].size() != groups[y.group].size())
                return groups[x.group].size() < groups[y.group].size();
            if (mode == 6) return widthPriority[a] > widthPriority[b];
            if (mode != 3 && x.w != y.w) return x.w > y.w;
            if (mode == 1 || mode == 2) return target[a].x < target[b].x;
            return false;
        });
        std::vector<int> cursor(groups.size());
        std::vector<I> previous(groups.size(),-1);
        for (size_t k = 0; k < order.size(); ++k) {
            if ((k & 63) == 0 && now() >= deadline) return false;
            int i = order[k];
            const Cell& c = m.cells[i];
            const auto& slots = groups[c.group];
            Placement best;
            if (mode == 5 || mode == 6) {
                int& first = cursor[c.group];
                if (previous[c.group] != c.w) { first = 0; previous[c.group] = c.w; }
                I bestSlack = INFTY;
                int fits = 0;
                for (int j = first; j < int(slots.size()) && fits < 12; ++j) {
                    if ((j & 63) == 0 && now() >= deadline) return false;
                    Placement p = near(i,slots[j],m.bounds.x0);
                    if (p.row < 0) continue;
                    if (!fits) first = j;
                    ++fits;
                    const Row& r = m.rows[p.row];
                    I x = r.x+(p.site-m.padL)*r.p;
                    I slack = INFTY;
                    for (int s = r.slab; s < slots[j].endSlab; ++s)
                        slack = std::min(slack,available[s].containingLength(x));
                    slack -= c.w+(m.padL+m.padR)*r.p;
                    if (slack < bestSlack) { bestSlack = slack; best = p; }
                    if (bestSlack == 0) break;
                }
            } else if (mode == 0 || mode >= 3) {
                int& first = cursor[c.group];
                if (previous[c.group] != c.w) { first = 0; previous[c.group] = c.w; }
                for (int j = first; j < int(slots.size()); ++j) {
                    best = near(i,slots[j],m.bounds.x0);
                    if (best.row >= 0) { first = j; break; }
                    if ((j & 127) == 0 && now() >= deadline) return false;
                }
            } else {
                Point t = target[i];
                if (mode == 2) t.x = 0.82*t.x + 0.18*(m.bounds.x0+m.bounds.x1)/2.0;
                int hi = around(slots,t.y), lo = hi-1;
                double cost = std::numeric_limits<double>::infinity();
                for (int checks = 0; lo >= 0 || hi < int(slots.size()); ++checks) {
                    double dl = lo < 0 ? INFINITY : std::abs(m.rows[slots[lo].row].y-t.y);
                    double dh = hi >= int(slots.size()) ? INFINITY : std::abs(m.rows[slots[hi].row].y-t.y);
                    double dy = std::min(dl,dh);
                    if (1.15*dy >= cost || (best.row >= 0 && checks >= 24)) break;
                    int j = dl <= dh ? lo-- : hi++;
                    Placement p = near(i,slots[j],t.x);
                    if (p.row >= 0) {
                        double value = std::abs(m.position(p).x-t.x)+1.15*dy;
                        if (value < cost) { cost = value; best = p; }
                    }
                    if ((checks & 127) == 127 && now() >= deadline) return false;
                }
            }
            if (best.row < 0) return false;
            solution[i] = best;
            change(i,best,true);
        }
        return true;
    }
};

using Complex = std::complex<double>;
struct FFT {
    int n;
    std::vector<int> reverse;
    std::vector<Complex> root;
    explicit FFT(int size) : n(size), reverse(n), root(n/2) {
        for (int i = 1; i < n; ++i) reverse[i] = reverse[i/2]/2 + (i%2)*(n/2);
        for (int i = 0; i < n/2; ++i) root[i] = std::polar(1.0, -2*std::acos(-1.0)*i/n);
    }
    void run(Complex* a, bool inverse) const {
        for (int i = 0; i < n; ++i) if (i < reverse[i]) std::swap(a[i],a[reverse[i]]);
        for (int length = 2; length <= n; length *= 2) {
            const int half = length/2, step = n/length;
            for (int i = 0; i < n; i += length) {
                for (int j = 0; j < half; ++j) {
                    Complex factor = root[j*step];
                    Complex v = a[i+j+half] * (inverse ? std::conj(factor) : factor);
                    Complex u = a[i+j];
                    a[i+j] = u+v;
                    a[i+j+half] = u-v;
                }
            }
        }
    }
};

struct Grid {
    const Model& m;
    int nx, ny;
    double bx, by, utilization, rho;
    std::vector<double> mass, capacity, inverseEigen;
    std::vector<Point> field;
    std::vector<Complex> spectrum, column;
    FFT fx, fy;

    static int bins(double count) {
        int n = 8;
        while (n < count && n < 128) n *= 2;
        return n;
    }

    Grid(const Model& model, const Legalizer& legal, double width, double height, double area,
         int countX, int countY)
      : m(model), nx(countX), ny(countY),
        bx(width/nx), by(height/ny), utilization(0), rho(0), mass(nx*ny), capacity(nx*ny),
        inverseEigen(4*nx*ny), field(nx*ny), spectrum(4*nx*ny), column(2*ny), fx(2*nx), fy(2*ny) {
        for (size_t j = 0; j < legal.base.size(); ++j) {
            I y0 = std::max(m.bounds.y0,legal.edges[j]);
            I y1 = std::min(m.bounds.y1,legal.edges[j+1]);
            if (y0 >= y1) continue;
            for (auto [x0,x1] : legal.base[j].intervals) {
                int ix0 = std::clamp(int((x0-m.bounds.x0)/bx),0,nx-1);
                int ix1 = std::clamp(int((x1-m.bounds.x0)/bx),0,nx-1);
                int iy0 = std::clamp(int((y0-m.bounds.y0)/by),0,ny-1);
                int iy1 = std::clamp(int((y1-m.bounds.y0)/by),0,ny-1);
                for (int y = iy0; y <= iy1; ++y) {
                    double h = std::max(0.0,std::min(double(y1),m.bounds.y0+(y+1)*by)
                                          -std::max(double(y0),m.bounds.y0+y*by));
                    for (int x = ix0; x <= ix1; ++x) {
                        double w = std::max(0.0,std::min(double(x1),m.bounds.x0+(x+1)*bx)
                                              -std::max(double(x0),m.bounds.x0+x*bx));
                        capacity[x+y*nx] += (w/bx)*(h/by);
                    }
                }
            }
        }
        double supply = std::accumulate(capacity.begin(),capacity.end(),0.0);
        utilization = std::clamp(area/(bx*by*std::max(1e-9,supply)),0.0,1.0);
        rho = std::clamp(utilization*1.12,0.58,0.96);
        double pi = std::acos(-1.0);
        for (int y = 0; y < 2*ny; ++y) for (int x = 0; x < 2*nx; ++x) {
            double ax = std::sin(pi*x/(2*nx)), ay = std::sin(pi*y/(2*ny));
            if (x || y) inverseEigen[x+2*nx*y] = 1.0/(4*(ax*ax*by/bx+ay*ay*bx/by));
        }
    }
    template<class F> void stencil(Point p, F f) const {
        double x = std::clamp((p.x-m.bounds.x0)/bx-0.5,0.0,double(nx-1));
        double y = std::clamp((p.y-m.bounds.y0)/by-0.5,0.0,double(ny-1));
        int i = std::min(int(x),nx-2), j = std::min(int(y),ny-2);
        double a = x-i, b = y-j;
        int k = j*nx+i;
        f(k,(1-a)*(1-b)); f(k+1,a*(1-b)); f(k+nx,(1-a)*b); f(k+nx+1,a*b);
    }
    void transform(bool inverse) {
        for (int y = 0; y < 2*ny; ++y) fx.run(spectrum.data()+y*2*nx,inverse);
        for (int x = 0; x < 2*nx; ++x) {
            for (int y = 0; y < 2*ny; ++y) column[y] = spectrum[x+y*2*nx];
            fy.run(column.data(),inverse);
            for (int y = 0; y < 2*ny; ++y) spectrum[x+y*2*nx] = column[y];
        }
    }
    double update(const std::vector<Point>& xy, const std::vector<double>& area) {
        std::fill(mass.begin(),mass.end(),0.0);
        for (int i : m.movable) {
            const Cell& c = m.cells[i];
            Point center{xy[i].x+c.w*0.5,xy[i].y+c.h*0.5};
            if (c.w <= bx && c.h <= by) {
                stencil(center,[&](int j, double w) { mass[j] += w*area[i]; });
            } else {
                int sx = std::clamp(int(std::ceil(c.w/bx)),1,4), sy = std::clamp(int(std::ceil(c.h/by)),1,4);
                const double part = area[i]/(sx*sy);
                for (int y = 0; y < sy; ++y) for (int x = 0; x < sx; ++x) {
                    Point p{xy[i].x+(x+0.5)*c.w/sx,xy[i].y+(y+0.5)*c.h/sy};
                    stencil(p,[&](int j, double w) { mass[j] += w*part; });
                }
            }
        }
        double excess = 0, total = 0;
        for (size_t j = 0; j < mass.size(); ++j) {
            total += mass[j];
            mass[j] -= rho*capacity[j];
            excess += std::max(0.0,mass[j]);
            mass[j] = std::max(-0.10*capacity[j],mass[j]);
        }
        for (int y = 0; y < 2*ny; ++y) for (int x = 0; x < 2*nx; ++x) {
            int a = std::min(x,2*nx-1-x), b = std::min(y,2*ny-1-y);
            spectrum[x+2*nx*y] = mass[a+nx*b];
        }
        transform(false);
        for (size_t k = 0; k < spectrum.size(); ++k) spectrum[k] *= inverseEigen[k];
        transform(true);
        auto phi = [&](int x, int y) {
            return spectrum[std::clamp(x,0,nx-1)+2*nx*std::clamp(y,0,ny-1)].real()/(4*nx*ny);
        };
        for (int y = 0; y < ny; ++y) for (int x = 0; x < nx; ++x)
            field[x+nx*y] = {0.5*(phi(x+1,y)-phi(x-1,y)),0.5*(phi(x,y+1)-phi(x,y-1))};
        return excess/std::max(1e-9,total);
    }
    Point force(Point p) const {
        Point out;
        stencil(p,[&](int j, double w) { out.x += w*field[j].x; out.y += w*field[j].y; });
        return out;
    }
};

struct Box {
    double xl = INFINITY, yl = INFINITY, xh = -INFINITY, yh = -INFINITY;
    int nxl = 0, nyl = 0, nxh = 0, nyh = 0;
    bool empty() const { return nxl == 0; }
    static void low(double x, int n, double& old, int& count) {
        if (x < old) { old = x; count = n; }
        else if (x == old) count += n;
    }
    static void high(double x, int n, double& old, int& count) {
        if (x > old) { old = x; count = n; }
        else if (x == old) count += n;
    }
    void add(Point p) {
        low(p.x,1,xl,nxl); low(p.y,1,yl,nyl);
        high(p.x,1,xh,nxh); high(p.y,1,yh,nyh);
    }
    void merge(const Box& b) {
        if (b.empty()) return;
        low(b.xl,b.nxl,xl,nxl); low(b.yl,b.nyl,yl,nyl);
        high(b.xh,b.nxh,xh,nxh); high(b.yh,b.nyh,yh,nyh);
    }
    Box shifted(Point p) const {
        Box out = *this;
        out.xl += p.x; out.xh += p.x; out.yl += p.y; out.yh += p.y;
        return out;
    }
    double length() const { return empty() ? 0 : (xh-xl)+(yh-yl); }
};

void coordinates(const Model& m, const std::vector<Placement>& layout,
                 std::vector<Point>& xy, std::vector<I>& orient) {
    xy.resize(m.cells.size());
    orient.resize(m.cells.size());
    for (size_t i = 0; i < m.cells.size(); ++i) {
        const Cell& c = m.cells[i];
        xy[i] = {double(c.x),double(c.y)};
        orient[i] = c.initialOrient;
        if (c.movable && !layout.empty() && layout[i].row >= 0) {
            xy[i] = m.position(layout[i]);
            orient[i] = layout[i].orient;
        }
    }
}

double hpwl(const Model& m, const std::vector<Point>& xy, const std::vector<I>& orient) {
    double total = 0;
    for (size_t e = 0; e+1 < m.ptr.size(); ++e) {
        Box b;
        for (I k = m.ptr[e]; k < m.ptr[e+1]; ++k) b.add(m.pinPosition(k,xy,orient));
        total += b.length()*m.weight[e];
    }
    return total;
}

double hpwl(const Model& m, const std::vector<Placement>& p) {
    std::vector<Point> xy;
    std::vector<I> orient;
    coordinates(m,p,xy,orient);
    return hpwl(m,xy,orient);
}

struct GlobalResult {
    std::vector<Point> target;
    double length = 0, overflow = 0;
    int iterations = 0, scales = 0;
};

void quadraticSeed(const Model& m, const std::vector<I>& orient,
                   const std::vector<double>& inverseWeight, std::vector<Point>& xy,
                   double deadline) {
    const int n = m.cells.size();
    constexpr double ridge = 0.025;
    std::vector<Point> residual(n), direction(n), product(n);
    auto accumulate = [&](bool initial) {
        std::fill(product.begin(),product.end(),Point{});
        for (size_t e = 0; e+1 < m.ptr.size(); ++e) {
            I first = m.ptr[e], last = m.ptr[e+1];
            if (last-first < 2 || m.weight[e] <= 0) continue;
            Point mean;
            for (I k = first; k < last; ++k) {
                I i = m.pins[k];
                Point q = initial ? m.pinPosition(k,xy,orient) : (i < n ? direction[i] : Point{});
                mean.x += q.x;
                mean.y += q.y;
            }
            mean.x /= last-first;
            mean.y /= last-first;
            for (I k = first; k < last; ++k) {
                I i = m.pins[k];
                if (i >= n || !m.cells[i].movable) continue;
                Point q = initial ? m.pinPosition(k,xy,orient) : direction[i];
                product[i].x += m.weight[e]*(q.x-mean.x);
                product[i].y += m.weight[e]*(q.y-mean.y);
            }
        }
        if (!initial)
            for (int i : m.movable) {
                product[i].x += ridge/inverseWeight[i]*direction[i].x;
                product[i].y += ridge/inverseWeight[i]*direction[i].y;
            }
    };
    if (now() >= deadline) return;
    accumulate(true);
    double norm = 0;
    for (int i : m.movable) {
        residual[i] = {-product[i].x,-product[i].y};
        direction[i] = {residual[i].x*inverseWeight[i],residual[i].y*inverseWeight[i]};
        norm += residual[i].x*direction[i].x+residual[i].y*direction[i].y;
    }
    const double threshold = norm*1e-7;
    for (int step = 0; step < 24 && norm > threshold && now() < deadline; ++step) {
        accumulate(false);
        double curvature = 0;
        for (int i : m.movable)
            curvature += direction[i].x*product[i].x+direction[i].y*product[i].y;
        if (curvature <= 0) break;
        const double alpha = norm/curvature;
        double next = 0;
        for (int i : m.movable) {
            xy[i].x += alpha*direction[i].x;
            xy[i].y += alpha*direction[i].y;
            residual[i].x -= alpha*product[i].x;
            residual[i].y -= alpha*product[i].y;
            next += (residual[i].x*residual[i].x+residual[i].y*residual[i].y)*inverseWeight[i];
        }
        const double beta = next/norm;
        for (int i : m.movable) {
            direction[i].x = residual[i].x*inverseWeight[i]+beta*direction[i].x;
            direction[i].y = residual[i].y*inverseWeight[i]+beta*direction[i].y;
        }
        norm = next;
    }
}

GlobalResult globalPlace(const Model& m, const Legalizer& legal, double deadline, std::mt19937_64& rng) {
    GlobalResult out;
    const double width = m.bounds.x1-m.bounds.x0, height = m.bounds.y1-m.bounds.y0;
    const int n = m.cells.size();
    std::vector<I> orient;
    coordinates(m,{},out.target,orient);
    if (m.movable.empty() || width <= 0 || height <= 0) {
        out.length = hpwl(m,out.target,orient);
        return out;
    }
    std::vector<double> areas(n), scaledAreas(n), inverseWeight(n,0), degreeWeight(n,0);
    std::vector<Point> velocity(n), gradient(n);
    double totalArea = 0;
    int warm = 0;
    for (int i : m.movable) {
        const Cell& c = m.cells[i];
        I pitch = legal.groups[c.group].empty() ? 0 : m.rows[legal.groups[c.group][0].row].p;
        areas[i] = double(c.w+(m.padL+m.padR)*pitch)*c.h;
        totalArea += areas[i];
        warm += c.initialRow >= 0 && c.initialRow < I(m.rows.size());
    }
    auto project = [&](int i, Point& p) {
        p.x = std::clamp(p.x,double(m.bounds.x0),std::max(double(m.bounds.x0),double(m.bounds.x1-m.cells[i].w)));
        p.y = std::clamp(p.y,double(m.bounds.y0),std::max(double(m.bounds.y0),double(m.bounds.y1-m.cells[i].h)));
    };
    std::uniform_real_distribution<double> jitter(-1,1);
    for (int i : m.movable) {
        const Cell& c = m.cells[i];
        if (warm < 0.8*m.movable.size() || c.initialRow < 0 || c.initialRow >= I(m.rows.size())) {
            out.target[i] = {m.bounds.x0+width*(0.5+0.18*jitter(rng))-c.w*0.5,
                             m.bounds.y0+height*(0.5+0.18*jitter(rng))-c.h*0.5};
        }
        project(i,out.target[i]);
    }
    for (size_t e = 0; e+1 < m.ptr.size(); ++e) {
        if (m.ptr[e+1]-m.ptr[e] < 2) continue;
        for (I k = m.ptr[e]; k < m.ptr[e+1]; ++k)
            if (m.pins[k] < n && m.cells[m.pins[k]].movable)
                degreeWeight[m.pins[k]] += m.weight[e];
    }
    for (int i : m.movable) inverseWeight[i] = 1.0/std::max(0.1,degreeWeight[i]);
    if (warm < 0.8*m.movable.size()) {
        const double seedStart = now();
        quadraticSeed(m,orient,inverseWeight,out.target,seedStart+0.15*(deadline-seedStart));
        for (int i : m.movable) project(i,out.target[i]);
    }

    I maxDegree = 0;
    for (size_t e = 0; e+1 < m.ptr.size(); ++e)
        maxDegree = std::max(maxDegree,m.ptr[e+1]-m.ptr[e]);
    std::vector<Point> pins(maxDegree);
    std::vector<std::array<double,4>> terms(maxDegree);
    const double gridCount = std::max(128.0,m.movable.size()/10.0);
    const int fineX = Grid::bins(std::sqrt(gridCount*width/height));
    const int fineY = Grid::bins(std::sqrt(gridCount*height/width));
    const double scaleStart = now();
    double densityWeight = 0.28;
    for (int divisor : {4,2,1}) {
        const int nx = std::max(8,fineX/divisor), ny = std::max(8,fineY/divisor);
        const int finer = std::max(1,divisor/2);
        if (divisor > 1 && nx == std::max(8,fineX/finer) && ny == std::max(8,fineY/finer))
            continue;
        const double fraction = divisor == 4 ? 0.14 : divisor == 2 ? 0.32 : 1.0;
        const double stageDeadline = scaleStart+fraction*(deadline-scaleStart);
        if (now() >= stageDeadline) continue;
        Grid grid(m,legal,width,height,totalArea,nx,ny);
        for (int i : m.movable) {
            velocity[i] = {};
            scaledAreas[i] = areas[i]/(grid.bx*grid.by);
        }
        densityWeight = std::clamp(densityWeight,0.28,0.85);
        const int previousIterations = out.iterations;
        double began = now();
        const double bin = std::sqrt(grid.bx*grid.by);
        int limit = std::numeric_limits<int>::max();
        int nextPct = 20;
        double lastStep = 0;
        for (int iter = 0; iter < limit; ++iter) {
            double elapsed = now()-began;
            if (now() >= stageDeadline || (iter > 0 && now()+1.3*elapsed/iter >= stageDeadline)) break;
            double stage = std::clamp(elapsed / (stageDeadline-began),0.0,1.0);
            double gamma = bin*(1.7*std::pow(0.115,stage)+0.12);
            double invGamma = 1/gamma;
            std::fill(gradient.begin(),gradient.end(),Point{});
            for (size_t e = 0; e+1 < m.ptr.size(); ++e) {
                const I first = m.ptr[e], degree = m.ptr[e+1]-first;
                const double weight = m.weight[e];
                if (degree < 2 || weight == 0) continue;
                if (degree == 2) {
                    const Point a = m.pinPosition(first,out.target,orient);
                    const Point b = m.pinPosition(first+1,out.target,orient);
                    auto derivative = [&](double difference) {
                        double t = std::exp(-std::abs(difference)*invGamma);
                        return weight*std::copysign((1-t)/(1+t),difference);
                    };
                    const Point g{derivative(a.x-b.x),derivative(a.y-b.y)};
                    I u = m.pins[first], v = m.pins[first+1];
                    if (u < n && m.cells[u].movable) { gradient[u].x += g.x; gradient[u].y += g.y; }
                    if (v < n && m.cells[v].movable) { gradient[v].x -= g.x; gradient[v].y -= g.y; }
                    continue;
                }
                pins[0] = m.pinPosition(first,out.target,orient);
                double xl = pins[0].x, xh = xl, yl = pins[0].y, yh = yl;
                for (I k = 1; k < degree; ++k) {
                    Point p = m.pinPosition(first+k,out.target,orient);
                    pins[k] = p;
                    xl = std::min(xl,p.x); xh = std::max(xh,p.x);
                    yl = std::min(yl,p.y); yh = std::max(yh,p.y);
                }
                std::array<double,4> s{};
                for (I k = 0; k < degree; ++k) {
                    Point p = pins[k];
                    terms[k] = {std::exp((p.x-xh)*invGamma),std::exp((xl-p.x)*invGamma),
                                std::exp((p.y-yh)*invGamma),std::exp((yl-p.y)*invGamma)};
                    for (int j = 0; j < 4; ++j) s[j] += terms[k][j];
                }
                for (double& sum : s) sum = weight/sum;
                for (I k = 0; k < degree; ++k) {
                    I c = m.pins[first+k];
                    if (c >= n || !m.cells[c].movable) continue;
                    gradient[c].x += s[0]*terms[k][0]-s[1]*terms[k][1];
                    gradient[c].y += s[2]*terms[k][2]-s[3]*terms[k][3];
                }
            }
            out.overflow = grid.update(out.target,scaledAreas);
            double adjustment = std::clamp(0.10*(out.overflow-0.11),-0.008,0.055);
            densityWeight = std::clamp(densityWeight*(1+adjustment),0.18,2.0);
            double step = 0.47-0.31*stage;
            lastStep = step;
            for (int i : m.movable) {
                const Cell& c = m.cells[i];
                Point& p = out.target[i];
                Point f = grid.force({p.x+c.w*0.5,p.y+c.h*0.5});
                Point& v = velocity[i];
                double directionX = gradient[i].x*inverseWeight[i]+densityWeight*f.x;
                double directionY = gradient[i].y*inverseWeight[i]+densityWeight*f.y;
                v.x = 0.72*v.x-step*grid.bx*std::clamp(directionX,-1.8,1.8);
                v.y = 0.72*v.y-step*grid.by*std::clamp(directionY,-1.8,1.8);
                Point next{p.x+v.x,p.y+v.y};
                project(i,next);
                v = {next.x-p.x,next.y-p.y};
                p = next;
            }
            ++out.iterations;
            if ((now()-began)/(stageDeadline-began)*100 >= nextPct && nextPct < 100) {
                double gn = 0;
                for (int j : m.movable) gn += gradient[j].x*gradient[j].x + gradient[j].y*gradient[j].y;
                std::cout << "[TRAJ] pct=" << nextPct << " iter=" << out.iterations
                          << " elapsed_s=" << now()-scaleStart << " proxy_hpwl=" << hpwl(m,out.target,orient)
                          << " overflow=" << out.overflow << " step=" << step
                          << " grad_norm=" << std::sqrt(gn) << " scale=" << divisor << '\n';
                nextPct += 20;
            }
            if (iter == 2) {
                double perStep = (now()-began)/(iter+1);
                if (perStep > 0) limit = std::numeric_limits<int>::max();
            }
        }
        if (out.iterations > previousIterations) {
            double gn = 0;
            for (int j : m.movable) gn += gradient[j].x*gradient[j].x + gradient[j].y*gradient[j].y;
            std::cout << "[TRAJ] pct=100 iter=" << out.iterations << " elapsed_s=" << now()-scaleStart
                      << " proxy_hpwl=" << hpwl(m,out.target,orient) << " overflow=" << out.overflow
                      << " step=" << lastStep << " grad_norm=" << std::sqrt(gn) << " scale=" << divisor << '\n';
        }
        out.scales += out.iterations > previousIterations;
    }
    out.length = hpwl(m,out.target,orient);
    std::vector<double> netSpans;
    for (size_t e = 0; e+1 < m.ptr.size(); ++e) {
        if (m.ptr[e+1]-m.ptr[e] < 2 || m.weight[e] == 0) continue;
        const Point p0 = m.pinPosition(m.ptr[e],out.target,orient);
        double loX=p0.x, hiX=p0.x, loY=p0.y, hiY=p0.y;
        for (I k=m.ptr[e]+1; k<m.ptr[e+1]; ++k) {
            const auto p=m.pinPosition(k,out.target,orient);
            loX=std::min(loX,p.x); hiX=std::max(hiX,p.x);
            loY=std::min(loY,p.y); hiY=std::max(hiY,p.y);
        }
        netSpans.push_back((hiX-loX+hiY-loY)*m.weight[e]);
    }
    if (!netSpans.empty()) {
        std::sort(netSpans.begin(),netSpans.end(),[](double x,double y){return x>y;});
        const size_t k=(netSpans.size()+19)/20;
        double tailSum=0, fullSum=0;
        for (size_t i=0;i<netSpans.size();++i) {
            fullSum+=netSpans[i];
            if (i<k) tailSum+=netSpans[i];
        }
        std::cout << "[NETTAIL] n_nets=" << netSpans.size() << " n_tail=" << k
                  << " min=" << netSpans[k-1] << " median=" << netSpans[k/2] << " mean=" << tailSum/k
                  << " max=" << netSpans[0] << " sum_share=" << (fullSum ? tailSum/fullSum : 0)
                  << '\n';
    }

    return out;
}

struct AxisCost {
    struct Stop { double at, weight, prefixWeight, prefixMoment; };
    std::vector<Stop> stops;
    double leftWeight = 0, leftMoment = 0, minimum = 0;

    void reset() {
        stops.clear();
        leftWeight = leftMoment = 0;
    }
    void add(double left, double right, double weight) {
        stops.push_back({left,weight,0,0});
        stops.push_back({right,weight,0,0});
        leftWeight += weight;
        leftMoment += weight*left;
    }
    void finish(double fallback) {
        std::sort(stops.begin(),stops.end(),[](const Stop& a, const Stop& b) { return a.at < b.at; });
        double weight = 0, moment = 0;
        minimum = fallback;
        for (auto& s : stops) {
            if (weight < leftWeight) minimum = s.at;
            weight += s.weight;
            moment += s.weight*s.at;
            s.prefixWeight = weight;
            s.prefixMoment = moment;
        }
    }
    double value(double at) const {
        auto it = std::upper_bound(stops.begin(),stops.end(),at,
                                   [](double x, const Stop& s) { return x < s.at; });
        if (it == stops.begin()) return leftMoment-leftWeight*at;
        const Stop& s = *std::prev(it);
        return leftMoment-s.prefixMoment+(s.prefixWeight-leftWeight)*at;
    }
};

struct LocalNet {
    int net;
    Box others;
    std::array<Box,4> own;
};

struct Exchanges {
    const Model& m;
    Legalizer& legal;
    std::vector<Placement>& p;
    std::vector<Point>& xy;
    std::vector<I>& orient;
    std::vector<Box>& bounds;
    const std::vector<int>& incidence;
    const std::vector<int>& edge;
    const std::vector<I>& links;
    std::vector<std::pair<int, Box>> changed;

    double trySwap(int a, int b, Placement toA, Placement toB) {
        const Point posA = m.position(toA), posB = m.position(toB);
        int u = incidence[a], v = incidence[b];
        const int endA = incidence[a+1], endB = incidence[b+1];
        I work = 0;
        double delta = 0;
        changed.clear();
        while (u < endA || v < endB) {
            int ea = u < endA ? edge[links[u]] : std::numeric_limits<int>::max();
            int eb = v < endB ? edge[links[v]] : std::numeric_limits<int>::max();
            int e = std::min(ea,eb);
            work += m.ptr[e+1]-m.ptr[e];
            if (work > 320) return 0;
            Box box;
            for (I pin = m.ptr[e]; pin < m.ptr[e+1]; ++pin) {
                I c = m.pins[pin];
                if (c == a || c == b) {
                    Point pos = c == a ? posA : posB;
                    Point offset = m.pinOffset(pin,c == a ? toA.orient : toB.orient);
                    box.add({pos.x+offset.x,pos.y+offset.y});
                } else box.add(m.pinPosition(pin,xy,orient));
            }
            delta += (box.length()-bounds[e].length())*m.weight[e];
            changed.emplace_back(e,box);
            while (u < endA && edge[links[u]] == e) ++u;
            while (v < endB && edge[links[v]] == e) ++v;
        }
        if (delta >= -1e-7) return 0;
        if (m.cells[a].w != m.cells[b].w) {
            const Slot* slot = legal.findSlot(a,p[a]);
            if (!slot) return 0;
            legal.change(a,p[a],false);
            legal.change(b,p[b],false);
            bool fitsB = legal.fits(b,*slot,toB);
            if (fitsB) legal.change(b,toB,true);
            if (!fitsB || !legal.fits(a,*slot,toA)) {
                if (fitsB) legal.change(b,toB,false);
                legal.change(a,p[a],true);
                legal.change(b,p[b],true);
                return 0;
            }
            legal.change(a,toA,true);
        }
        p[a] = toA; p[b] = toB;
        xy[a] = posA; xy[b] = posB;
        orient[a] = toA.orient; orient[b] = toB.orient;
        for (const auto& [e,box] : changed) bounds[e] = box;
        return -delta;
    }
};

double exchangeNeighbors(Exchanges& swaps, bool byRow, double deadline) {
    const Model& m = swaps.m;
    const auto& p = swaps.p;
    const auto& xy = swaps.xy;
    const auto& incidence = swaps.incidence;
    if (now() >= deadline) return 0;
    std::vector<int> order = m.movable;
    auto key = [&](int i) {
        const Cell& c = m.cells[i];
        return byRow ? std::make_tuple(p[i].row,I(0),xy[i].x,0.0)
                     : std::make_tuple(I(c.group),c.w,xy[i].x,xy[i].y);
    };
    std::sort(order.begin(),order.end(),[&](int a, int b) { return key(a) < key(b); });
    double gain = 0;
    for (size_t k = 0; k+1 < order.size(); ++k) {
        if ((k & 63) == 0 && now() >= deadline) break;
        int a = order[k];
        if (incidence[a] == incidence[a+1]) continue;
        for (size_t q = k+1; q < std::min(k+3,order.size()); ++q) {
            int b = order[q];
            if (byRow && p[a].row != p[b].row) break;
            if (m.cells[a].group != m.cells[b].group || (!byRow && m.cells[a].w != m.cells[b].w)) {
                if (!byRow) break;
                continue;
            }
            if (std::abs(xy[a].y-xy[b].y) > 5.0*m.cells[a].h) continue;
            Placement toA = p[b], toB = p[a];
            bool reshape = m.cells[a].w != m.cells[b].w;
            if (reshape) {
                if (q != k+1 || p[a].site >= p[b].site) continue;
                I pitch = m.rows[p[a].row].p;
                toA.site += ceilDiv(m.cells[b].w,pitch)-ceilDiv(m.cells[a].w,pitch);
            }
            double improvement = swaps.trySwap(a,b,toA,toB);
            gain += improvement;
            if (improvement > 0) break;
        }
    }
    return gain;
}

double exchangeTowardTargets(Exchanges& swaps, const std::vector<int>& order,
                             const std::vector<std::array<Point,4>>& targets, double deadline) {
    if (now() >= deadline) return 0;
    const Model& m = swaps.m;
    const Legalizer& legal = swaps.legal;
    using Location = std::tuple<int,I,I,double>;
    std::vector<Location> keys(m.cells.size());
    std::vector<int> owners = m.movable, slotOf(m.cells.size());
    for (int i : owners) {
        const Cell& c = m.cells[i];
        keys[i] = {c.group,c.w,swaps.p[i].row,swaps.xy[i].x};
    }
    std::sort(owners.begin(),owners.end(),[&](int a, int b) { return keys[a] < keys[b]; });
    std::vector<Location> locations;
    locations.reserve(owners.size());
    for (size_t s = 0; s < owners.size(); ++s) {
        slotOf[owners[s]] = s;
        locations.push_back(keys[owners[s]]);
    }
    double gain = 0;
    for (size_t index = 0; index < order.size(); ++index) {
        if ((index & 31) == 0 && now() >= deadline) break;
        int a = order[index];
        if (swaps.incidence[a] == swaps.incidence[a+1]) continue;
        const Cell& c = m.cells[a];
        const auto& rows = legal.groups[c.group];
        std::array<std::pair<double,int>,4> options;
        options.fill({INFINITY,-1});
        for (int o = 0; o < 4; ++o) {
            if (!(legal.groupOrientations[c.group] & (1u << o))) continue;
            const Point target = targets[a][o];
            int center = legal.around(rows,target.y);
            for (int j = std::max(0,center-4); j < std::min(int(rows.size()),center+4); ++j) {
                const int row = rows[j].row;
                if ((m.rows[row].orient&3) != o) continue;
                auto key = Location{c.group,c.w,row,target.x};
                int right = std::lower_bound(locations.begin(),locations.end(),key)-locations.begin();
                for (int s : {right-1,right}) {
                    if (s < 0 || s >= int(locations.size()) || owners[s] == a) continue;
                    const auto [group,width,foundRow,x] = locations[s];
                    if (group != c.group || width != c.w || foundRow != row) continue;
                    double distance = std::abs(x-target.x)+std::abs(m.rows[row].y-target.y);
                    std::pair<double,int> candidate{distance,s};
                    auto place = std::lower_bound(options.begin(),options.end(),candidate);
                    if (place == options.end()) continue;
                    std::move_backward(place,options.end()-1,options.end());
                    *place = candidate;
                }
            }
        }
        for (const auto& option : options) {
            int s = option.second;
            if (s < 0) break;
            int b = owners[s], from = slotOf[a];
            double improvement = swaps.trySwap(a,b,swaps.p[b],swaps.p[a]);
            if (improvement <= 0) continue;
            std::swap(owners[s],owners[from]);
            slotOf[a] = s;
            slotOf[b] = from;
            gain += improvement;
            break;
        }
    }
    return gain;
}

int refine(const Model& m, Legalizer& legal, std::vector<Placement>& p,
           double deadline, std::mt19937_64& rng, double& targetGain) {
    if (m.movable.empty() || now() >= deadline) return 0;
    legal.reset();
    for (size_t k = 0; k < m.movable.size(); ++k) {
        if ((k & 255) == 0 && now() >= deadline) return 0;
        int i = m.movable[k];
        legal.change(i,p[i],true);
    }
    std::vector<Point> xy;
    std::vector<I> orient;
    coordinates(m,p,xy,orient);
    int n = m.cells.size(), nets = int(m.ptr.size())-1;
    std::vector<int> incidence(n+1), edge(m.pins.size());
    std::vector<Box> bounds(std::max(0,nets));
    for (int e = 0; e < nets; ++e) {
        if ((e & 255) == 0 && now() >= deadline) return 0;
        for (I k = m.ptr[e]; k < m.ptr[e+1]; ++k) {
            I i = m.pins[k];
            bounds[e].add(m.pinPosition(k,xy,orient));
            edge[k] = e;
            if (i < n && m.cells[i].movable && m.ptr[e+1]-m.ptr[e] >= 2 && m.weight[e] > 0)
                ++incidence[i+1];
        }
    }
    std::partial_sum(incidence.begin(),incidence.end(),incidence.begin());
    std::vector<int> next = incidence;
    std::vector<I> links(next.back());
    for (size_t k = 0; k < m.pins.size(); ++k) {
        I i = m.pins[k];
        int e = edge[k];
        if (i < n && m.cells[i].movable && m.ptr[e+1]-m.ptr[e] >= 2 && m.weight[e] > 0)
            links[next[i]++] = k;
    }
    std::vector<int> order = m.movable;
    std::vector<LocalNet> context;
    std::array<AxisCost,4> xCost, yCost;
    std::vector<int> candidates;
    std::vector<std::array<Point,4>> targets(n);
    Exchanges swaps{m,legal,p,xy,orient,bounds,incidence,edge,links,{}};
    int completed = 0;
    for (int pass = 0; pass < 28; ++pass) {
        std::shuffle(order.begin(),order.end(),rng);
        const bool targeted = pass < 12 && pass%2 == 0;
        int accepted = 0;
        double gain = 0;
        for (size_t index = 0; index < order.size(); ++index) {
            if ((index & 31) == 0 && now() >= deadline) return completed;
            int i = order[index], begin = incidence[i], end = incidence[i+1];
            if (begin == end) continue;
            context.clear();
            double oldCost = 0;
            const int oldOrient = orient[i]&3;
            const int group = m.cells[i].group;
            const auto& slots = legal.groups[group];
            const unsigned mask = legal.groupOrientations[group];
            if (slots.empty()) continue;
            for (int j = begin; j < end;) {
                int e = edge[links[j]];
                LocalNet local{e,bounds[e],{}};
                Box own;
                do {
                    I k = links[j++];
                    for (int o = 0; o < 4; ++o)
                        if (mask & (1u << o)) local.own[o].add(m.pinOffset(k,o));
                    own.add(m.pinPosition(k,xy,orient));
                } while (j < end && edge[links[j]] == e);
                Box& b = local.others;
                if (b.xl == own.xl) b.nxl -= own.nxl;
                if (b.xh == own.xh) b.nxh -= own.nxh;
                if (b.yl == own.yl) b.nyl -= own.nyl;
                if (b.yh == own.yh) b.nyh -= own.nyh;
                if (!b.nxl || !b.nxh || !b.nyl || !b.nyh) {
                    b = {};
                    for (I k = m.ptr[e]; k < m.ptr[e+1]; ++k)
                        if (m.pins[k] != i) b.add(m.pinPosition(k,xy,orient));
                }
                oldCost += bounds[e].length()*m.weight[e];
                context.push_back(local);
            }
            candidates.clear();
            auto addRows = [&](double y, int span, unsigned wanted) {
                int at = legal.around(slots,y);
                for (int s = std::max(0,at-span); s < std::min(int(slots.size()),at+span+1); ++s)
                    if ((wanted & (1u << (m.rows[slots[s].row].orient&3))) &&
                        std::find(candidates.begin(),candidates.end(),s) == candidates.end())
                        candidates.push_back(s);
            };
            for (int o = 0; o < 4; ++o) {
                if (!(mask & (1u << o))) continue;
                xCost[o].reset();
                yCost[o].reset();
                for (const auto& v : context) {
                    if (v.others.empty()) continue;
                    const Box& own = v.own[o];
                    double w = m.weight[v.net];
                    xCost[o].add(v.others.xl-own.xl,v.others.xh-own.xh,w);
                    yCost[o].add(v.others.yl-own.yl,v.others.yh-own.yh,w);
                }
                xCost[o].finish(xy[i].x);
                yCost[o].finish(xy[i].y);
                if (targeted) targets[i][o] = {xCost[o].minimum,yCost[o].minimum};
                addRows(yCost[o].minimum,pass < 4 ? 7 : 5,1u << o);
            }
            addRows(xy[i].y,3,mask);
            legal.change(i,p[i],false);
            Placement best = p[i];
            double bestVariable = xCost[oldOrient].value(xy[i].x)+yCost[oldOrient].value(xy[i].y);
            for (int s : candidates) {
                const Row& row = m.rows[slots[s].row];
                int o = row.orient&3;
                const auto& x = xCost[o];
                double vertical = yCost[o].value(row.y);
                if (vertical+x.value(x.minimum) >= bestVariable-1e-7) continue;
                Placement nearest = legal.near(i,slots[s],x.minimum);
                if (nearest.row < 0) continue;
                for (int check = 0; check < 2; ++check) {
                    int side = m.position(nearest).x < x.minimum ? 1 : -1;
                    Placement proposal = check == 0 ? nearest : legal.near(i,slots[s],x.minimum,side);
                    if (proposal.row < 0 || (proposal.row == best.row && proposal.site == best.site)) continue;
                    Point pos = m.position(proposal);
                    double score = vertical+x.value(pos.x);
                    if (score < bestVariable-1e-7) { best = proposal; bestVariable = score; }
                }
            }
            double bestCost = oldCost;
            if (best.row != p[i].row || best.site != p[i].site) {
                bestCost = 0;
                Point pos = m.position(best);
                for (const auto& v : context) {
                    Box b = v.others;
                    b.merge(v.own[best.orient&3].shifted(pos));
                    bestCost += b.length()*m.weight[v.net];
                }
            }
            if (bestCost < oldCost-1e-7) {
                ++accepted;
                gain += oldCost-bestCost;
                p[i] = best;
                xy[i] = m.position(best);
                orient[i] = best.orient;
                for (const auto& v : context) bounds[v.net] = v.others;
                for (int j = begin; j < end; ++j)
                    bounds[edge[links[j]]].add(m.pinPosition(links[j],xy,orient));
            }
            legal.change(i,p[i],true);
        }
        if (pass < 12 && (pass < 2 || accepted > 0))
            gain += exchangeNeighbors(swaps,pass%3!=1,deadline);
        if (targeted) {
            double improvement = exchangeTowardTargets(swaps,order,targets,deadline);
            targetGain += improvement;
            gain += improvement;
        }
        ++completed;
        if (gain == 0 || (pass >= 3 && gain < 1)) break;
    }
    return completed;
}

bool checkLayout(const Model& m, Legalizer& legal, const std::vector<Placement>& p,
                 double deadline = INFINITY) {
    legal.reset();
    for (size_t k = 0; k < m.movable.size(); ++k) {
        if ((k & 63) == 0 && now() >= deadline) return false;
        int i = m.movable[k];
        const Placement& at = p[i];
        if (at.row < 0 || at.row >= I(m.rows.size())) return false;
        const Slot* slot = legal.findSlot(i,at);
        if (!slot || !legal.fits(i,*slot,at)) return false;
        legal.change(i,at,true);
    }
    return true;
}

bool initialLayout(const Model& m, Legalizer& legal, std::vector<Placement>& p, double deadline) {
    p.assign(m.cells.size(),{});
    for (int i : m.movable) {
        const Cell& c = m.cells[i];
        if (c.initialRow < 0 || c.initialRow >= I(m.rows.size())) return false;
        const Row& row = m.rows[c.initialRow];
        if (row.p <= 0 || c.initialOrient != row.orient || c.y != row.y || (c.x-row.x)%row.p) return false;
        p[i] = {c.initialRow,(c.x-row.x)/row.p,c.initialOrient};
    }
    return checkLayout(m,legal,p,deadline);
}

void save(const char* path, const std::vector<Placement>& solution) {
    std::ofstream out(path,std::ios::binary);
    std::string header = "{'descr': '<i8', 'fortran_order': False, 'shape': ("+
                         std::to_string(solution.size())+", 3), }";
    header.append((64-(10+header.size()+1)%64)%64,' ');
    header += '\n';
    const char magic[] = {char(0x93),'N','U','M','P','Y',1,0,char(header.size()&255),char(header.size()>>8)};
    out.write(magic,sizeof(magic));
    out.write(header.data(),header.size());
    static_assert(sizeof(Placement) == 3*sizeof(I));
    if (!solution.empty())
        out.write(reinterpret_cast<const char*>(solution.data()),solution.size()*sizeof(Placement));
    out.close();
    if (!out) throw std::runtime_error("failed to save coordinates");
}

int main(int argc, char** argv) {
    try {
        if (argc != 5) throw std::runtime_error("expected output, seconds, seed and start time");
        std::ios::sync_with_stdio(false);
        std::cin.tie(nullptr);
        const double started = std::stod(argv[4]), budget = std::max(0.001,std::stod(argv[2]));
        const double hard = started+budget-std::min(1.0,0.08*budget);
        std::mt19937_64 rng(std::stoull(argv[3]));
        Model m;
        const double loaded = now();
        const double work = std::max(0.0,hard-loaded);
        const double legalStart = now();
        Legalizer legal(m);
        std::vector<Placement> solution, trial;
        std::vector<Point> original;
        std::vector<I> originalOrient;
        coordinates(m,{},original,originalOrient);
        bool feasible = initialLayout(m,legal,solution,loaded+0.18*work);
        if (!feasible) feasible = legal.pack(original,solution,0,loaded+0.28*work,rng);
        if (!feasible && now() < loaded+0.38*work)
            feasible = legal.pack(original,solution,5,loaded+0.38*work,rng);
        if (!feasible && now() < loaded+0.46*work)
            feasible = legal.pack(original,solution,4,loaded+0.46*work,rng);
        if (!feasible && now() < loaded+0.53*work)
            feasible = legal.pack(original,solution,6,loaded+0.53*work,rng);
        double legalTime = now()-legalStart;
        double best = feasible ? hpwl(m,solution) : INFINITY;

        const double gpStart = now();
        GlobalResult gp;
        if (now() < loaded+0.59*work && m.movable.size() > 1)
            gp = globalPlace(m,legal,loaded+0.59*work,rng);
        else {
            gp.target = original;
            gp.length = feasible ? best : hpwl(m,original,originalOrient);
        }
        const double gpTime = now()-gpStart;

        const double legalAgain = now();
        const std::array<int,8> modes{1,2,4,5,6,3,6,3};
        for (size_t attempt = 0; attempt < modes.size(); ++attempt) {
            int mode = modes[attempt];
            double t = now();
            const double deadline = feasible ? loaded+0.78*work
                                  : t+(hard-t)*std::min(1.0,2.0/(modes.size()-attempt));
            if (now() >= deadline || (feasible && mode >= 3)) break;
            if (legal.pack(gp.target,trial,mode,deadline,rng)) {
                double score = hpwl(m,trial);
                if (score < best) { best = score; solution.swap(trial); }
                feasible = true;
            }
        }
        const double validationStart = now();
        if (!feasible || !checkLayout(m,legal,solution))
            throw std::runtime_error("no complete legal packing found within the time limit");
        const double refineStart = now();
        legalTime += refineStart-legalAgain;
        const double validationReserve = std::min(0.5,0.002+4*(refineStart-validationStart));
        const auto checkpoint = solution;
        double targetGain = 0;
        int sweeps = refine(m,legal,solution,hard-validationReserve,rng,targetGain);
        double final = hpwl(m,solution);
        if (final > best || !checkLayout(m,legal,solution,hard)) {
            solution = checkpoint;
            final = best;
            targetGain = 0;
        }
        const double refineTime = now()-refineStart;
        const double saveStart = now();
        save(argv[1],solution);
        std::cout << std::setprecision(12) << "[PROFILE] io_s=" << (loaded-started+now()-saveStart)
                  << " global_s=" << gpTime << " legal_s=" << legalTime << " refine_s=" << refineTime
                  << " gp_hpwl=" << gp.length << " lg_hpwl=" << best << " final_hpwl=" << final
                  << " overflow=" << gp.overflow << " iterations=" << gp.iterations
                  << " ms_per_iter=" << (gp.iterations ? 1000*gpTime/gp.iterations : 0)
                  << " scales=" << gp.scales << " target_swap_gain=" << targetGain
                  << " refine_sweeps=" << sweeps << '\n';
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
