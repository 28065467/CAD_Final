#include "whitespace.hpp"

#include <algorithm>
#include <cmath>

namespace tofu {

WsGrid::WsGrid(double W, double H, double cell, int maxCells) {
    nx_ = std::clamp(static_cast<int>(std::ceil(W / cell)), 1, maxCells);
    ny_ = std::clamp(static_cast<int>(std::ceil(H / cell)), 1, maxCells);
    cw_ = W / nx_;
    ch_ = H / ny_;
    cnt_.assign(static_cast<size_t>(nx_) * ny_, 0);
    up_.assign(static_cast<size_t>(nx_) * ny_, 0);
    recomputeUp(0, nx_);
}

void WsGrid::cellRange(const Rect& rect, int& r0, int& r1, int& c0, int& c1) const {
    // a module edge lying (almost) on a grid line does not occupy the next cell
    const double eps = 1e-9;
    c0 = std::max(0, static_cast<int>(std::floor(rect.x / cw_ + eps)));
    c1 = std::min(nx_, static_cast<int>(std::ceil(rect.x1() / cw_ - eps)));
    r0 = std::max(0, static_cast<int>(std::floor(rect.y / ch_ + eps)));
    r1 = std::min(ny_, static_cast<int>(std::ceil(rect.y1() / ch_ - eps)));
}

void WsGrid::add(const Rect& rect, int delta) {
    int r0, r1, c0, c1;
    cellRange(rect, r0, r1, c0, c1);
    if (r0 >= r1 || c0 >= c1) return;
    for (int r = r0; r < r1; ++r)
        for (int c = c0; c < c1; ++c) cnt_[idx(r, c)] += delta;
    recomputeUp(c0, c1);
}

void WsGrid::recomputeUp(int c0, int c1) {
    for (int c = c0; c < c1; ++c) {
        int run = 0;
        for (int r = ny_ - 1; r >= 0; --r) {
            run = cnt_[idx(r, c)] == 0 ? run + 1 : 0;
            up_[idx(r, c)] = run;
        }
    }
}

CellRect WsGrid::largestAt(int r, int c) const {
    CellRect best{r, c, 0, 0};
    int h = ny_;
    for (int k = c; k < nx_ && up_[idx(r, k)] > 0; ++k) {
        h = std::min(h, up_[idx(r, k)]);
        int w = k - c + 1;
        if (static_cast<double>(w) * cw_ * h * ch_ > static_cast<double>(best.w) * cw_ * best.h * ch_) {
            best.w = w;
            best.h = h;
        }
    }
    return best;
}

Rect WsGrid::toReal(const CellRect& cr) const { return {cr.c * cw_, cr.r * ch_, cr.w * cw_, cr.h * ch_}; }

double WsGrid::emptyArea() const {
    size_t e = 0;
    for (int v : cnt_) e += v == 0;
    return e * cw_ * ch_;
}

std::vector<Adjacent> adjacentModules(const Design& d, const Floorplan& fp, const Rect& w, double cw, double ch) {
    std::vector<Adjacent> out;
    const double tol = 1e-9 * std::max(fp.W, fp.H);
    for (int i = 0; i < d.numModules(); ++i) {
        Rect r = fp.place[i].bbox();
        double ox = overlapLen(r.x, r.x1(), w.x, w.x1());
        double oy = overlapLen(r.y, r.y1(), w.y, w.y1());
        if (ox > tol && r.y >= w.y1() - tol && r.y <= w.y1() + ch + tol) out.push_back({i, 0, ox});
        else if (oy > tol && r.x >= w.x1() - tol && r.x <= w.x1() + cw + tol) out.push_back({i, 1, oy});
        else if (oy > tol && r.x1() <= w.x + tol && r.x1() >= w.x - cw - tol) out.push_back({i, 2, oy});
    }
    std::sort(out.begin(), out.end(), [](const Adjacent& a, const Adjacent& b) {
        return a.side != b.side ? a.side < b.side : a.common > b.common;
    });
    return out;
}

double defaultCellSize(const Design& d, double frac) {
    std::vector<double> a;
    for (const Module& m : d.modules) a.push_back(m.area);
    std::nth_element(a.begin(), a.begin() + a.size() / 2, a.end());
    return frac * std::sqrt(a[a.size() / 2]);
}

}  // namespace tofu
