// Basic geometry: axis-aligned rectangles.
#pragma once

#include <algorithm>
#include <numeric>
#include <vector>

namespace tofu {

struct Rect {
    double x = 0, y = 0;  // lower-left corner
    double w = 0, h = 0;

    double x1() const { return x + w; }
    double y1() const { return y + h; }
    double cx() const { return x + 0.5 * w; }
    double cy() const { return y + 0.5 * h; }
    double area() const { return w * h; }
};

// Length of the intersection of [a0, a1] and [b0, b1]; negative if disjoint.
inline double overlapLen(double a0, double a1, double b0, double b1) {
    return std::min(a1, b1) - std::max(a0, b0);
}

// Area of the intersection of two rectangles (0 if they only touch or are disjoint).
inline double overlapArea(const Rect& a, const Rect& b) {
    double ox = overlapLen(a.x, a.x1(), b.x, b.x1());
    double oy = overlapLen(a.y, a.y1(), b.y, b.y1());
    return (ox > 0 && oy > 0) ? ox * oy : 0.0;
}

// Smallest rectangle containing both.
inline Rect unite(const Rect& a, const Rect& b) {
    double x0 = std::min(a.x, b.x), y0 = std::min(a.y, b.y);
    double x1 = std::max(a.x1(), b.x1()), y1 = std::max(a.y1(), b.y1());
    return {x0, y0, x1 - x0, y1 - y0};
}

// True if the rectangles form one connected shape: two rectangles are connected if they
// share an edge of positive length (more than tol) or overlap.
inline bool connectedRects(const std::vector<Rect>& rs, double tol) {
    std::vector<size_t> parent(rs.size());
    std::iota(parent.begin(), parent.end(), 0);
    auto find = [&](size_t a) {
        while (parent[a] != a) a = parent[a] = parent[parent[a]];
        return a;
    };
    for (size_t a = 0; a < rs.size(); ++a)
        for (size_t b = a + 1; b < rs.size(); ++b) {
            double ox = overlapLen(rs[a].x, rs[a].x1(), rs[b].x, rs[b].x1());
            double oy = overlapLen(rs[a].y, rs[a].y1(), rs[b].y, rs[b].y1());
            if ((ox > tol && oy >= -tol) || (oy > tol && ox >= -tol)) parent[find(a)] = find(b);
        }
    size_t roots = 0;
    for (size_t a = 0; a < rs.size(); ++a) roots += find(a) == a;
    return roots <= 1;
}

}  // namespace tofu
