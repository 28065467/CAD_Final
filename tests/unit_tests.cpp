// Unit tests of the legalization building blocks (build: make unittest).
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <set>
#include <string>

#include "../src/cgraph.hpp"
#include "../src/delaunay.hpp"
#include "../src/evaluate.hpp"
#include "../src/lagrange.hpp"
#include "../src/legalize.hpp"
#include "../src/reallocate.hpp"
#include "../src/whitespace.hpp"

using namespace tofu;

static int checks = 0, failures = 0;
#define CHECK(cond, ...)                                  \
    do {                                                  \
        ++checks;                                         \
        if (!(cond)) {                                    \
            ++failures;                                   \
            std::printf("  FAIL %s:%d: ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__);                     \
            std::printf("\n");                            \
        }                                                 \
    } while (0)

static void testRelate() {
    std::printf("[relate] paper Fig. 2 and containment\n");
    // Fig. 2a: side by side (y-projections overlap, x-projections do not), but the centre
    // distance in y is larger than in x -> [5] says Gv (wrong), TOFU says Gh.
    Rect a{0, 0, 10, 100}, b{12, 60, 10, 10};
    Relation t = relate(a, b, true, CgRule::Tofu), u = relate(a, b, true, CgRule::Ufo);
    CHECK(t.axis == Axis::H && t.aFirst, "Fig2a tofu should be Gh a->b");
    CHECK(u.axis == Axis::V, "Fig2a ufo should be Gv");
    // Fig. 2b: overlapping; the overlap region is taller than wide -> separate horizontally
    Rect c{0, 0, 10, 10}, e{8, 1, 10, 8};
    t = relate(c, e, true, CgRule::Tofu);
    u = relate(c, e, true, CgRule::Ufo);
    CHECK(t.axis == Axis::H && t.aFirst, "Fig2b tofu should be Gh");
    CHECK(u.axis == Axis::V, "Fig2b ufo should be Gv");
    // containment: small module near the top of a big one -> escape upwards (Gv, big first)
    Rect big{0, 0, 100, 100}, small{40, 85, 10, 10};
    t = relate(big, small, true, CgRule::Tofu);
    CHECK(t.axis == Axis::V && t.aFirst, "containment should escape up");
    t = relate(small, big, false, CgRule::Tofu);
    CHECK(t.axis == Axis::V && !t.aFirst, "containment, swapped arguments");
    // diagonal: centre rule
    Rect p{0, 0, 10, 10}, q{20, 12, 10, 10};
    CHECK(relate(p, q, true, CgRule::Tofu).axis == Axis::H, "diagonal, dx > dy -> Gh");
}

static void testDelaunay() {
    std::printf("[delaunay] grid and random points\n");
    std::vector<double> x, y;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) { x.push_back(i); y.push_back(j); }
    CHECK(delaunayEdges(x, y).size() == 16, "3x3 grid: expected 16 edges, got %zu", delaunayEdges(x, y).size());

    std::mt19937 rng(7);
    std::uniform_real_distribution<double> U(0, 1000);
    for (int trial = 0; trial < 5; ++trial) {
        int n = 150;
        x.assign(n, 0);
        y.assign(n, 0);
        for (int i = 0; i < n; ++i) { x[i] = U(rng); y[i] = U(rng); }
        auto E = delaunayEdges(x, y);
        // Euler: a triangulation of n points with h on the convex hull has 3n - 3 - h edges
        std::vector<int> idx(n);
        for (int i = 0; i < n; ++i) idx[i] = i;
        std::sort(idx.begin(), idx.end(), [&](int a, int b) { return x[a] < x[b] || (x[a] == x[b] && y[a] < y[b]); });
        auto cross = [&](int o, int a, int b) { return (x[a] - x[o]) * (y[b] - y[o]) - (y[a] - y[o]) * (x[b] - x[o]); };
        std::vector<int> hull(2 * n);
        int k = 0;
        for (int i = 0; i < n; ++i) { while (k >= 2 && cross(hull[k - 2], hull[k - 1], idx[i]) <= 0) --k; hull[k++] = idx[i]; }
        for (int i = n - 2, t = k + 1; i >= 0; --i) { while (k >= t && cross(hull[k - 2], hull[k - 1], idx[i]) <= 0) --k; hull[k++] = idx[i]; }
        int h = k - 1;
        CHECK(static_cast<int>(E.size()) == 3 * n - 3 - h, "random %d: %zu edges, expected %d", trial, E.size(), 3 * n - 3 - h);
        // Delaunay property: every face (a triangle of edges with no point inside) has an
        // empty circumcircle (tolerance for the tiny perturbation of the points)
        std::set<std::pair<int, int>> es(E.begin(), E.end());
        auto has = [&](int a, int b) { return es.count({std::min(a, b), std::max(a, b)}) > 0; };
        auto orient = [&](int a, int b, int c) { return (x[b] - x[a]) * (y[c] - y[a]) - (y[b] - y[a]) * (x[c] - x[a]); };
        int bad = 0, faces = 0;
        for (auto [i, j] : E)
            for (int m = j + 1; m < n; ++m) {
                if (!has(i, m) || !has(j, m)) continue;
                bool empty = true;
                double o = orient(i, j, m);
                for (int q = 0; q < n && empty; ++q) {
                    if (q == i || q == j || q == m) continue;
                    double o1 = orient(i, j, q), o2 = orient(j, m, q), o3 = orient(m, i, q);
                    if ((o > 0 && o1 > 0 && o2 > 0 && o3 > 0) || (o < 0 && o1 < 0 && o2 < 0 && o3 < 0)) empty = false;
                }
                if (!empty) continue;  // not a face
                ++faces;
                double ax = x[i], ay = y[i], bx = x[j], by = y[j], cx = x[m], cy = y[m];
                double d = 2 * (ax * (by - cy) + bx * (cy - ay) + cx * (ay - by));
                double ux = ((ax * ax + ay * ay) * (by - cy) + (bx * bx + by * by) * (cy - ay) + (cx * cx + cy * cy) * (ay - by)) / d;
                double uy = ((ax * ax + ay * ay) * (cx - bx) + (bx * bx + by * by) * (ax - cx) + (cx * cx + cy * cy) * (bx - ax)) / d;
                double r2 = (ax - ux) * (ax - ux) + (ay - uy) * (ay - uy);
                for (int q = 0; q < n; ++q)
                    if (q != i && q != j && q != m && (x[q] - ux) * (x[q] - ux) + (y[q] - uy) * (y[q] - uy) < r2 * (1 - 1e-6)) {
                        ++bad;
                        break;
                    }
            }
        CHECK(faces == 2 * n - 2 - h, "random %d: %d faces, expected %d", trial, faces, 2 * n - 2 - h);
        CHECK(bad == 0, "random %d: %d non-Delaunay triangles", trial, bad);
    }
}

// Random overlapping rectangles: the completed graphs relate every pair, are acyclic and
// the legalized result has no overlap.
static void testGraphAndLegalize() {
    std::printf("[graph + legalize] random overlapping inputs\n");
    std::mt19937 rng(11);
    for (int trial = 0; trial < 20; ++trial) {
        int n = 20 + trial * 5;
        Design d;
        d.name = "rand";
        std::uniform_real_distribution<double> A(20, 400), U(0, 1);
        for (int i = 0; i < n; ++i) {
            Module m;
            m.name = "m" + std::to_string(i);
            bool hard = i % 4 == 0;
            m.kind = hard ? Kind::Hard : Kind::Soft;
            m.area = A(rng);
            if (hard) { m.w0 = std::sqrt(m.area) * (0.6 + U(rng)); m.h0 = m.area / m.w0; }
            d.modIndex[m.name] = i;
            d.modules.push_back(m);
            d.totalArea += m.area;
        }
        double side = std::sqrt(1.3 * d.totalArea);
        Floorplan fp;
        fp.W = fp.H = side;
        fp.place.resize(n);
        std::vector<Rect> rects(n);
        for (int i = 0; i < n; ++i) {
            const Module& m = d.modules[i];
            double w = m.kind == Kind::Hard ? m.w0 : std::sqrt(m.area);
            double h = m.area / w;
            Rect r{U(rng) * (side - w), U(rng) * (side - h), w, h};
            if (trial % 5 == 0 && i % 7 == 1) r = rects[i - 1];  // exact duplicates
            rects[i] = r;
            fp.place[i].kind = m.kind;
            fp.place[i].rects = {r};
        }
        for (CgRule rule : {CgRule::Tofu, CgRule::Ufo}) {
            ConstraintGraph g = buildConstraintGraph(rects, rule);
            // reachability by DFS: every pair related, no edge against the topological order
            std::vector<std::vector<char>> reachH(n, std::vector<char>(n)), reachV(n, std::vector<char>(n));
            std::function<void(const std::vector<std::vector<int>>&, std::vector<std::vector<char>>&, int, int)> dfs =
                [&](const auto& succ, auto& reach, int s, int u) {
                    for (int v : succ[u])
                        if (!reach[s][v]) { reach[s][v] = 1; dfs(succ, reach, s, v); }
                };
            for (int s = 0; s < n; ++s) { dfs(g.succH, reachH, s, s); dfs(g.succV, reachV, s, s); }
            int unrelated = 0, cycles = 0;
            for (int i = 0; i < n; ++i) {
                if (reachH[i][i] || reachV[i][i]) ++cycles;
                for (int j = i + 1; j < n; ++j)
                    if (!reachH[i][j] && !reachH[j][i] && !reachV[i][j] && !reachV[j][i]) ++unrelated;
            }
            CHECK(unrelated == 0, "trial %d %s: %d unrelated pairs", trial, cgRuleName(rule), unrelated);
            CHECK(cycles == 0, "trial %d %s: %d nodes on cycles", trial, cgRuleName(rule), cycles);

            LegalizeOptions opt;
            opt.rule = rule;
            Floorplan out = legalize(d, fp, opt);
            Legality L = checkLegality(d, out);
            int overlaps = 0, shape = 0;
            for (const auto& msg : L.messages) {
                if (msg.rfind("overlap", 0) == 0) ++overlaps;
                else if (msg.find("outside outline") == std::string::npos) ++shape;
            }
            CHECK(overlaps == 0 && shape == 0, "trial %d %s: %d overlap / %d shape violations (%s)", trial,
                  cgRuleName(rule), overlaps, shape, L.messages.empty() ? "" : L.messages[0].c_str());
        }
    }
}

static void testGrid() {
    std::printf("[whitespace grid]\n");
    WsGrid g(10, 10, 1.0, 512);  // 10 x 10 cells of size 1
    CHECK(g.nx() == 10 && g.ny() == 10, "grid size %dx%d", g.nx(), g.ny());
    CellRect c = g.largestAt(0, 0);
    CHECK(c.w == 10 && c.h == 10, "empty grid: %dx%d", c.w, c.h);
    g.add({0, 0, 5, 10}, +1);  // left half; its right edge lies on a grid line
    CHECK(g.empty(0, 5) && !g.empty(0, 4), "edge on a grid line must not occupy the next cell");
    CHECK(g.largestAt(0, 0).w == 0, "occupied cell has no whitespace");
    c = g.largestAt(0, 5);
    CHECK(c.w == 5 && c.h == 10, "right half: %dx%d", c.w, c.h);
    g.add({5, 5, 5, 5}, +1);  // upper right quarter
    c = g.largestAt(0, 5);
    CHECK(c.w == 5 && c.h == 5, "lower right quarter: %dx%d", c.w, c.h);
    g.add({2.5, 2.5, 0.2, 0.2}, +1);  // a tiny module still occupies its whole cell
    CHECK(!g.empty(2, 2), "partly covered cell must be occupied");
    g.add({2.5, 2.5, 0.2, 0.2}, -1);
    g.add({0, 0, 5, 10}, -1);  // remove: whitespace grows back
    c = g.largestAt(0, 0);
    CHECK(c.w * c.h == 50, "after removal, largest = %dx%d (expected area 50)", c.w, c.h);
    Rect r = g.toReal({1, 2, 3, 4});
    CHECK(r.x == 2 && r.y == 1 && r.w == 4 && r.h == 3, "toReal");
    CHECK(std::fabs(g.emptyArea() - 75) < 1e-9, "empty area %g", g.emptyArea());
}

static double areaOf(const std::vector<Rect>& rs) {
    double a = 0;
    for (const Rect& r : rs) a += r.area();
    return a;
}

static void testFill() {
    std::printf("[fillFromBottom] paper Fig. 4\n");
    // module (0,10)-(10,20) above a hole (0,0)-(10,10) of the same area: it moves down
    auto s = fillFromBottom({{0, 10, 10, 10}, {0, 0, 10, 10}}, 100);
    CHECK(s.size() == 1 && s[0].y == 0 && s[0].h == 10 && s[0].w == 10, "fill a hole below");
    // module (0,0)-(4,10) with a hole (4,0)-(10,3) on its right: bottom slab 10 x 3 = 30,
    // the remaining 10 goes on top of the module's own part: height 10 / 4 = 2.5
    s = fillFromBottom({{0, 0, 4, 10}, {4, 0, 6, 3}}, 40);
    CHECK(s.size() == 2, "L shape: %zu pieces", s.size());
    CHECK(std::fabs(areaOf(s) - 40) < 1e-9, "L shape area %g", areaOf(s));
    double top = 0;
    for (const Rect& r : s) top = std::max(top, r.y1());
    CHECK(std::fabs(top - 5.5) < 1e-9, "L shape top %g, expected 5.5", top);
    CHECK(connectedRects(s, 1e-9), "L shape connected");
    // two stacked pieces with the same x-range are merged
    s = fillFromBottom({{0, 0, 5, 5}, {0, 5, 5, 5}}, 50);
    CHECK(s.size() == 1 && std::fabs(s[0].h - 10) < 1e-12, "merge vertical pieces");
    // holes on both sides whose y-range overlaps the module: the slab [2, 4) joins them
    s = fillFromBottom({{2, 2, 2, 10}, {0, 0, 2, 4}, {4, 0, 2, 4}}, 20);
    CHECK(std::fabs(areaOf(s) - 20) < 1e-9, "two holes area %g", areaOf(s));
    CHECK(connectedRects(s, 1e-9), "holes beside the module: connected through a shared slab");
    // holes entirely below the module, touching it only at corners: filled first, not
    // connected (Algorithm 2 then falls back to w_i alone)
    s = fillFromBottom({{2, 4, 2, 10}, {0, 0, 2, 4}, {4, 0, 2, 4}}, 20);
    CHECK(std::fabs(areaOf(s) - 20) < 1e-9, "corner holes area %g", areaOf(s));
    CHECK(!connectedRects(s, 1e-9), "holes touching only at corners: not connected");
    CHECK(!connectedRects({{0, 0, 1, 1}, {1, 1, 1, 1}}, 1e-9), "corner contact is not a connection");
}

// Lagrangian sizing against closed forms and a brute-force search
static void testLagrange() {
    auto solve = [](const std::vector<std::vector<int>>& sh, const std::vector<std::vector<int>>& sv,
                    const std::vector<double>& area, double cW, double cH, std::vector<double>& w) {
        int n = static_cast<int>(area.size());
        std::vector<int> order(n);
        for (int i = 0; i < n; ++i) order[i] = i;
        std::vector<char> re(n, 1);
        std::vector<double> lo(n), hi(n), h(n);
        w.assign(n, 0);
        for (int i = 0; i < n; ++i) {
            lo[i] = std::sqrt(area[i] / 3);
            hi[i] = std::sqrt(area[i] * 3);
            w[i] = std::sqrt(area[i]);
            h[i] = area[i] / w[i];
        }
        LagrangeSizer lr(sh, sv, order, order);
        double W, H;
        return lr.run(cW, cH, 2000, re, area, lo, hi, w, h, W, H);
    };
    std::vector<double> w;
    // two unit squares side by side: min (w0 + w1) + max(1/w0, 1/w1) -> w = 1/sqrt(2)
    double v = solve({{1}, {}}, {{}, {}}, {1, 1}, 1, 1, w);
    CHECK(std::fabs(v - 2 * std::sqrt(2.0)) < 1e-3 * v, "LR side by side: %g, expected %g", v, 2 * std::sqrt(2.0));
    CHECK(std::fabs(w[0] - 1 / std::sqrt(2.0)) < 1e-2, "LR side by side: w0 = %g", w[0]);
    // weight 2 on H: min 2w + 2/w -> w = 1
    v = solve({{1}, {}}, {{}, {}}, {1, 1}, 1, 2, w);
    CHECK(std::fabs(v - 4) < 1e-3 * v, "LR weighted: %g, expected 4", v);
    // 0 | 1 side by side, 2 on top of both: compare with a grid search
    std::vector<double> a = {1, 2, 3};
    v = solve({{1}, {}, {}}, {{2}, {2}, {}}, a, 1, 1, w);
    double best = 1e300;
    const int K = 300;
    for (int i = 0; i <= K; ++i)
        for (int j = 0; j <= K; ++j)
            for (int k = 0; k <= K; k += 1) {
                double w0 = std::sqrt(a[0] / 3) + (std::sqrt(a[0] * 3) - std::sqrt(a[0] / 3)) * i / K;
                double w1 = std::sqrt(a[1] / 3) + (std::sqrt(a[1] * 3) - std::sqrt(a[1] / 3)) * j / K;
                double w2 = std::sqrt(a[2] / 3) + (std::sqrt(a[2] * 3) - std::sqrt(a[2] / 3)) * k / K;
                double W = std::max(w0 + w1, w2), H = std::max(a[0] / w0, a[1] / w1) + a[2] / w2;
                best = std::min(best, W + H);
            }
    CHECK(v <= best * (1 + 2e-3), "LR 3 modules: %g, grid search %g", v, best);
}

int main() {
    testFill();
    testGrid();
    testRelate();
    testDelaunay();
    testGraphAndLegalize();
    testLagrange();
    std::printf("\n%d/%d unit checks passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}
