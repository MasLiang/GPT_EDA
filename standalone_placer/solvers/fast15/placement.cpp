#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <fstream>
#include <functional>
#include <future>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <numeric>
#include <omp.h>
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
struct LegalGeometry {
    Model& m;
    std::vector<I> edges;
    std::vector<Free> base;
    std::vector<std::vector<Slot>> groups;
    std::vector<unsigned> groupOrientations;
    std::vector<int> sortedRows;
    explicit LegalGeometry(Model& model) : m(model) {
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

};

struct Legalizer {
    const LegalGeometry& geometry;
    const Model& m;
    const std::vector<I>& edges;
    const std::vector<std::vector<Slot>>& groups;
    const std::vector<unsigned>& groupOrientations;
    std::vector<Free> available;

    explicit Legalizer(const LegalGeometry& shared)
        : geometry(shared), m(shared.m), edges(shared.edges), groups(shared.groups),
          groupOrientations(shared.groupOrientations) {}

    void reset() { available = geometry.base; }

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

    static constexpr int bandedTarget = 8;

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
        std::vector<int> widthBand;
        if (mode == bandedTarget) {
            widthBand.resize(m.cells.size());
            for (int i : order) {
                int exponent = 0;
                const double fraction = std::frexp(double(m.cells[i].w),&exponent);
                widthBand[i] = 2*exponent+(fraction >= 0.75);
            }
        }
        std::stable_sort(order.begin(),order.end(),[&](int a, int b) {
            const Cell& x = m.cells[a];
            const Cell& y = m.cells[b];
            if (x.h != y.h) return x.h > y.h;
            if (mode >= 4 && groups[x.group].size() != groups[y.group].size())
                return groups[x.group].size() < groups[y.group].size();
            if (mode == 6) return widthPriority[a] > widthPriority[b];
            if (mode == bandedTarget) {
                if (widthBand[a] != widthBand[b]) return widthBand[a] > widthBand[b];
                return target[a].x < target[b].x;
            }
            if (mode != 3 && x.w != y.w) return x.w > y.w;
            if (mode == 7 && target[a].y != target[b].y) return target[a].y < target[b].y;
            if (mode == 1 || mode == 2 || mode == 7) return target[a].x < target[b].x;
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
            } else if (mode == 0 || (mode >= 3 && mode < 7)) {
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
                    const double verticalWeight = mode == 7 ? 1.0 : 1.15;
                    const int rowLimit = mode >= 7 ? 48 : 24;
                    if (verticalWeight*dy >= cost || (best.row >= 0 && checks >= rowLimit)) break;
                    int j = dl <= dh ? lo-- : hi++;
                    Placement p = near(i,slots[j],t.x);
                    if (p.row >= 0) {
                        double value = std::abs(m.position(p).x-t.x)+verticalWeight*dy;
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

// Pack targets in x order, allowing adjacent cells to slide together inside
// each obstacle-free fragment. The occupied footprint never crosses a fragment.
bool packClusters(const LegalGeometry& geometry, const std::vector<Point>& target,
                  std::vector<Placement>& layout, double deadline, bool fragmentAware) {
    const Model& m = geometry.m;
    struct Cluster {
        size_t first, count;
        I width, start;
        double mean, variance, cost;
    };
    struct Fragment {
        int row;
        I first, right, used = 0;
        std::vector<int> cells;
        std::vector<Cluster> clusters;
    };
    std::vector<std::vector<Fragment>> fragments(geometry.groups.size());
    std::vector<std::vector<Range>> occupied(geometry.base.size());
    for (size_t g = 0; g < geometry.groups.size(); ++g) {
        for (const Slot& slot : geometry.groups[g]) {
            if (now() >= deadline) return false;
            const Row& row = m.rows[slot.row];
            if (slot.endSlab != row.slab+1) continue;
            const auto& free = geometry.base[row.slab].intervals;
            for (auto [left, right] : slot.segments) {
                auto it = free.upper_bound(left);
                if (it != free.begin() && std::prev(it)->second > left) --it;
                for (; it != free.end() && it->first < right; ++it) {
                    I lo = row.x+ceilDiv(std::max(left,it->first)-row.x,row.p)*row.p;
                    I hi = std::min(right,it->second);
                    if (lo >= hi) continue;
                    fragments[g].push_back({slot.row,(lo-row.x)/row.p,hi,0,{},{}});
                    occupied[row.slab].emplace_back(lo,hi);
                }
            }
        }
    }
    for (auto& intervals : occupied) {
        std::sort(intervals.begin(),intervals.end());
        for (size_t j = 1; j < intervals.size(); ++j)
            if (intervals[j].first < intervals[j-1].second) return false;
    }
    for (int i : m.movable)
        if (fragments[m.cells[i].group].empty()) return false;

    // Index each y level by x so a split row gets the same chance as an open row.
    std::vector<std::vector<int>> levels(fragments.size());
    if (fragmentAware) {
        for (size_t g = 0; g < fragments.size(); ++g) {
            auto& options = fragments[g];
            auto& starts = levels[g];
            if (options.empty()) continue;
            std::sort(options.begin(),options.end(),[&](const Fragment& a, const Fragment& b) {
                return std::tie(m.rows[a.row].y,a.right) < std::tie(m.rows[b.row].y,b.right);
            });
            starts.push_back(0);
            for (int j = 1; j < int(options.size()); ++j)
                if (m.rows[options[j-1].row].y != m.rows[options[j].row].y) starts.push_back(j);
            starts.push_back(options.size());
        }
    }

    auto order = m.movable;
    std::stable_sort(order.begin(),order.end(),[&](int a, int b) {
        return target[a].x < target[b].x;
    });
    auto square = [](double x) { return x*x; };
    for (int i : order) {
        if (now() >= deadline) return false;
        const Cell& cell = m.cells[i];
        auto& options = fragments[cell.group];
        const Point t = target[i];
        int best = -1;
        double bestCost = INFINITY;
        Cluster replacement{};
        auto probe = [&](int j, double vertical) {
            const Fragment& f = options[j];
            const Row& row = m.rows[f.row];
            const I width = ceilDiv(cell.w,row.p)+m.padL+m.padR;
            const I end = floorDiv(f.right-row.x-cell.w,row.p)-m.padL-m.padR+width;
            if (f.used+width > end-f.first) return true;
            Cluster trial{f.cells.size(),1,width,0,(t.x-row.x)/row.p-m.padL,0,0};
            double oldCost = 0;
            size_t remaining = f.clusters.size();
            for (;;) {
                trial.start = I(std::round(std::clamp(trial.mean,double(f.first),double(end-trial.width))));
                if (!remaining) break;
                const Cluster& prev = f.clusters[remaining-1];
                if (trial.start >= prev.start+prev.width) break;
                --remaining;
                if ((remaining & 255) == 0 && now() >= deadline) return false;
                const size_t count = trial.count+prev.count;
                // Merge target moments after shifting the right cluster's origin.
                const double difference = trial.mean-prev.width-prev.mean;
                trial.variance += prev.variance+square(difference)*prev.count*trial.count/count;
                trial.mean = prev.mean+difference*trial.count/count;
                trial.width += prev.width;
                trial.count = count;
                trial.first = prev.first;
                oldCost += prev.cost;
            }
            trial.cost = trial.variance+trial.count*square(trial.start-trial.mean);
            const double cost = std::max(0.0,trial.cost-oldCost)*square(double(row.p))+vertical;
            if (cost < bestCost) {
                best = j;
                bestCost = cost;
                replacement = trial;
            }
            return true;
        };
        const auto& starts = levels[cell.group];
        const bool split = fragmentAware && starts.size() < options.size()+1;
        const int levelCount = split ? int(starts.size())-1 : int(options.size());
        auto levelY = [&](int k) { return m.rows[options[split ? starts[k] : k].row].y; };
        auto upper = std::lower_bound(options.begin(),options.end(),t.y,
            [&](const Fragment& f, double y) { return m.rows[f.row].y < y; });
        const int first = upper-options.begin();
        int hi = split ? std::lower_bound(starts.begin(),starts.end(),first)-starts.begin() : first;
        int lo = hi-1, probes = 0;
        for (int visit = 0; lo >= 0 || hi < levelCount; ++visit) {
            const double dl = lo < 0 ? INFINITY : std::abs(levelY(lo)-t.y);
            const double dh = hi >= levelCount ? INFINITY : std::abs(levelY(hi)-t.y);
            const double vertical = 1.21*square(std::min(dl,dh));
            if (vertical >= bestCost || (best >= 0 && (visit >= 64 || probes >= 128))) break;
            if ((visit & 63) == 63 && now() >= deadline) return false;
            const int level = dl <= dh ? lo-- : hi++;
            if (!split) {
                if (!probe(level,vertical)) return false;
                continue;
            }
            const int begin = starts[level], end = starts[level+1];
            int right = std::lower_bound(options.begin()+begin,options.begin()+end,t.x,
                [](const Fragment& f, double x) { return f.right < x; })-options.begin();
            int left = right-1;
            while (left >= begin || right < end) {
                const double dxLeft = left < begin ? INFINITY : t.x-options[left].right;
                double dxRight = INFINITY;
                if (right < end) {
                    const Fragment& f = options[right];
                    const Row& r = m.rows[f.row];
                    dxRight = std::max(0.0,double(r.x+f.first*r.p)-t.x);
                }
                const double horizontal = std::min(dxLeft,dxRight);
                if (vertical+square(horizontal) >= bestCost || (best >= 0 && probes >= 128)) break;
                if ((probes++ & 63) == 63 && now() >= deadline) return false;
                if (!probe(dxLeft <= dxRight ? left-- : right++,vertical)) return false;
            }
        }
        if (best < 0) return false;
        Fragment& f = options[best];
        while (!f.clusters.empty() && f.clusters.back().first >= replacement.first)
            f.clusters.pop_back();
        f.clusters.push_back(replacement);
        f.cells.push_back(i);
        f.used += ceilDiv(cell.w,m.rows[f.row].p)+m.padL+m.padR;
    }
    layout.assign(m.cells.size(),{});
    size_t placed = 0;
    for (const auto& group : fragments) for (const auto& f : group) {
        const Row& row = m.rows[f.row];
        for (const Cluster& cluster : f.clusters) {
            I site = cluster.start+m.padL;
            for (size_t j = cluster.first; j < cluster.first+cluster.count; ++j) {
                if ((placed++ & 255) == 0 && now() >= deadline) return false;
                const int i = f.cells[j];
                layout[i] = {f.row,site,row.orient};
                site += ceilDiv(m.cells[i].w,row.p)+m.padL+m.padR;
            }
        }
    }
    return true;
}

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

// The mirrored Poisson solve has a cosine basis on the physical bins.
struct CosineTransform {
    FFT fft;
    std::vector<Complex> phase;
    explicit CosineTransform(int size) : fft(size), phase(size) {
        for (int k = 0; k < size; ++k)
            phase[k] = std::polar(1.0,-std::acos(-1.0)*k/(2*size));
    }
    void run(double* values, int stride, Complex* scratch, bool inverse) const {
        const int n = fft.n;
        if (inverse) {
            scratch[0] = values[0];
            for (int k = 1; k < n; ++k)
                scratch[k] = Complex(values[k*stride],-values[(n-k)*stride])*std::conj(phase[k]);
            fft.run(scratch,true);
            for (int j = 0; j < n/2; ++j) {
                values[2*j*stride] = scratch[j].real()/n;
                values[(2*j+1)*stride] = scratch[n-1-j].real()/n;
            }
        } else {
            for (int j = 0; j < n/2; ++j) {
                scratch[j] = values[2*j*stride];
                scratch[n-1-j] = values[(2*j+1)*stride];
            }
            fft.run(scratch,false);
            for (int k = 0; k < n; ++k)
                values[k*stride] = (scratch[k]*phase[k]).real();
        }
    }
};

struct Grid {
    const Model& m;
    int nx, ny, lanes;
    bool capacityAware;
    double bx, by, utilization, rho;
    std::vector<double> mass, capacity, inverseEigen, privateMass, potential;
    std::vector<Point> field;
    std::vector<Complex> scratch;
    CosineTransform tx, ty;

    static int bins(double count) {
        int n = 8;
        while (n < count && n < 128) n *= 2;
        return n;
    }

    Grid(const Model& model, const Legalizer& legal, double width, double height, double area,
         int countX, int countY, int threads, bool balance)
      : m(model), nx(countX), ny(countY), lanes(threads), capacityAware(balance),
        bx(width/nx), by(height/ny), utilization(0), rho(0), mass(nx*ny), capacity(nx*ny),
        inverseEigen(nx*ny), privateMass(lanes*nx*ny), potential(nx*ny),
        field(nx*ny), scratch(lanes*std::max(nx,ny)), tx(nx), ty(ny) {
        for (size_t j = 0; j < legal.geometry.base.size(); ++j) {
            I y0 = std::max(m.bounds.y0,legal.edges[j]);
            I y1 = std::min(m.bounds.y1,legal.edges[j+1]);
            if (y0 >= y1) continue;
            for (auto [x0,x1] : legal.geometry.base[j].intervals) {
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
        rho = capacityAware ? std::clamp(utilization*1.04,0.05,1.0)
                            : std::clamp(utilization*1.12,0.58,0.96);
        double pi = std::acos(-1.0);
        for (int y = 0; y < ny; ++y) for (int x = 0; x < nx; ++x) {
            double ax = std::sin(pi*x/(2*nx)), ay = std::sin(pi*y/(2*ny));
            if (x || y) inverseEigen[x+nx*y] = 1.0/(4*(ax*ax*by/bx+ay*ay*bx/by));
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
    void solvePotential() {
        #pragma omp parallel num_threads(lanes) if(lanes > 1 && nx*ny >= 2048)
        {
            Complex* work = scratch.data()+std::max(nx,ny)*omp_get_thread_num();
            #pragma omp for
            for (int y = 0; y < ny; ++y) {
                double* row = potential.data()+y*nx;
                std::copy_n(mass.data()+y*nx,nx,row);
                tx.run(row,1,work,false);
            }
            #pragma omp for
            for (int x = 0; x < nx; ++x) {
                ty.run(potential.data()+x,nx,work,false);
                for (int y = 0; y < ny; ++y) potential[x+y*nx] *= inverseEigen[x+y*nx];
                ty.run(potential.data()+x,nx,work,true);
            }
            #pragma omp for
            for (int y = 0; y < ny; ++y) tx.run(potential.data()+y*nx,1,work,true);
        }
    }
    double update(const std::vector<Point>& xy, const std::vector<double>& area) {
        auto deposit = [&](int i, double* bins) {
            const Cell& c = m.cells[i];
            Point center{xy[i].x+c.w*0.5,xy[i].y+c.h*0.5};
            if (c.w <= bx && c.h <= by) {
                stencil(center,[&](int j, double w) { bins[j] += w*area[i]; });
            } else {
                int sx = std::clamp(int(std::ceil(c.w/bx)),1,4), sy = std::clamp(int(std::ceil(c.h/by)),1,4);
                const double part = area[i]/(sx*sy);
                for (int y = 0; y < sy; ++y) for (int x = 0; x < sx; ++x) {
                    Point p{xy[i].x+(x+0.5)*c.w/sx,xy[i].y+(y+0.5)*c.h/sy};
                    stencil(p,[&](int j, double w) { bins[j] += w*part; });
                }
            }
        };
        if (lanes > 1 && m.movable.size() >= 4096) {
            const size_t count = m.movable.size(), stride = mass.size();
            #pragma omp parallel for num_threads(lanes)
            for (int lane = 0; lane < lanes; ++lane) {
                double* bins = privateMass.data()+lane*stride;
                std::fill_n(bins,stride,0.0);
                for (size_t j = lane*count/lanes; j < (lane+1)*count/lanes; ++j)
                    deposit(m.movable[j],bins);
            }
            #pragma omp parallel for num_threads(lanes) if(stride >= 2048)
            for (size_t j = 0; j < stride; ++j) {
                double sum = 0;
                for (int lane = 0; lane < lanes; ++lane) sum += privateMass[lane*stride+j];
                mass[j] = sum;
            }
        } else {
            std::fill(mass.begin(),mass.end(),0.0);
            for (int i : m.movable) deposit(i,mass.data());
        }
        double excess = 0, total = 0;
        for (size_t j = 0; j < mass.size(); ++j) {
            total += mass[j];
            mass[j] -= rho*capacity[j];
            excess += std::max(0.0,mass[j]);
            if (!capacityAware) mass[j] = std::max(-0.10*capacity[j],mass[j]);
        }
        solvePotential();
        auto phi = [&](int x, int y) {
            x = std::clamp(x,0,nx-1);
            y = std::clamp(y,0,ny-1);
            double value = potential[x+nx*y];
            if (capacityAware) {
                const int j = x+nx*y;
                // Add local pressure where the FFT smooths a narrow capacity gap.
                value += 2*std::max(0.0,mass[j])*(1-std::min(1.0,capacity[j]));
            }
            return value;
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
    bool sameExtrema(const Box& b) const {
        return xl == b.xl && xh == b.xh && yl == b.yl && yh == b.yh &&
               nxl == b.nxl && nxh == b.nxh && nyl == b.nyl && nyh == b.nyh;
    }
    bool removeExtrema(const Box& moved) {
        if (xl == moved.xl) nxl -= moved.nxl;
        if (xh == moved.xh) nxh -= moved.nxh;
        if (yl == moved.yl) nyl -= moved.nyl;
        if (yh == moved.yh) nyh -= moved.nyh;
        return nxl && nxh && nyl && nyh;
    }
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

double hpwl(const Model& m, const std::vector<Point>& xy, const std::vector<I>& orient,
            double deadline = INFINITY) {
    double total = 0;
    const bool timed = std::isfinite(deadline);
    for (size_t e = 0; e+1 < m.ptr.size(); ++e) {
        if (timed && (e & 255) == 0 && now() >= deadline) return INFINITY;
        Box b;
        const I first = m.ptr[e], last = m.ptr[e+1];
        if (timed && last-first > 4096) {
            for (I begin = first; begin < last; begin += 4096) {
                if (now() >= deadline) return INFINITY;
                for (I k = begin; k < std::min(last,begin+4096); ++k)
                    b.add(m.pinPosition(k,xy,orient));
            }
        } else {
            for (I k = first; k < last; ++k) b.add(m.pinPosition(k,xy,orient));
        }
        total += b.length()*m.weight[e];
    }
    return total;
}

double hpwl(const Model& m, const std::vector<Placement>& p, double deadline = INFINITY) {
    if (std::isfinite(deadline) && now() >= deadline) return INFINITY;
    std::vector<Point> xy;
    std::vector<I> orient;
    coordinates(m,p,xy,orient);
    return hpwl(m,xy,orient,deadline);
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
            if ((e & 255) == 0 && now() >= deadline) return false;
            I first = m.ptr[e], last = m.ptr[e+1];
            if (last-first < 2 || m.weight[e] <= 0) continue;
            Point mean;
            for (I k = first; k < last; ++k) {
                if ((k & 4095) == 0 && now() >= deadline) return false;
                I i = m.pins[k];
                Point q = initial ? m.pinPosition(k,xy,orient) : (i < n ? direction[i] : Point{});
                mean.x += q.x;
                mean.y += q.y;
            }
            mean.x /= last-first;
            mean.y /= last-first;
            for (I k = first; k < last; ++k) {
                if ((k & 4095) == 0 && now() >= deadline) return false;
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
        return true;
    };
    if (now() >= deadline || !accumulate(true)) return;
    double norm = 0;
    for (int i : m.movable) {
        residual[i] = {-product[i].x,-product[i].y};
        direction[i] = {residual[i].x*inverseWeight[i],residual[i].y*inverseWeight[i]};
        norm += residual[i].x*direction[i].x+residual[i].y*direction[i].y;
    }
    const double threshold = norm*1e-7;
    for (int step = 0; step < 24 && norm > threshold && now() < deadline; ++step) {
        if (!accumulate(false)) break;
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

GlobalResult globalPlace(const Model& m, const Legalizer& legal, double deadline,
                         std::mt19937_64& rng, int lanes, bool capacityAware) {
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

    const int nets = int(m.ptr.size())-1;
    const bool parallelWire = lanes > 1 && m.pins.size() >= 12000;
    struct WirePin { Point anchor; I movable; };
    std::vector<WirePin> wirePins;
    if (m.pins.size() >= 12000) {
        wirePins.resize(m.pins.size());
        #pragma omp parallel for num_threads(lanes) if(parallelWire)
        for (size_t k = 0; k < m.pins.size(); ++k) {
            I i = m.pins[k];
            if (i < n && m.cells[i].movable) wirePins[k] = {m.pinOffset(k,orient[i]),i};
            else wirePins[k] = {m.pinPosition(k,out.target,orient),-1};
        }
    }
    auto pinPosition = [&](I k) {
        if (wirePins.empty()) return m.pinPosition(k,out.target,orient);
        const auto& pin = wirePins[k];
        if (pin.movable < 0) return pin.anchor;
        const auto& q = out.target[pin.movable];
        return Point{q.x+pin.anchor.x,q.y+pin.anchor.y};
    };
    std::vector<I> cellPins, pinOrder;
    std::vector<Point> pinGradient;
    std::vector<int> wideEdges;
    std::vector<unsigned char> splitEdge;
    if (parallelWire) {
        // Gather disjoint per-pin writes in the original order for each cell.
        cellPins.resize(n+1);
        auto visitPins = [&](auto visit) {
            for (int e = 0; e < nets; ++e) {
                if (m.ptr[e+1]-m.ptr[e] < 2 || m.weight[e] == 0) continue;
                for (I k = m.ptr[e]; k < m.ptr[e+1]; ++k)
                    if (m.pins[k] < n && m.cells[m.pins[k]].movable) visit(m.pins[k],k);
            }
        };
        visitPins([&](I i, I) { ++cellPins[i+1]; });
        std::partial_sum(cellPins.begin(),cellPins.end(),cellPins.begin());
        pinOrder.resize(cellPins.back());
        auto next = cellPins;
        visitPins([&](I i, I k) { pinOrder[next[i]++] = k; });
        pinGradient.resize(m.pins.size());
        splitEdge.resize(nets);
        const I splitDegree = std::max<I>(2048,m.pins.size()/(8*lanes));
        for (int e = 0; e < nets; ++e) {
            if (m.weight[e] == 0 || m.ptr[e+1]-m.ptr[e] < splitDegree) continue;
            splitEdge[e] = true;
            wideEdges.push_back(e);
        }
    }
    struct WireScratch {
        std::vector<Point> pins;
        std::vector<std::array<double,4>> terms;
    };
    std::vector<WireScratch> wireScratch(parallelWire ? lanes : 1);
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
        Grid grid(m,legal,width,height,totalArea,nx,ny,lanes,capacityAware);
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
            if (!parallelWire) std::fill(gradient.begin(),gradient.end(),Point{});
            auto put = [&](I k, Point g) {
                I i = m.pins[k];
                if (i >= n || !m.cells[i].movable) return;
                if (parallelWire) pinGradient[k] = g;
                else { gradient[i].x += g.x; gradient[i].y += g.y; }
            };
            auto commonTerm = [&](double low, double high) {
                const double range = (low-high)*invGamma;
                return range >= -50 ? std::exp(range) : 0.0;
            };
            auto wireTerms = [&](Point p, double xl, double xh, double yl, double yh,
                                 double commonX, double commonY) {
                const double right = std::exp((p.x-xh)*invGamma);
                const double top = std::exp((p.y-yh)*invGamma);
                // The two terms' product is constant on each axis. Keep the
                // separate exponentials for ranges where that product is tiny.
                return std::array<double,4>{right,commonX ? commonX/right : std::exp((xl-p.x)*invGamma),
                                            top,commonY ? commonY/top : std::exp((yl-p.y)*invGamma)};
            };
            auto wire = [&](int e, WireScratch& scratch) {
                const I first = m.ptr[e], degree = m.ptr[e+1]-first;
                const double weight = m.weight[e];
                if (degree < 2 || weight == 0) return;
                if (degree == 2) {
                    const Point a = pinPosition(first);
                    const Point b = pinPosition(first+1);
                    auto derivative = [&](double difference) {
                        double t = std::exp(-std::abs(difference)*invGamma);
                        return weight*std::copysign((1-t)/(1+t),difference);
                    };
                    const Point g{derivative(a.x-b.x),derivative(a.y-b.y)};
                    put(first,g);
                    put(first+1,{-g.x,-g.y});
                    return;
                }
                auto& pins = scratch.pins;
                auto& terms = scratch.terms;
                if (pins.size() < size_t(degree)) {
                    pins.resize(degree);
                    terms.resize(degree);
                }
                pins[0] = pinPosition(first);
                double xl = pins[0].x, xh = xl, yl = pins[0].y, yh = yl;
                for (I k = 1; k < degree; ++k) {
                    Point p = pinPosition(first+k);
                    pins[k] = p;
                    xl = std::min(xl,p.x); xh = std::max(xh,p.x);
                    yl = std::min(yl,p.y); yh = std::max(yh,p.y);
                }
                std::array<double,4> s{};
                // Amortize the two common exponentials over longer nets.
                const double commonX = degree >= 8 ? commonTerm(xl,xh) : 0;
                const double commonY = degree >= 8 ? commonTerm(yl,yh) : 0;
                for (I k = 0; k < degree; ++k) {
                    terms[k] = wireTerms(pins[k],xl,xh,yl,yh,commonX,commonY);
                    for (int j = 0; j < 4; ++j) s[j] += terms[k][j];
                }
                for (double& sum : s) sum = weight/sum;
                for (I k = 0; k < degree; ++k) {
                    put(first+k,{s[0]*terms[k][0]-s[1]*terms[k][1],
                                 s[2]*terms[k][2]-s[3]*terms[k][3]});
                }
            };
            if (parallelWire) {
                #pragma omp parallel for num_threads(lanes) schedule(guided,4)
                for (int e = 0; e < nets; ++e)
                    if (!splitEdge[e]) wire(e,wireScratch[omp_get_thread_num()]);
                for (int e : wideEdges) {
                    const I first = m.ptr[e], degree = m.ptr[e+1]-first;
                    auto& scratch = wireScratch[0];
                    if (scratch.pins.size() < size_t(degree)) {
                        scratch.pins.resize(degree);
                        scratch.terms.resize(degree);
                    }
                    double xl = INFINITY, yl = INFINITY, xh = -INFINITY, yh = -INFINITY;
                    double right = 0, left = 0, top = 0, bottom = 0;
                    #pragma omp parallel num_threads(lanes)
                    {
                        #pragma omp for reduction(min:xl,yl) reduction(max:xh,yh)
                        for (I k = 0; k < degree; ++k) {
                            Point p = pinPosition(first+k);
                            scratch.pins[k] = p;
                            xl = std::min(xl,p.x); xh = std::max(xh,p.x);
                            yl = std::min(yl,p.y); yh = std::max(yh,p.y);
                        }
                        const double commonX = commonTerm(xl,xh), commonY = commonTerm(yl,yh);
                        #pragma omp for reduction(+:right,left,top,bottom)
                        for (I k = 0; k < degree; ++k) {
                            auto& t = scratch.terms[k];
                            t = wireTerms(scratch.pins[k],xl,xh,yl,yh,commonX,commonY);
                            right += t[0]; left += t[1];
                            top += t[2]; bottom += t[3];
                        }
                        const double rx = m.weight[e]/right, lx = m.weight[e]/left;
                        const double ty = m.weight[e]/top, by = m.weight[e]/bottom;
                        #pragma omp for
                        for (I k = 0; k < degree; ++k) {
                            const auto& t = scratch.terms[k];
                            put(first+k,{rx*t[0]-lx*t[1],ty*t[2]-by*t[3]});
                        }
                    }
                }
                #pragma omp parallel for num_threads(lanes)
                for (size_t j = 0; j < m.movable.size(); ++j) {
                    int i = m.movable[j];
                    Point sum;
                    for (I k = cellPins[i]; k < cellPins[i+1]; ++k) {
                        const Point& g = pinGradient[pinOrder[k]];
                        sum.x += g.x;
                        sum.y += g.y;
                    }
                    gradient[i] = sum;
                }
            } else {
                for (int e = 0; e < nets; ++e) wire(e,wireScratch[0]);
            }
            out.overflow = grid.update(out.target,scaledAreas);
            double adjustment = std::clamp(0.10*(out.overflow-0.11),-0.008,0.055);
            densityWeight = std::clamp(densityWeight*(1+adjustment),0.18,2.0);
            double step = 0.47-0.31*stage;
            lastStep = step;
            #pragma omp parallel for num_threads(lanes) if(lanes > 1 && m.movable.size() >= 4096)
            for (size_t j = 0; j < m.movable.size(); ++j) {
                const int i = m.movable[j];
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
            if (!capacityAware && (now()-began)/(stageDeadline-began)*100 >= nextPct && nextPct < 100) {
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
        if (!capacityAware && out.iterations > previousIterations) {
            double gn = 0;
            for (int j : m.movable) gn += gradient[j].x*gradient[j].x + gradient[j].y*gradient[j].y;
            std::cout << "[TRAJ] pct=100 iter=" << out.iterations << " elapsed_s=" << now()-scaleStart
                      << " proxy_hpwl=" << hpwl(m,out.target,orient) << " overflow=" << out.overflow
                      << " step=" << lastStep << " grad_norm=" << std::sqrt(gn) << " scale=" << divisor << '\n';
        }
        out.scales += out.iterations > previousIterations;
    }
    if (capacityAware) {
        out.length = hpwl(m,out.target,orient);
        return out;
    }
    std::vector<double> netSpans;
    for (size_t e = 0; e+1 < m.ptr.size(); ++e) {
        if (m.ptr[e+1]-m.ptr[e] < 2 || m.weight[e] == 0) continue;
        Box box;
        for (I k = m.ptr[e]; k < m.ptr[e+1]; ++k) box.add(pinPosition(k));
        const double span = box.length()*m.weight[e];
        out.length += span;
        netSpans.push_back(span);
    }
    if (!netSpans.empty()) {
        const size_t k = (netSpans.size()+19)/20;
        std::partial_sort(netSpans.begin(),netSpans.begin()+k,netSpans.end(),std::greater<double>{});
        const double tailSum = std::accumulate(netSpans.begin(),netSpans.begin()+k,0.0);
        std::cout << "[NETTAIL] n_nets=" << netSpans.size() << " n_tail=" << k
                  << " min=" << netSpans[k-1] << " median=" << netSpans[k/2] << " mean=" << tailSum/k
                  << " max=" << netSpans[0] << " sum_share=" << (out.length ? tailSum/out.length : 0)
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

struct NetBoxIndex {
    static constexpr int blockSize = 16;
    struct Tree { size_t offset = 0; I leaves = 0; };
    const Model& m;
    const std::vector<Point>& xy;
    const std::vector<I>& orient;
    std::vector<Tree> trees;
    std::vector<Box> nodes;

    NetBoxIndex(const Model& model, const std::vector<Point>& positions,
                const std::vector<I>& orientations, double deadline)
        : m(model), xy(positions), orient(orientations), trees(m.weight.size()) {
        for (size_t e = 0; e+1 < m.ptr.size(); ++e) {
            if ((e & 255) == 0 && now() >= deadline) break;
            I degree = m.ptr[e+1]-m.ptr[e];
            if (degree < 96 || m.weight[e] <= 0) continue;
            I leaves = 1;
            while (leaves*blockSize < degree) leaves *= 2;
            size_t offset = nodes.size();
            nodes.resize(offset+2*leaves);
            I k = m.ptr[e];
            for (I j = 0; k < m.ptr[e+1]; ++j) {
                if ((j & 255) == 0 && now() >= deadline) return;
                const I end = std::min(k+blockSize,m.ptr[e+1]);
                Box& box = nodes[offset+leaves+j];
                for (; k < end; ++k) box.add(m.pinPosition(k,xy,orient));
            }
            for (I j = leaves-1; j > 0; --j) {
                if ((j & 1023) == 0 && now() >= deadline) return;
                pull(offset,j);
            }
            trees[e] = {offset,leaves};
        }
    }

    bool indexed(int e) const { return trees[e].leaves != 0; }

    void pull(size_t offset, I j) {
        Box& box = nodes[offset+j];
        box = nodes[offset+2*j];
        box.merge(nodes[offset+2*j+1]);
    }

    void addRange(int e, I first, I last, Box& out) const {
        if (first >= last) return;
        const auto [offset, leaves] = trees[e];
        const I start = m.ptr[e];
        // Read partial blocks from the current placement and merge cached full blocks.
        while (first < last && (first-start)%blockSize)
            out.add(m.pinPosition(first++,xy,orient));
        while (last > first && (last-start)%blockSize)
            out.add(m.pinPosition(--last,xy,orient));
        I a = leaves+(first-start)/blockSize, b = leaves+(last-start)/blockSize;
        for (; a < b; a /= 2, b /= 2) {
            if (a%2) out.merge(nodes[offset+a++]);
            if (b%2) out.merge(nodes[offset+--b]);
        }
    }

    Box except(int e, const std::vector<I>& links, int a, int endA,
               int b = 0, int endB = 0) const {
        Box out;
        I first = m.ptr[e];
        while (a < endA || b < endB) {
            I omit = b == endB || (a < endA && links[a] < links[b]) ? links[a++] : links[b++];
            addRange(e,first,omit,out);
            first = omit+1;
        }
        addRange(e,first,m.ptr[e+1],out);
        return out;
    }

    void refresh(int e, const std::vector<I>& links, int first, int last) {
        const auto [offset, leaves] = trees[e];
        if (!leaves) return;
        const I start = m.ptr[e];
        I previous = -1;
        for (int j = first; j < last; ++j) {
            const I block = (links[j]-start)/blockSize;
            if (block == previous) continue;
            previous = block;
            I node = leaves+block;
            Box box;
            const I k = start+block*blockSize, end = std::min(k+blockSize,m.ptr[e+1]);
            for (I pin = k; pin < end; ++pin) box.add(m.pinPosition(pin,xy,orient));
            if (box.sameExtrema(nodes[offset+node])) continue;
            nodes[offset+node] = box;
            for (node /= 2; node > 0; node /= 2) {
                const Box old = nodes[offset+node];
                pull(offset,node);
                if (old.sameExtrema(nodes[offset+node])) break;
            }
        }
    }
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
    NetBoxIndex& index;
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
            const int firstA = u, firstB = v;
            const bool indexed = index.indexed(e);
            if (!indexed && m.ptr[e+1]-m.ptr[e] > 320-work) return 0;
            const I maxPins = indexed ? (320-work-16)/8 : 320-work;
            while (u < endA && edge[links[u]] == e) {
                if (++u-firstA > maxPins) return 0;
            }
            while (v < endB && edge[links[v]] == e) {
                if (++v-firstB+u-firstA > maxPins) return 0;
            }
            work += indexed ? 16+8*((u-firstA)+(v-firstB)) : m.ptr[e+1]-m.ptr[e];
            if (work > 320) return 0;
            Box box;
            auto addMoved = [&](I pin, Point pos, I orientation) {
                const Point offset = m.pinOffset(pin,orientation);
                box.add({pos.x+offset.x,pos.y+offset.y});
            };
            if (indexed) {
                Box moved;
                for (int j = firstA; j < u; ++j) moved.add(m.pinPosition(links[j],xy,orient));
                for (int j = firstB; j < v; ++j) moved.add(m.pinPosition(links[j],xy,orient));
                box = bounds[e];
                if (!box.removeExtrema(moved)) box = index.except(e,links,firstA,u,firstB,v);
                for (int j = firstA; j < u; ++j) addMoved(links[j],posA,toA.orient);
                for (int j = firstB; j < v; ++j) addMoved(links[j],posB,toB.orient);
            } else {
                for (I pin = m.ptr[e]; pin < m.ptr[e+1]; ++pin) {
                    I c = m.pins[pin];
                    if (c == a) addMoved(pin,posA,toA.orient);
                    else if (c == b) addMoved(pin,posB,toB.orient);
                    else box.add(m.pinPosition(pin,xy,orient));
                }
            }
            delta += (box.length()-bounds[e].length())*m.weight[e];
            changed.emplace_back(e,box);
        }
        if (delta >= -1e-7) return 0;
        if (m.cells[a].w != m.cells[b].w) {
            const Slot* slotA = legal.findSlot(a,toA);
            const Slot* slotB = legal.findSlot(b,toB);
            if (!slotA || !slotB) return 0;
            legal.change(a,p[a],false);
            legal.change(b,p[b],false);
            bool fitsB = legal.fits(b,*slotB,toB);
            if (fitsB) legal.change(b,toB,true);
            if (!fitsB || !legal.fits(a,*slotA,toA)) {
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
        refresh(a);
        refresh(b);
        return -delta;
    }

    void refresh(int cell) {
        const int end = incidence[cell+1];
        for (int j = incidence[cell]; j < end;) {
            const int first = j, e = edge[links[j]];
            do { ++j; } while (j < end && edge[links[j]] == e);
            index.refresh(e,links,first,j);
        }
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

// Probe occupied anchors near the exact single-cell minima. Different widths
// can exchange across rows when the free space around the anchors absorbs them.
double exchangeAcrossRows(Exchanges& swaps, const std::vector<int>& order,
                          const std::vector<std::array<Point,4>>& targets, double deadline) {
    if (now() >= deadline) return 0;
    const Model& m = swaps.m;
    const Legalizer& legal = swaps.legal;
    using Anchor = std::tuple<int,I,double>;
    auto owners = m.movable;
    std::vector<int> slotOf(m.cells.size());
    auto key = [&](int i) { return Anchor{m.cells[i].group,swaps.p[i].row,swaps.xy[i].x}; };
    std::sort(owners.begin(),owners.end(),[&](int a, int b) { return key(a) < key(b); });
    std::vector<Anchor> anchors;
    anchors.reserve(owners.size());
    for (int i : owners) {
        slotOf[i] = anchors.size();
        anchors.push_back(key(i));
    }
    double gain = 0;
    for (size_t k = 0; k < order.size(); ++k) {
        if ((k & 31) == 0 && now() >= deadline) break;
        const int a = order[k];
        if (swaps.incidence[a] == swaps.incidence[a+1]) continue;
        const Cell& c = m.cells[a];
        const auto& rows = legal.groups[c.group];
        std::array<std::pair<double,int>,3> options;
        options.fill({INFINITY,-1});
        for (int o = 0; o < 4; ++o) {
            if (!(legal.groupOrientations[c.group] & (1u << o))) continue;
            const Point t = targets[a][o];
            const int at = legal.around(rows,t.y);
            for (int j = std::max(0,at-4); j < std::min(int(rows.size()),at+4); ++j) {
                const int r = rows[j].row;
                if (r == swaps.p[a].row || (m.rows[r].orient&3) != o) continue;
                const int right = std::lower_bound(anchors.begin(),anchors.end(),
                                                    Anchor{c.group,r,t.x})-anchors.begin();
                for (int s = std::max(0,right-2); s < std::min(int(anchors.size()),right+2); ++s) {
                    const auto [group,row,x] = anchors[s];
                    if (group != c.group || row != r) continue;
                    const Cell& other = m.cells[owners[s]];
                    if (other.w == c.w || other.symmetry != c.symmetry) continue;
                    const std::pair<double,int> choice{
                        std::abs(x-t.x)+std::abs(m.rows[r].y-t.y)+std::abs(other.w-c.w),s};
                    auto insert = std::lower_bound(options.begin(),options.end(),choice);
                    if (insert == options.end()) continue;
                    std::move_backward(insert,options.end()-1,options.end());
                    *insert = choice;
                }
            }
        }
        for (auto [distance,s] : options) {
            if (s < 0) break;
            const int b = owners[s], from = slotOf[a];
            const double improvement = swaps.trySwap(a,b,swaps.p[b],swaps.p[a]);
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

// Permute a short strip of compatible cells and solve its common site translation.
struct RowWindows {
    struct WindowNet {
        int net;
        Box others;
        std::array<Box,3> own;
    };
    struct ShiftNet {
        int net;
        Box others;
        size_t first, last;
    };
    Exchanges& moves;
    std::vector<std::tuple<int,I,int>> pins;
    std::vector<WindowNet> nets;
    AxisCost translation;
    std::vector<ShiftNet> shiftNets;

    bool removePins(int e, size_t first, size_t last, const Box& moved,
                    Box& others, int& work) const {
        const auto& m = moves.m;
        work += 8+int(last-first);
        if (others.removeExtrema(moved)) return work <= 384;
        const bool indexed = moves.index.indexed(e);
        work += indexed ? 16+8*int(last-first) : m.ptr[e+1]-m.ptr[e];
        if (work > 384) return false;
        others = {};
        I head = m.ptr[e];
        auto addRange = [&](I end) {
            if (indexed) moves.index.addRange(e,head,end,others);
            else for (I k = head; k < end; ++k) others.add(m.pinPosition(k,moves.xy,moves.orient));
        };
        for (size_t k = first; k < last; ++k) {
            const I omit = std::get<1>(pins[k]);
            addRange(omit);
            head = omit+1;
        }
        addRange(m.ptr[e+1]);
        return true;
    }

    double tryWindow(std::array<int,3> cells, int count) {
        auto& [m, legal, p, xy, orient, bounds, incidence, edge, links, index, changed] = moves;
        const auto start = p[cells[0]];
        const Row& row = m.rows[start.row];
        const int group = m.cells[cells[0]].group;
        int pinCount = 0;
        std::array<I,3> widths{}, sites{};
        for (int j = 0; j < count; ++j) {
            const int i = cells[j];
            if (p[i].row != start.row || m.cells[i].group != group) return 0;
            pinCount += incidence[i+1]-incidence[i];
            widths[j] = ceilDiv(m.cells[i].w,row.p)+m.padL+m.padR;
            sites[j] = p[i].site;
        }
        if (!pinCount || pinCount > 64) return 0;
        const Slot* slot = legal.findSlot(cells[0],start);
        if (!slot) return 0;
        const I originalLeft = row.x+(sites[0]-m.padL)*row.p;
        const I originalRight = row.x+(sites[count-1]+m.padR)*row.p+m.cells[cells[count-1]].w;
        auto segment = std::upper_bound(slot->segments.begin(),slot->segments.end(),originalLeft,
                                        [](I x, const Range& r) { return x < r.first; });
        if (segment == slot->segments.begin() || std::prev(segment)->second < originalRight) return 0;
        const auto [segmentLeft,segmentRight] = *std::prev(segment);
        for (int slab = row.slab; slab < slot->endSlab; ++slab)
            if (!legal.geometry.base[slab].contains(originalLeft,originalRight)) return 0;

        pins.clear();
        for (int j = 0; j < count; ++j)
            for (int k = incidence[cells[j]]; k < incidence[cells[j]+1]; ++k)
                pins.emplace_back(edge[links[k]],links[k],j);
        std::sort(pins.begin(),pins.end());
        nets.clear();
        int work = 0;
        for (size_t first = 0; first < pins.size();) {
            const int e = std::get<0>(pins[first]);
            WindowNet net{e,bounds[e],{}};
            Box moved;
            size_t last = first;
            do {
                const auto [ignored,pin,j] = pins[last++];
                net.own[j].add(m.pinOffset(pin,start.orient));
                moved.add(m.pinPosition(pin,xy,orient));
            } while (last < pins.size() && std::get<0>(pins[last]) == e);
            if (!removePins(e,first,last,moved,net.others,work)) return 0;
            nets.push_back(net);
            first = last;
        }

        for (int j = 0; j < count; ++j) legal.change(cells[j],p[cells[j]],false);
        // A strip is confined to a common free interval in every supporting slab.
        I left = std::max(segmentLeft,originalLeft-8*row.p);
        I right = std::min(segmentRight,originalRight+8*row.p);
        for (int slab = row.slab; slab < slot->endSlab && left < right; ++slab) {
            const auto& intervals = legal.available[slab].intervals;
            auto it = intervals.upper_bound(originalLeft);
            if (it == intervals.begin() || std::prev(it)->second < originalRight) {
                right = left;
                break;
            }
            --it;
            left = std::max(left,it->first);
            right = std::min(right,it->second);
        }

        double bestDelta = 0;
        std::array<I,3> order{0,1,2}, best = sites;
        if (left < right) {
            const I minBase = ceilDiv(left-row.x,row.p)+m.padL;
            do {
                std::array<I,3> relative{};
                I next = 0;
                for (int k = 0; k < count; ++k) {
                    relative[order[k]] = next;
                    next += widths[order[k]];
                }
                const I maxBase = floorDiv(right-row.x-m.cells[cells[order[count-1]]].w,row.p)
                                  -m.padR-relative[order[count-1]];
                if (minBase > maxBase) continue;
                translation.reset();
                for (const auto& net : nets) {
                    if (net.others.empty()) continue;
                    Box own;
                    for (int j = 0; j < count; ++j)
                        own.merge(net.own[j].shifted({double(relative[j]*row.p),0}));
                    translation.add(net.others.xl-own.xl,net.others.xh-own.xh,m.weight[net.net]);
                }
                translation.finish(double(row.x+sites[0]*row.p));
                const double optimum = std::clamp((translation.minimum-row.x)/row.p,
                                                  double(minBase),double(maxBase));
                const I low = I(std::floor(optimum)), high = I(std::ceil(optimum));
                for (I base = low; base <= high; ++base) {
                    double delta = 0;
                    for (const auto& net : nets) {
                        Box box = net.others;
                        for (int j = 0; j < count; ++j)
                            box.merge(net.own[j].shifted({double(row.x+(relative[j]+base)*row.p),
                                                         double(row.y)}));
                        delta += (box.length()-bounds[net.net].length())*m.weight[net.net];
                    }
                    if (delta < bestDelta-1e-7) {
                        bestDelta = delta;
                        for (int j = 0; j < count; ++j) best[j] = base+relative[j];
                    }
                }
            } while (std::next_permutation(order.begin(),order.begin()+count));
        }

        for (int j = 0; j < count; ++j) {
            const int i = cells[j];
            p[i].site = best[j];
            xy[i] = m.position(p[i]);
            legal.change(i,p[i],true);
        }
        if (bestDelta < 0) {
            for (const auto& net : nets) bounds[net.net] = net.others;
            for (const auto& [net,pin,j] : pins)
                bounds[net].add(m.pinPosition(pin,xy,orient));
            for (int j = 0; j < count; ++j) moves.refresh(cells[j]);
        }
        return -bestDelta;
    }

    // Move a longer strip without changing its order or internal gaps.
    double tryShift(const int* cells, int count) {
        auto& [m, legal, p, xy, orient, bounds, incidence, edge, links, index, changed] = moves;
        const Placement start = p[cells[0]], end = p[cells[count-1]];
        if (start.row != end.row) return 0;
        const Row& row = m.rows[start.row];
        const int group = m.cells[cells[0]].group;
        const Slot* slot = legal.findSlot(cells[0],start);
        if (!slot) return 0;
        const I left = row.x+(start.site-m.padL)*row.p;
        const I right = row.x+(end.site+m.padR)*row.p+m.cells[cells[count-1]].w;
        const auto segment = std::upper_bound(slot->segments.begin(),slot->segments.end(),left,
            [](I x, const Range& r) { return x < r.first; });
        if (segment == slot->segments.begin() || std::prev(segment)->second < right) return 0;
        const auto [segmentLeft,segmentRight] = *std::prev(segment);
        bool canLeft = left-segmentLeft >= row.p, canRight = segmentRight-right >= row.p;
        for (int s = row.slab; s < slot->endSlab; ++s) {
            canLeft = canLeft && legal.available[s].contains(left-row.p,left);
            canRight = canRight && legal.available[s].contains(right,right+row.p);
        }
        if (!canLeft && !canRight) return 0;
        int pinCount = 0;
        for (int j = 0; j < count; ++j) {
            const int i = cells[j];
            if (m.cells[i].group != group) return 0;
            pinCount += incidence[i+1]-incidence[i];
        }
        if (!pinCount || pinCount > 96) return 0;
        pins.clear();
        for (int j = 0; j < count; ++j)
            for (int k = incidence[cells[j]]; k < incidence[cells[j]+1]; ++k)
                pins.emplace_back(edge[links[k]],links[k],j);
        std::sort(pins.begin(),pins.end());
        shiftNets.clear();
        translation.reset();
        int work = 0;
        for (size_t first = 0; first < pins.size();) {
            const int e = std::get<0>(pins[first]);
            ShiftNet net{e,bounds[e],first,first};
            Box moved;
            do {
                moved.add(m.pinPosition(std::get<1>(pins[net.last++]),xy,orient));
            } while (net.last < pins.size() && std::get<0>(pins[net.last]) == e);
            if (!removePins(e,first,net.last,moved,net.others,work)) return 0;
            if (!net.others.empty())
                translation.add(net.others.xl-moved.xl,net.others.xh-moved.xh,m.weight[e]);
            shiftNets.push_back(net);
            first = net.last;
        }
        translation.finish(0);
        const double wanted = translation.minimum/row.p;
        if ((wanted <= 0 || !canRight) && (wanted >= 0 || !canLeft)) return 0;
        for (int j = 0; j < count; ++j) legal.change(cells[j],p[cells[j]],false);
        I low = std::max(segmentLeft,left-8*row.p), high = std::min(segmentRight,right+8*row.p);
        for (int s = row.slab; s < slot->endSlab; ++s) {
            const auto& intervals = legal.available[s].intervals;
            auto it = intervals.upper_bound(left);
            if (it == intervals.begin() || std::prev(it)->second < right) {
                low = left;
                high = right;
                break;
            }
            --it;
            low = std::max(low,it->first);
            high = std::min(high,it->second);
        }
        const double optimum = std::clamp(wanted,double(ceilDiv(low-left,row.p)),
                                          double(floorDiv(high-right,row.p)));
        I best = 0;
        double bestDelta = 0;
        for (I step = I(std::floor(optimum)); step <= I(std::ceil(optimum)); ++step) {
            if (step == 0) continue;
            double delta = 0;
            for (const auto& net : shiftNets) {
                Box box = net.others;
                for (size_t k = net.first; k < net.last; ++k) {
                    const auto [e,pin,j] = pins[k];
                    const int cell = cells[j];
                    Placement shifted = p[cell];
                    shifted.site += step;
                    const Point pos = m.position(shifted), offset = m.pinOffset(pin,orient[cell]);
                    box.add({pos.x+offset.x,pos.y+offset.y});
                }
                delta += (box.length()-bounds[net.net].length())*m.weight[net.net];
            }
            if (delta < bestDelta-1e-7) { bestDelta = delta; best = step; }
        }
        for (int j = 0; j < count; ++j) {
            const int i = cells[j];
            p[i].site += best;
            xy[i] = m.position(p[i]);
            legal.change(i,p[i],true);
        }
        if (best) {
            for (const auto& net : shiftNets) bounds[net.net] = net.others;
            for (const auto& [net,pin,j] : pins) bounds[net].add(m.pinPosition(pin,xy,orient));
            for (int j = 0; j < count; ++j) moves.refresh(cells[j]);
        }
        return -bestDelta;
    }

    double sweep(std::vector<int>& cells, int pass, double deadline, bool shiftStrips) {
        if (now() >= deadline) return 0;
        const auto& p = moves.p;
        std::sort(cells.begin(),cells.end(),[&](int a, int b) {
            return std::tie(p[a].row,p[a].site) < std::tie(p[b].row,p[b].site);
        });
        double gain = 0;
        if (shiftStrips) {
            const int count = 4+4*(pass%4), stride = count/2;
            for (size_t k = (pass/4)%stride; k+count <= cells.size(); k += stride) {
                if (now() >= deadline) return gain;
                gain += tryShift(cells.data()+k,count);
            }
        }
        const int phase = pass % 5;
        const int count = phase < 3 ? 3 : 2;
        for (size_t k = phase % count; k+count <= cells.size(); k += count) {
            if (now() >= deadline) break;
            std::array<int,3> window{};
            std::copy_n(cells.begin()+k,count,window.begin());
            gain += tryWindow(window,count);
        }
        return gain;
    }
};

struct RefineTopology {
    std::vector<int> incidence, edge;
    std::vector<I> links;
    bool ready = false;

    void build(const Model& m, double deadline) {
        const int n = m.cells.size(), nets = m.weight.size();
        incidence.resize(n+1);
        edge.resize(m.pins.size());
        auto visit = [&](auto add) {
            for (int e = 0; e < nets; ++e) {
                if ((e & 255) == 0 && now() >= deadline) return false;
                if (m.ptr[e+1]-m.ptr[e] < 2 || m.weight[e] <= 0) continue;
                for (I k = m.ptr[e]; k < m.ptr[e+1]; ++k) {
                    if ((k & 4095) == 0 && now() >= deadline) return false;
                    const I i = m.pins[k];
                    if (i < n && m.cells[i].movable) add(i,k,e);
                }
            }
            return true;
        };
        if (!visit([&](I i, I, int) { ++incidence[i+1]; })) return;
        std::partial_sum(incidence.begin(),incidence.end(),incidence.begin());
        auto next = incidence;
        links.resize(next.back());
        ready = visit([&](I i, I k, int e) {
            edge[k] = e;
            links[next[i]++] = k;
        });
    }
};

int refine(const Model& m, Legalizer& legal, const RefineTopology& topology,
           std::vector<Placement>& p, double deadline, std::mt19937_64& rng,
           double& targetGain, bool useWindows, bool crossRows) {
    if (!topology.ready || m.movable.empty() || now() >= deadline) return 0;
    legal.reset();
    for (size_t k = 0; k < m.movable.size(); ++k) {
        if ((k & 255) == 0 && now() >= deadline) return 0;
        const int i = m.movable[k];
        legal.change(i,p[i],true);
    }
    std::vector<Point> xy;
    std::vector<I> orient;
    coordinates(m,p,xy,orient);
    const auto& [incidence,edge,links,ready] = topology;
    const int n = m.cells.size(), nets = m.weight.size();
    std::vector<Box> bounds(nets);
    for (int e = 0; e < nets; ++e) {
        if ((e & 255) == 0 && now() >= deadline) return 0;
        if (m.ptr[e+1]-m.ptr[e] < 2 || m.weight[e] <= 0) continue;
        for (I k = m.ptr[e]; k < m.ptr[e+1]; ++k) {
            if ((k & 4095) == 0 && now() >= deadline) return 0;
            bounds[e].add(m.pinPosition(k,xy,orient));
        }
    }
    std::vector<int> order = m.movable;
    std::vector<LocalNet> context;
    std::array<AxisCost,4> xCost, yCost;
    std::vector<int> candidates;
    std::vector<std::array<Point,4>> targets(n);
    NetBoxIndex netIndex(m,xy,orient,deadline);
    if (now() >= deadline) return 0;
    Exchanges swaps{m,legal,p,xy,orient,bounds,incidence,edge,links,netIndex,{}};
    RowWindows windows{swaps,{},{},{},{}};
    std::vector<int> rowOrder;
    if (useWindows) rowOrder = m.movable;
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
                const int first = j;
                int e = edge[links[j]];
                LocalNet local{e,bounds[e],{}};
                Box own;
                do {
                    if ((j & 4095) == 0 && now() >= deadline) return completed;
                    I k = links[j++];
                    for (int o = 0; o < 4; ++o)
                        if (mask & (1u << o)) local.own[o].add(m.pinOffset(k,o));
                    own.add(m.pinPosition(k,xy,orient));
                } while (j < end && edge[links[j]] == e);
                Box& b = local.others;
                if (!b.removeExtrema(own)) {
                    if (netIndex.indexed(e)) b = netIndex.except(e,links,first,j);
                    else {
                        b = {};
                        for (I k = m.ptr[e]; k < m.ptr[e+1]; ++k)
                            if (m.pins[k] != i) b.add(m.pinPosition(k,xy,orient));
                    }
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
                swaps.refresh(i);
            }
            legal.change(i,p[i],true);
        }
        if (pass < 12 && (pass < 2 || accepted > 0))
            gain += exchangeNeighbors(swaps,pass%3!=1,deadline);
        if (targeted) {
            double improvement = exchangeTowardTargets(swaps,order,targets,deadline);
            if (crossRows) improvement += exchangeAcrossRows(swaps,order,targets,deadline);
            targetGain += improvement;
            gain += improvement;
        }
        if (useWindows) gain += windows.sweep(rowOrder,pass,deadline,crossRows);
        ++completed;
        if ((!useWindows || pass >= 4) && (gain == 0 || (pass >= 3 && gain < 1))) break;
    }
    return completed;
}

bool perturbLayout(const Model& m, std::vector<Placement>& p, std::mt19937_64& rng,
                   int attempt, double deadline) {
    auto order = m.movable;
    auto shape = [&](int i) {
        const Cell& c = m.cells[i];
        return std::make_tuple(c.group,c.w,c.symmetry);
    };
    std::sort(order.begin(),order.end(),[&](int a, int b) {
        if (shape(a) != shape(b)) return shape(a) < shape(b);
        return std::tie(p[a].row,p[a].site) < std::tie(p[b].row,p[b].site);
    });
    if (now() >= deadline || order.size() < 2) return false;
    std::uniform_int_distribution<size_t> start(0,order.size()-2), step(1,2+attempt%7);
    int changed = 0;
    const int count = 2+attempt%8;
    for (int probe = 0; probe < 8*count && changed < count; ++probe) {
        size_t a = start(rng), b = std::min(a+step(rng),order.size()-1);
        if (shape(order[a]) != shape(order[b])) continue;
        std::swap(p[order[a]],p[order[b]]);
        ++changed;
    }
    return changed > 0;
}

// Use short-net connectivity to order cells along the footprint of a legal seed.
bool graphSeed(const Model& m, const LegalGeometry& geometry, std::vector<Placement>& p,
               double deadline, bool spatial = false, bool relocate = false) {
    std::vector<std::vector<int>> neighbors(m.cells.size());
    for (size_t e = 0; e+1 < m.ptr.size(); ++e) {
        if ((e & 255) == 0 && now() >= deadline) return false;
        const I first = m.ptr[e], last = m.ptr[e+1];
        if (last-first < 2 || last-first > 8 || m.weight[e] <= 0) continue;
        for (I k = first; k < last; ++k) {
            const I i = m.pins[k];
            if (i >= I(m.cells.size()) || !m.cells[i].movable) continue;
            for (I l = k+1; l < last; ++l) {
                const I j = m.pins[l];
                if (i == j || j >= I(m.cells.size()) || !m.cells[j].movable) continue;
                neighbors[i].push_back(j);
                neighbors[j].push_back(i);
            }
        }
    }
    auto roots = m.movable;
    std::stable_sort(roots.begin(),roots.end(),[&](int a, int b) {
        return neighbors[a].size() < neighbors[b].size();
    });
    if (roots.empty() || neighbors[roots.back()].empty() || now() >= deadline) return false;
    std::vector<int> walk, stack;
    std::vector<unsigned char> seen(m.cells.size());
    walk.reserve(roots.size());
    for (int root : roots) {
        if (seen[root] || neighbors[root].empty()) continue;
        stack.push_back(root);
        seen[root] = true;
        while (!stack.empty()) {
            if ((walk.size() & 255) == 0 && now() >= deadline) return false;
            int i = stack.back();
            stack.pop_back();
            walk.push_back(i);
            for (int j : neighbors[i]) {
                if (seen[j]) continue;
                seen[j] = true;
                stack.push_back(j);
            }
        }
    }
    for (int i : roots)
        if (!seen[i]) walk.push_back(i);

    std::vector<unsigned char> reverseRow(m.rows.size());
    bool reverse = false;
    I lastY = std::numeric_limits<I>::min();
    for (int r : geometry.sortedRows) {
        if (m.rows[r].y != lastY) reverse = !reverse;
        lastY = m.rows[r].y;
        reverseRow[r] = reverse;
    }
    auto shape = [&](int i) {
        const Cell& c = m.cells[i];
        return std::make_tuple(c.group,c.w,c.symmetry);
    };
    std::stable_sort(walk.begin(),walk.end(),[&](int a, int b) { return shape(a) < shape(b); });
    auto locations = m.movable;
    std::sort(locations.begin(),locations.end(),[&](int a, int b) {
        if (shape(a) != shape(b)) return shape(a) < shape(b);
        const Row& ra = m.rows[p[a].row];
        const Row& rb = m.rows[p[b].row];
        if (ra.y != rb.y) return ra.y < rb.y;
        const I xa = ra.x+p[a].site*ra.p, xb = rb.x+p[b].site*rb.p;
        return reverseRow[p[a].row] ? xa > xb : xa < xb;
    });
    if (spatial) {
        std::vector<Point> xy(m.cells.size());
        std::vector<uint32_t> code(m.cells.size());
        const double span = std::max<I>(1,std::max(m.bounds.x1-m.bounds.x0,m.bounds.y1-m.bounds.y0));
        auto interleave = [](uint32_t bits) {
            bits = (bits | (bits << 8)) & 0x00ff00ff;
            bits = (bits | (bits << 4)) & 0x0f0f0f0f;
            bits = (bits | (bits << 2)) & 0x33333333;
            return (bits | (bits << 1)) & 0x55555555;
        };
        for (int i : locations) {
            xy[i] = m.position(p[i]);
            uint32_t x = uint32_t(std::clamp(65535*(xy[i].x-m.bounds.x0)/span,0.0,65535.0));
            uint32_t y = uint32_t(std::clamp(65535*(xy[i].y-m.bounds.y0)/span,0.0,65535.0));
            code[i] = interleave(x) | (interleave(y) << 1);
        }
        auto distance = [&](int a, int b) {
            return std::abs(xy[a].x-xy[b].x)+std::abs(xy[a].y-xy[b].y);
        };
        auto length = [&](size_t first, size_t last) {
            double total = distance(locations[first],locations[last-1]);
            for (size_t j = first+1; j < last; ++j) total += distance(locations[j-1],locations[j]);
            return total;
        };
        for (size_t first = 0; first < locations.size();) {
            if (now() >= deadline) return false;
            size_t last = first+1;
            while (last < locations.size() && shape(locations[last]) == shape(locations[first])) ++last;
            if (last-first >= 4) {
                const double serpentine = length(first,last);
                const std::vector<int> saved(locations.begin()+first,locations.begin()+last);
                std::stable_sort(locations.begin()+first,locations.begin()+last,
                                 [&](int a, int b) { return code[a] < code[b]; });
                if (length(first,last) >= serpentine)
                    std::copy(saved.begin(),saved.end(),locations.begin()+first);
                // Locally reconnect two tour edges to reduce crossings and jumps.
                for (int pass = 0; pass < 4; ++pass) {
                    bool changed = false;
                    for (size_t i = first; i+1 < last; ++i) {
                        if ((i & 127) == 0 && now() >= deadline) return false;
                        const int a = locations[i == first ? last-1 : i-1], b = locations[i];
                        const double old = distance(a,b);
                        size_t best = i;
                        double gain = 0;
                        const size_t end = std::min(i+33,last-size_t(i == first));
                        for (size_t j = i+1; j < end; ++j) {
                            const int c = locations[j], d = locations[j+1 == last ? first : j+1];
                            const double change = old+distance(c,d)-distance(a,c)-distance(b,d);
                            if (change > gain) { gain = change; best = j; }
                        }
                        if (best > i) {
                            std::reverse(locations.begin()+i,locations.begin()+best+1);
                            changed = true;
                        }
                    }
                    if (!changed) break;
                }
                if (relocate) {
                    // Move short segments between nearby tour edges. This can
                    // escape tours where reversing two edges alone stalls.
                    for (int pass = 0; pass < 4; ++pass) {
                        bool changed = false;
                        for (size_t i = first+1; i+1 < last; ++i) {
                            if ((i & 63) == 0 && now() >= deadline) return false;
                            size_t best = i, count = 0;
                            double gain = 0;
                            const int prev = locations[i-1], head = locations[i];
                            for (size_t n = 1; n <= 3 && i+n < last; ++n) {
                                const int tail = locations[i+n-1], next = locations[i+n];
                                const double removed = distance(prev,head)+distance(tail,next)-distance(prev,next);
                                const size_t lo = i-first > 48 ? i-48 : first;
                                for (size_t j = lo; j < std::min(i+49,last); ++j) {
                                    if (j >= i-1 && j < i+n) continue;
                                    const int a = locations[j], b = locations[j+1 == last ? first : j+1];
                                    const double change = removed+distance(a,b)-distance(a,head)-distance(tail,b);
                                    if (change > gain) { gain = change; best = j; count = n; }
                                }
                            }
                            if (count == 0) continue;
                            if (best < i)
                                std::rotate(locations.begin()+best+1,locations.begin()+i,locations.begin()+i+count);
                            else
                                std::rotate(locations.begin()+i,locations.begin()+i+count,locations.begin()+best+1);
                            changed = true;
                        }
                        if (!changed) break;
                    }
                }
            }
            first = last;
        }
    }
    if (now() >= deadline) return false;
    const auto seed = p;
    for (size_t j = 0; j < walk.size(); ++j) p[walk[j]] = seed[locations[j]];
    return true;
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
#ifdef TIER3_DIAGNOSTICS
        if (argc != 6)
            throw std::runtime_error("expected output, seconds, seed, start time and diagnostic path");
        const char* diag = argv[5];
#else
        if (argc != 5) throw std::runtime_error("expected output, seconds, seed and start time");
#endif
        std::ios::sync_with_stdio(false);
        std::cin.tie(nullptr);
        const double started = std::stod(argv[4]), budget = std::max(0.001,std::stod(argv[2]));
        const double hard = started+budget-std::min(1.0,0.08*budget);
        std::mt19937_64 rng(std::stoull(argv[3]));
        Model m;
        const double loaded = now();
        const double work = std::max(0.0,hard-loaded);
        const double legalStart = now();
        LegalGeometry geometry(m);
        Legalizer legal(geometry);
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
        const double fallbackScoreStart = now();
        double best = feasible ? hpwl(m,solution) : INFINITY;
        const double fallbackScoreTime = now()-fallbackScoreStart;

        const double gpStart = now();
        struct Checkpoint {
            std::vector<Placement> layout;
            double score = INFINITY, final = INFINITY;
            bool fromTarget = false;
            double targetGain = 0, packTime = 0, refineTime = 0;
            double validationTime = 0;
            int sweeps = 0;
        };
        struct Candidate : Checkpoint {
            GlobalResult gp;
#ifdef TIER3_DIAGNOSTICS
            std::vector<Placement> firstLegal;
            double firstLegalHpwl = -1;
#endif
        };
        Candidate primary, alternate, banded, clusteredPrimary, clusteredAlternate;
        if (feasible) primary.layout.swap(solution);
        primary.score = primary.final = best;
        primary.validationTime = legalTime+fallbackScoreTime;
        const int threads = std::min(8,omp_get_max_threads());
        const bool compete = threads >= 2 && m.movable.size() > 1 && now() < loaded+0.53*work;
        const int primaryLanes = compete ? (threads+1)/2 : threads;
        const int alternateLanes = std::max(1,threads/2);
        std::mt19937_64 alternateRng = rng;
        const double gpDeadline = loaded+0.59*work;
        auto place = [&](Candidate& candidate, const Legalizer& workspace,
                         std::mt19937_64& random, int lanes, bool capacityAware) {
            if (now() < gpDeadline && m.movable.size() > 1)
                candidate.gp = globalPlace(m,workspace,gpDeadline,random,lanes,capacityAware);
            else {
                candidate.gp.target = original;
                candidate.gp.length = feasible ? best : hpwl(m,original,originalOrient);
            }
        };
        if (compete) {
            auto alternateRun = std::async(std::launch::async,[&] {
                place(alternate,legal,alternateRng,alternateLanes,true);
            });
            place(primary,legal,rng,primaryLanes,false);
            alternateRun.get();
        } else {
            place(primary,legal,rng,primaryLanes,false);
        }
        const double gpTime = now()-gpStart;
        const double legalAgain = now();
        RefineTopology topology;
        topology.build(m,loaded+0.78*work);

        auto checkScore = [&](Legalizer& workspace, const std::vector<Placement>& packed,
                              double deadline, double& validationTime) {
            const double validationStart = now();
            if (!checkLayout(m,workspace,packed,deadline)) return double(INFINITY);
            const double score = hpwl(m,packed,deadline);
            validationTime = now()-validationStart;
            return score;
        };
        auto recordPack = [&](Candidate& candidate, Legalizer& workspace,
                              std::vector<Placement>& packed) {
            double validationTime = 0;
            const double score = checkScore(workspace,packed,hard,validationTime);
            if (!std::isfinite(score)) return;
#ifdef TIER3_DIAGNOSTICS
            if (candidate.firstLegal.empty()) {
                candidate.firstLegal = packed;
                candidate.firstLegalHpwl = score;
            }
#endif
            if (score < candidate.score) {
                candidate.score = candidate.final = score;
                candidate.validationTime = validationTime;
                candidate.layout.swap(packed);
                candidate.fromTarget = true;
            }
        };
        auto tryPack = [&](Candidate& candidate, Legalizer& workspace, int mode, double deadline,
                           std::mt19937_64& random, std::vector<Placement>& packed) {
            if (workspace.pack(candidate.gp.target,packed,mode,deadline,random))
                recordPack(candidate,workspace,packed);
        };
        auto packPrimary = [&] {
            const std::array<int,8> modes{1,2,4,5,6,3,6,3};
            for (size_t attempt = 0; attempt < modes.size(); ++attempt) {
                const int mode = modes[attempt];
                const double t = now();
                const bool haveLayout = std::isfinite(primary.score);
                const double deadline = haveLayout ? loaded+0.78*work
                                      : t+(hard-t)*std::min(1.0,2.0/(modes.size()-attempt));
                if (t >= deadline || (haveLayout && mode >= 3)) break;
                tryPack(primary,legal,mode,deadline,rng,trial);
            }
        };
        auto packAlternate = [&](Legalizer& workspace) {
            std::vector<Placement> packed;
            const double stop = loaded+0.78*work;
            for (int mode : {7,1,2}) {
                const double t = now();
                if (t >= stop) break;
                const double deadline = mode == 7 ? t+0.55*(stop-t) : stop;
                tryPack(alternate,workspace,mode,deadline,alternateRng,packed);
            }
        };
        auto improve = [&](Checkpoint& candidate, Legalizer& workspace, std::mt19937_64& random,
                           bool useWindows, bool crossRows = false, bool restart = false) {
            if (!std::isfinite(candidate.final) || !topology.ready) return;
            const double validationReserve = std::min(0.12*work,0.002+4*candidate.validationTime);
            const double stop = hard-validationReserve;
            const double beginning = now();
            if (beginning >= stop) return;
            auto refined = candidate.layout;
            candidate.sweeps = refine(m,workspace,topology,refined,stop,random,
                                      candidate.targetGain,useWindows,crossRows);
            const double score = hpwl(m,refined,hard);
            if (score <= candidate.score && checkLayout(m,workspace,refined,hard)) {
                candidate.layout.swap(refined);
                candidate.final = score;
            } else {
                candidate.targetGain = 0;
            }
            double runTime = now()-beginning;
            for (int attempt = 0; restart && attempt < 24 && now()+1.5*runTime < stop; ++attempt) {
                const double began = now();
                refined = candidate.layout;
                if (!perturbLayout(m,refined,random,attempt,stop)) break;
                double gain = 0;
                const int sweeps = refine(m,workspace,topology,refined,stop,random,gain,useWindows,crossRows);
                const double trialScore = hpwl(m,refined,hard);
                if (trialScore < candidate.final && checkLayout(m,workspace,refined,hard)) {
                    candidate.layout.swap(refined);
                    candidate.final = trialScore;
                    candidate.sweeps = sweeps;
                    candidate.targetGain = gain;
                }
                runTime = now()-began;
            }
        };
        auto finishClusters = [&](Candidate& candidate, const GlobalResult& gp,
                                  std::mt19937_64 random, bool routeGraph) {
            std::vector<Placement> packed;
            Legalizer workspace(geometry);
            const double stop = loaded+0.78*work;
            const bool sparse = routeGraph && m.pins.size() <= 8*m.movable.size();
            const double startedPacking = now();
            const double clusterStop = sparse ? startedPacking+0.7*(stop-startedPacking) : stop;
            const bool complete = packClusters(geometry,gp.target,packed,clusterStop,!routeGraph) ||
                                  (sparse && workspace.pack(gp.target,packed,7,stop,random));
            if (!complete && !sparse) return;
            candidate.gp = gp;
            if (complete) recordPack(candidate,workspace,packed);
            const double began = now();
            candidate.packTime = began-legalAgain;
            if (sparse && began < hard) {
                const double routeStop = began+0.20*(hard-began);
                auto tryRoute = [&](std::vector<Placement>& routed, bool fromTarget, double deadline, bool relocate) {
                    if (!graphSeed(m,geometry,routed,deadline,true,relocate)) return;
                    double validationTime = 0;
                    const double score = checkScore(workspace,routed,deadline,validationTime);
                    if (score < candidate.score) {
                        candidate.layout.swap(routed);
                        candidate.score = candidate.final = score;
                        candidate.validationTime = validationTime;
                        candidate.fromTarget = fromTarget;
                    }
                };
                if (std::isfinite(candidate.score)) {
                    auto routed = candidate.layout;
                    tryRoute(routed,true,began+0.5*(routeStop-began),false);
                }
                const double compactStop = std::min(stop,routeStop);
                if (now() < compactStop && workspace.pack(gp.target,packed,0,compactStop,random)) {
                    auto routed = packed;
                    tryRoute(routed,false,routeStop,false);
                    if (now() < routeStop) tryRoute(packed,false,routeStop,true);
                }
            }
            improve(candidate,workspace,random,true,!routeGraph,true);
            candidate.refineTime = now()-began;
        };
        auto finish = [&](Candidate& candidate, Legalizer& workspace, std::mt19937_64& random,
                          bool runWindows, bool runGraph) {
            const double began = now();
            candidate.packTime = began-legalAgain;
            if (runWindows && std::isfinite(candidate.score) && hard-began > 0.03*work) {
                std::future<Checkpoint> graphRun;
                if (runGraph && m.pins.size() <= 8*m.movable.size()) {
                    graphRun = std::async(std::launch::async,
                        [&, graph = Checkpoint(candidate), graphRandom = random]() mutable {
                            const double stop = began+0.35*(hard-began);
                            if (!graphSeed(m,geometry,graph.layout,stop)) return graph;
                            Legalizer graphWorkspace(geometry);
                            graph.score = graph.final = checkScore(graphWorkspace,graph.layout,
                                                                   stop,graph.validationTime);
                            improve(graph,graphWorkspace,graphRandom,true,false,true);
                            return graph;
                        });
                }
                auto windowRun = std::async(std::launch::async,
                    [&, window = Checkpoint(candidate), windowRandom = random]() mutable {
                        Legalizer windowWorkspace(geometry);
                        improve(window,windowWorkspace,windowRandom,true);
                        return window;
                    });
                improve(candidate,workspace,random,false);
                Checkpoint window = windowRun.get();
                if (window.final < candidate.final)
                    static_cast<Checkpoint&>(candidate) = std::move(window);
                if (graphRun.valid()) {
                    Checkpoint graph = graphRun.get();
                    if (graph.final < candidate.final)
                        static_cast<Checkpoint&>(candidate) = std::move(graph);
                }
            } else {
                improve(candidate,workspace,random,false);
            }
            candidate.refineTime = now()-began;
        };
        if (compete) {
            std::future<void> clusteredPrimaryRun, clusteredAlternateRun;
            if (threads >= 7 && now() < loaded+0.78*work)
                clusteredPrimaryRun = std::async(std::launch::async,finishClusters,
                                                std::ref(clusteredPrimary),std::cref(primary.gp),rng,false);
            if (threads >= 8 && now() < loaded+0.78*work)
                clusteredAlternateRun = std::async(std::launch::async,finishClusters,
                                                  std::ref(clusteredAlternate),std::cref(alternate.gp),
                                                  alternateRng,true);
            std::future<void> bandedRun;
            if (threads >= 5 && now() < loaded+0.78*work) {
                bandedRun = std::async(std::launch::async,[&, bandedRandom = alternateRng]() mutable {
                    Legalizer workspace(geometry);
                    banded.gp = alternate.gp;
                    std::vector<Placement> packed;
                    tryPack(banded,workspace,Legalizer::bandedTarget,loaded+0.78*work,
                            bandedRandom,packed);
                    const double began = now();
                    banded.packTime = began-legalAgain;
                    improve(banded,workspace,bandedRandom,true,true,true);
                    banded.refineTime = now()-began;
                });
            }
            auto alternateRun = std::async(std::launch::async,[&] {
                Legalizer workspace(geometry);
                packAlternate(workspace);
                finish(alternate,workspace,alternateRng,threads >= 4,false);
            });
            packPrimary();
            finish(primary,legal,rng,threads >= 3,threads >= 6);
            alternateRun.get();
            if (bandedRun.valid()) bandedRun.get();
            if (clusteredPrimaryRun.valid()) clusteredPrimaryRun.get();
            if (clusteredAlternateRun.valid()) clusteredAlternateRun.get();
        } else {
            packPrimary();
            finish(primary,legal,rng,false,false);
        }
        const Candidate* bestCandidate = &primary;
        for (const Candidate* candidate : {&alternate,&banded,&clusteredPrimary,&clusteredAlternate})
            if (candidate->final < bestCandidate->final) bestCandidate = candidate;
        const Candidate& winner = *bestCandidate;
        if (!std::isfinite(winner.final))
            throw std::runtime_error("no complete legal packing found within the time limit");
        legalTime += winner.packTime;
        const auto& gp = winner.gp;
        const double saveStart = now();
        save(argv[1],winner.layout);
        std::cout << std::setprecision(12) << "[PROFILE] io_s=" << (loaded-started+now()-saveStart)
                  << " global_s=" << gpTime << " legal_s=" << legalTime << " refine_s=" << winner.refineTime
                  << " gp_hpwl=" << gp.length << " lg_hpwl=" << winner.score << " final_hpwl=" << winner.final
                  << " overflow=" << gp.overflow << " iterations=" << gp.iterations
                  << " ms_per_iter=" << (gp.iterations ? 1000*gpTime/gp.iterations : 0)
                  << " scales=" << gp.scales << " target_swap_gain=" << winner.targetGain
                  << " refine_sweeps=" << winner.sweeps << '\n';
#ifdef TIER3_DIAGNOSTICS
        {
            std::ofstream snapshot(diag, std::ios::binary);
            const I n = static_cast<I>(m.cells.size());
            const auto& firstLegal = winner.firstLegal;
            const I paired = !firstLegal.empty();
            const I origin = winner.fromTarget;
            const I optimized = gp.iterations > 0;
            const I header[] = {n, paired, origin, optimized};
            const double hpwls[] = {gp.length, winner.firstLegalHpwl, winner.score};
            snapshot.write(reinterpret_cast<const char*>(header), sizeof(header));
            snapshot.write(reinterpret_cast<const char*>(hpwls), sizeof(hpwls));
            for (const Point& position : gp.target) {
                const double xy[] = {position.x, position.y};
                snapshot.write(reinterpret_cast<const char*>(xy), sizeof(xy));
            }
            if (paired) {
                for (size_t i = 0; i < firstLegal.size(); ++i) {
                    const Placement& placed = firstLegal[i];
                    const Point& predicted = gp.target[i];
                    double xy[] = {predicted.x, predicted.y};
                    if (placed.row >= 0) {
                        const Row& row = m.rows[placed.row];
                        xy[0] = row.x + placed.site * row.p;
                        xy[1] = row.y;
                    }
                    snapshot.write(reinterpret_cast<const char*>(xy), sizeof(xy));
                }
            }
            snapshot.close();
            if (!snapshot) throw std::runtime_error("failed to save diagnostic");
        }

#endif
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
