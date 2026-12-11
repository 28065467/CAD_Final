#include "delaunay.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>

namespace tofu {

namespace {

using LD = long double;

struct Tri {
    int a, b, c;
    LD cx, cy, r2;  // circumcircle
    bool dead = false;
};

bool circumcircle(const std::vector<LD>& X, const std::vector<LD>& Y, Tri& t) {
    LD ax = X[t.a], ay = Y[t.a], bx = X[t.b], by = Y[t.b], cx = X[t.c], cy = Y[t.c];
    LD d = 2 * (ax * (by - cy) + bx * (cy - ay) + cx * (ay - by));
    if (std::fabs(d) < 1e-300L) return false;
    LD a2 = ax * ax + ay * ay, b2 = bx * bx + by * by, c2 = cx * cx + cy * cy;
    t.cx = (a2 * (by - cy) + b2 * (cy - ay) + c2 * (ay - by)) / d;
    t.cy = (a2 * (cx - bx) + b2 * (ax - cx) + c2 * (bx - ax)) / d;
    t.r2 = (ax - t.cx) * (ax - t.cx) + (ay - t.cy) * (ay - t.cy);
    return true;
}

// Deterministic pseudo-random number in [-1, 1).
double hashNoise(uint64_t k) {
    k += 0x9E3779B97F4A7C15ULL;
    k = (k ^ (k >> 30)) * 0xBF58476D1CE4E5B9ULL;
    k = (k ^ (k >> 27)) * 0x94D049BB133111EBULL;
    k ^= k >> 31;
    return (k >> 11) * (2.0 / 9007199254740992.0) - 1.0;
}

}  // namespace

std::vector<std::pair<int, int>> delaunayEdges(const std::vector<double>& x, const std::vector<double>& y) {
    const int n = static_cast<int>(x.size());
    std::vector<std::pair<int, int>> edges;
    if (n < 2) return edges;
    if (n == 2) return {{0, 1}};

    double minX = *std::min_element(x.begin(), x.end()), maxX = *std::max_element(x.begin(), x.end());
    double minY = *std::min_element(y.begin(), y.end()), maxY = *std::max_element(y.begin(), y.end());
    double span = std::max({maxX - minX, maxY - minY, 1e-9});

    // Points (with noise of 1e-7 of the span), followed by the 3 vertices of a super-triangle.
    std::vector<LD> X(n + 3), Y(n + 3);
    for (int i = 0; i < n; ++i) {
        X[i] = x[i] + 1e-7 * span * hashNoise(2 * i);
        Y[i] = y[i] + 1e-7 * span * hashNoise(2 * i + 1);
    }
    LD mx = (minX + maxX) / 2.0L, my = (minY + maxY) / 2.0L, R = 100.0L * span;
    X[n] = mx - 2 * R; Y[n] = my - R;
    X[n + 1] = mx + 2 * R; Y[n + 1] = my - R;
    X[n + 2] = mx; Y[n + 2] = my + 2 * R;

    std::vector<Tri> tris;
    tris.reserve(6 * n + 8);
    Tri super{n, n + 1, n + 2, 0, 0, 0};
    circumcircle(X, Y, super);
    tris.push_back(super);

    // insert duplicates only once
    std::set<std::pair<double, double>> seen;
    std::vector<int> badIdx;
    std::map<std::pair<int, int>, int> edgeCount;
    for (int p = 0; p < n; ++p) {
        if (!seen.insert({x[p], y[p]}).second) continue;
        badIdx.clear();
        for (int t = 0; t < static_cast<int>(tris.size()); ++t) {
            if (tris[t].dead) continue;
            LD dx = X[p] - tris[t].cx, dy = Y[p] - tris[t].cy;
            if (dx * dx + dy * dy < tris[t].r2) badIdx.push_back(t);
        }
        // boundary of the cavity: edges that belong to exactly one bad triangle
        edgeCount.clear();
        for (int t : badIdx) {
            const Tri& T = tris[t];
            int v[3] = {T.a, T.b, T.c};
            for (int k = 0; k < 3; ++k) {
                int u = v[k], w = v[(k + 1) % 3];
                ++edgeCount[{std::min(u, w), std::max(u, w)}];
            }
            tris[t].dead = true;
        }
        for (const auto& [e, cnt] : edgeCount) {
            if (cnt != 1) continue;
            Tri T{e.first, e.second, p, 0, 0, 0};
            if (circumcircle(X, Y, T)) tris.push_back(T);
        }
        // compact once in a while
        if (tris.size() > 8 * static_cast<size_t>(n) + 64) {
            tris.erase(std::remove_if(tris.begin(), tris.end(), [](const Tri& T) { return T.dead; }), tris.end());
        }
    }

    std::set<std::pair<int, int>> out;
    for (const Tri& T : tris) {
        if (T.dead) continue;
        int v[3] = {T.a, T.b, T.c};
        for (int k = 0; k < 3; ++k) {
            int u = v[k], w = v[(k + 1) % 3];
            if (u < n && w < n) out.insert({std::min(u, w), std::max(u, w)});
        }
    }
    edges.assign(out.begin(), out.end());
    return edges;
}

}  // namespace tofu
