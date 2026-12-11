#include "cgraph.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <tuple>

#include "delaunay.hpp"

namespace tofu {

bool parseCgRule(const std::string& s, CgRule& r) {
    if (s == "tofu") r = CgRule::Tofu;
    else if (s == "ufo") r = CgRule::Ufo;
    else return false;
    return true;
}

const char* cgRuleName(CgRule r) { return r == CgRule::Tofu ? "tofu" : "ufo"; }

namespace {

bool firstAlong(Axis axis, const Rect& a, const Rect& b, bool aBeforeB) {
    double ca = axis == Axis::H ? a.cx() : a.cy();
    double cb = axis == Axis::H ? b.cx() : b.cy();
    return ca < cb || (ca == cb && aBeforeB);
}

bool contains(const Rect& outer, const Rect& inner) {
    return inner.x >= outer.x && inner.x1() <= outer.x1() && inner.y >= outer.y && inner.y1() <= outer.y1();
}

Axis centreRule(const Rect& a, const Rect& b) {
    return std::fabs(a.cx() - b.cx()) >= std::fabs(a.cy() - b.cy()) ? Axis::H : Axis::V;
}

}  // namespace

Relation relate(const Rect& a, const Rect& b, bool aBeforeB, CgRule rule) {
    double ox = overlapLen(a.x, a.x1(), b.x, b.x1());
    double oy = overlapLen(a.y, a.y1(), b.y, b.y1());
    Axis axis;
    if (rule == CgRule::Tofu) {
        if (contains(a, b) || contains(b, a)) {
            // move the inner module out of the outer one along the shortest way
            const Rect& I = contains(a, b) ? b : a;
            const Rect& O = contains(a, b) ? a : b;
            double left = I.x1() - O.x, right = O.x1() - I.x, down = I.y1() - O.y, up = O.y1() - I.y;
            axis = std::min(left, right) <= std::min(down, up) ? Axis::H : Axis::V;
        } else if (ox <= 0 && oy <= 0) {
            axis = centreRule(a, b);  // diagonal: rule of [5]
        } else {
            axis = oy >= ox ? Axis::H : Axis::V;
        }
    } else {
        if (ox > 0 && oy > 0) axis = oy > ox ? Axis::V : Axis::H;  // [5], TOFU Fig. 2b
        else axis = centreRule(a, b);                               // [5], TOFU Fig. 2a
    }
    // The escape direction of the containment case coincides with the centre order
    // (left shorter than right <=> inner centre left of outer centre), so using the centre
    // order everywhere is the same rule and keeps the graphs acyclic.
    return {axis, firstAlong(axis, a, b, aBeforeB)};
}

void ConstraintGraph::addEdge(Axis a, int from, int to) {
    if (a == Axis::H) {
        succH[from].push_back(to);
        predH[to].push_back(from);
    } else {
        succV[from].push_back(to);
        predV[to].push_back(from);
    }
}

size_t ConstraintGraph::numEdges() const {
    size_t e = 0;
    for (int i = 0; i < n; ++i) e += succH[i].size() + succV[i].size();
    return e;
}

namespace {

// Transitive closure of one DAG: fwd(u) = nodes reachable from u, bwd(v) = nodes reaching v.
struct Closure {
    BitMatrix fwd, bwd;
    explicit Closure(int n) : fwd(n), bwd(n) {}

    void build(const std::vector<std::vector<int>>& succ, const std::vector<std::vector<int>>& pred,
               const std::vector<int>& order) {
        int W = fwd.words();
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            int u = *it;
            for (int v : succ[u]) {
                uint64_t* fu = fwd.row(u);
                const uint64_t* fv = fwd.row(v);
                for (int k = 0; k < W; ++k) fu[k] |= fv[k];
                fwd.set(u, v);
            }
        }
        for (int v : order) {
            for (int u : pred[v]) {
                uint64_t* bv = bwd.row(v);
                const uint64_t* bu = bwd.row(u);
                for (int k = 0; k < W; ++k) bv[k] |= bu[k];
                bwd.set(v, u);
            }
        }
    }

    // Updates the closure for a new edge u -> v.
    void add(int u, int v) {
        int W = fwd.words();
        std::vector<uint64_t> newF(fwd.row(v), fwd.row(v) + W), newB(bwd.row(u), bwd.row(u) + W);
        newF[v >> 6] |= 1ULL << (v & 63);
        newB[u >> 6] |= 1ULL << (u & 63);
        for (int k = 0; k < W; ++k)
            for (uint64_t bits = newB[k]; bits; bits &= bits - 1) {
                int a = k * 64 + __builtin_ctzll(bits);
                uint64_t* fa = fwd.row(a);
                for (int q = 0; q < W; ++q) fa[q] |= newF[q];
            }
        for (int k = 0; k < W; ++k)
            for (uint64_t bits = newF[k]; bits; bits &= bits - 1) {
                int b = k * 64 + __builtin_ctzll(bits);
                uint64_t* bb = bwd.row(b);
                for (int q = 0; q < W; ++q) bb[q] |= newB[q];
            }
    }
};

}  // namespace

ConstraintGraph buildConstraintGraph(const std::vector<Rect>& rects, CgRule rule, CgStats* stats) {
    auto t0 = std::chrono::steady_clock::now();
    const int n = static_cast<int>(rects.size());
    ConstraintGraph g;
    g.n = n;
    g.succH.assign(n, {});
    g.succV.assign(n, {});
    g.predH.assign(n, {});
    g.predV.assign(n, {});
    std::vector<double> cx(n), cy(n);
    for (int i = 0; i < n; ++i) {
        cx[i] = rects[i].cx();
        cy[i] = rects[i].cy();
    }
    g.orderH.resize(n);
    g.orderV.resize(n);
    for (int i = 0; i < n; ++i) g.orderH[i] = g.orderV[i] = i;
    std::sort(g.orderH.begin(), g.orderH.end(), [&](int a, int b) { return std::tie(cx[a], a) < std::tie(cx[b], b); });
    std::sort(g.orderV.begin(), g.orderV.end(), [&](int a, int b) { return std::tie(cy[a], a) < std::tie(cy[b], b); });

    auto addRelated = [&](int i, int j) {
        Relation r = relate(rects[i], rects[j], i < j, rule);
        if (r.aFirst) g.addEdge(r.axis, i, j);
        else g.addEdge(r.axis, j, i);
        return r;
    };

    // 1. Delaunay neighbours
    auto dt = delaunayEdges(cx, cy);
    for (auto [i, j] : dt) addRelated(i, j);

    // 2. completion: relate every pair left unrelated by the closure
    Closure ch(n), cv(n);
    ch.build(g.succH, g.predH, g.orderH);
    cv.build(g.succV, g.predV, g.orderV);
    auto related = [&](int i, int j) {
        return ch.fwd.get(i, j) || ch.fwd.get(j, i) || cv.fwd.get(i, j) || cv.fwd.get(j, i);
    };
    std::vector<std::tuple<double, int, int>> cand;
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j)
            if (!related(i, j)) {
                double dx = cx[i] - cx[j], dy = cy[i] - cy[j];
                cand.emplace_back(dx * dx + dy * dy, i, j);
            }
    std::sort(cand.begin(), cand.end());
    size_t added = 0;
    for (auto& [d2, i, j] : cand) {
        (void)d2;
        if (related(i, j)) continue;
        Relation r = addRelated(i, j);
        int from = r.aFirst ? i : j, to = r.aFirst ? j : i;
        (r.axis == Axis::H ? ch : cv).add(from, to);
        ++added;
    }

    // 3. transitive reduction: drop u -> v if another successor of u reaches v. The
    //    constraints implied by the remaining edges are the same (so are longest paths and
    //    slacks), but solvers get far fewer rows.
    size_t removed = 0;
    auto reduce = [&](std::vector<std::vector<int>>& succ, std::vector<std::vector<int>>& pred, const Closure& c) {
        for (int u = 0; u < n; ++u) {
            auto& S = succ[u];
            std::sort(S.begin(), S.end());
            S.erase(std::unique(S.begin(), S.end()), S.end());
            std::vector<int> keep;
            for (int v : S) {
                bool implied = false;
                for (int t : S)
                    if (t != v && c.fwd.get(t, v)) { implied = true; break; }
                if (!implied) keep.push_back(v);
            }
            removed += S.size() - keep.size();
            S = keep;
        }
        for (auto& P : pred) P.clear();
        for (int u = 0; u < n; ++u)
            for (int v : succ[u]) pred[v].push_back(u);
    };
    reduce(g.succH, g.predH, ch);
    reduce(g.succV, g.predV, cv);

    if (stats) {
        stats->dtEdges = dt.size();
        stats->addedEdges = added;
        stats->removedEdges = removed;
        stats->edgesH = stats->edgesV = 0;
        for (int i = 0; i < n; ++i) {
            stats->edgesH += g.succH[i].size();
            stats->edgesV += g.succV[i].size();
        }
        stats->seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    }
    return g;
}

}  // namespace tofu
