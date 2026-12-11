#include "reallocate.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "evaluate.hpp"
#include "whitespace.hpp"

namespace tofu {

std::vector<Rect> fillFromBottom(const std::vector<Rect>& region, double area) {
    std::vector<double> ys;
    for (const Rect& r : region) {
        ys.push_back(r.y);
        ys.push_back(r.y1());
    }
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
    double span = 0;
    for (const Rect& r : region) span = std::max({span, r.x1(), r.y1()});
    const double eps = 1e-12 * std::max(1.0, span);

    std::vector<Rect> out;
    double left = area;
    for (size_t k = 0; k + 1 < ys.size() && left > 0; ++k) {
        double ya = ys[k], yb = ys[k + 1];
        std::vector<std::pair<double, double>> iv;
        for (const Rect& r : region)
            if (r.y <= ya + eps && r.y1() >= yb - eps) iv.push_back({r.x, r.x1()});
        if (iv.empty()) continue;
        std::sort(iv.begin(), iv.end());
        std::vector<std::pair<double, double>> merged;
        for (auto& p : iv) {
            if (!merged.empty() && p.first <= merged.back().second + eps)
                merged.back().second = std::max(merged.back().second, p.second);
            else
                merged.push_back(p);
        }
        double width = 0;
        for (auto& p : merged) width += p.second - p.first;
        double h = yb - ya;
        if (width * h >= left) h = left / width;  // last, partial slab
        for (auto& p : merged) out.push_back({p.first, ya, p.second - p.first, h});
        left -= width * h;
    }
    // merge vertically adjacent pieces with the same x-range
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t a = 0; a < out.size() && !changed; ++a)
            for (size_t b = 0; b < out.size() && !changed; ++b) {
                if (a == b) continue;
                if (std::fabs(out[a].x - out[b].x) <= eps && std::fabs(out[a].w - out[b].w) <= eps &&
                    std::fabs(out[a].y1() - out[b].y) <= eps) {
                    out[a].h = out[b].y1() - out[a].y;
                    out.erase(out.begin() + b);
                    changed = true;
                }
            }
    }
    return out;
}

namespace {

struct Ws {
    Rect r;
    bool candidate;  // aspect ratio small enough to be processed as w_i
};

// Whitespace rectangles of one scan from the lower-left corner (as in Algorithm 1).
std::vector<Ws> scanWhitespace(const WsGrid& g, double maxAspect) {
    std::vector<Ws> out;
    std::vector<char> visited(static_cast<size_t>(g.nx()) * g.ny(), 0);
    for (int r = 0; r < g.ny(); ++r)
        for (int c = 0; c < g.nx(); ++c) {
            if (!g.empty(r, c) || visited[static_cast<size_t>(r) * g.nx() + c]) continue;
            CellRect cr = g.largestAt(r, c);
            for (int rr = cr.r; rr < cr.r + cr.h; ++rr)
                for (int cc = cr.c; cc < cr.c + cr.w; ++cc) visited[static_cast<size_t>(rr) * g.nx() + cc] = 1;
            Rect w = g.toReal(cr);
            out.push_back({w, std::max(w.w / w.h, w.h / w.w) <= maxAspect});
        }
    return out;
}

// Best module to fill w: adjacent soft rectangular module, not reshaped yet, not fixed,
// common edge >= minCommon * its facing edge; the longest common edge wins.
int bestFiller(const Design& d, const Floorplan& fp, const std::vector<char>& reshaped, const Rect& w,
               const WsGrid& g, double minCommon, int* sideOut) {
    int best = -1;
    double bestCommon = 0;
    for (const Adjacent& a : adjacentModules(d, fp, w, g.cw(), g.ch())) {
        const Placement& p = fp.place[a.mod];
        if (reshaped[a.mod] || p.kind != Kind::Soft || d.modules[a.mod].kind != Kind::Soft || !p.isRect()) continue;
        double facing = a.side == 0 ? p.rect().w : p.rect().h;
        if (a.common < minCommon * facing) continue;
        if (a.common > bestCommon) {
            bestCommon = a.common;
            best = a.mod;
            if (sideOut) *sideOut = a.side;
        }
    }
    return best;
}

double conflict(const Floorplan& fp, int self, const Rect& r) {
    double a = 0;
    for (int j = 0; j < static_cast<int>(fp.place.size()); ++j) {
        if (j == self) continue;
        for (const Rect& q : fp.place[j].rects) a += overlapArea(r, q);
    }
    return a;
}

// Extends whitespace w (snapped inwards to the grid) so that it touches module rect m on
// the given side (side of m relative to w: 0 above, 1 right, 2 left), if the strip in
// between is free.
Rect snapTo(const Floorplan& fp, int self, Rect w, const Rect& m, int side) {
    Rect strip = w;
    if (side == 0 && m.y > w.y1()) strip = {w.x, w.y1(), w.w, m.y - w.y1()};
    else if (side == 1 && m.x > w.x1()) strip = {w.x1(), w.y, m.x - w.x1(), w.h};
    else if (side == 2 && m.x1() < w.x) strip = {m.x1(), w.y, w.x - m.x1(), w.h};
    else return w;
    if (conflict(fp, self, strip) > 0) return w;
    return unite(w, strip);
}

struct Score {
    double excess, ws, hpwl;
};

Score score(const Floorplan& fp, const Metrics& m) {
    return {std::max(0.0, std::max(m.actualW / fp.W, m.actualH / fp.H) - 1.0), m.wsPct, m.hpwl};
}

}  // namespace

Floorplan reallocate(const Design& d, const Floorplan& fp, const ReallocateOptions& opt, ReallocateStats* stats) {
    auto t0 = std::chrono::steady_clock::now();
    ReallocateStats st;
    const int n = d.numModules();
    Floorplan best = fp;
    Score bs = score(best, evaluate(d, best));
    std::vector<char> reshaped(n, 0);
    std::vector<Rect> failed;  // whitespaces already tried without success
    const double cell = defaultCellSize(d, opt.cellFrac);
    auto alreadyFailed = [&](const Rect& w, double cw, double ch) {
        for (const Rect& f : failed)
            if (std::fabs(f.x - w.x) < cw && std::fabs(f.y - w.y) < ch && std::fabs(f.w - w.w) < cw &&
                std::fabs(f.h - w.h) < ch)
                return true;
        return false;
    };

    bool progress = true;
    while (progress && st.attempts < opt.maxAttempts) {
        progress = false;
        WsGrid grid(best.actualW(), best.actualH(), cell, opt.maxCells);
        for (const Placement& p : best.place)
            for (const Rect& r : p.rects) grid.add(r, +1);
        std::vector<Ws> wss = scanWhitespace(grid, opt.maxWsAspect);

        for (size_t i = 0; i < wss.size() && !progress && st.attempts < opt.maxAttempts; ++i) {
            if (!wss[i].candidate || alreadyFailed(wss[i].r, grid.cw(), grid.ch())) continue;
            ++st.whitespaces;
            failed.push_back(wss[i].r);  // removed again if the step is accepted
            int side = 0;
            int mi = bestFiller(d, best, reshaped, wss[i].r, grid, opt.minCommon, &side);
            if (mi < 0) {
                ++st.noFiller;
                continue;
            }
            const Rect old = best.place[mi].rect();
            // region to fill: m_i, w_i, and the other whitespaces m_i fills best
            std::vector<Rect> full{old, snapTo(best, mi, wss[i].r, old, side)};
            for (size_t j = 0; j < wss.size(); ++j) {
                if (j == i) continue;
                const Rect& w = wss[j].r;
                // cheap test first: w must be within one cell of m_i
                if (w.x > old.x1() + grid.cw() || w.x1() < old.x - grid.cw() || w.y > old.y1() + grid.ch() ||
                    w.y1() < old.y - grid.ch())
                    continue;
                int sj = 0;
                if (bestFiller(d, best, reshaped, w, grid, opt.minCommon, &sj) == mi)
                    full.push_back(snapTo(best, mi, w, old, sj));
            }
            const double area = d.modules[mi].area;
            std::vector<Rect> shape = fillFromBottom(full, area);
            const double tol = 1e-9 * std::max(best.W, best.H);
            if (!connectedRects(shape, tol)) {
                shape = fillFromBottom({full[0], full[1]}, area);
                if (!connectedRects(shape, tol)) {
                    ++st.disconnected;
                    continue;
                }
            }
            double top = 0, bottom = 1e300, overlap = 0;
            for (const Rect& r : shape) {
                top = std::max(top, r.y1());
                bottom = std::min(bottom, r.y);
                overlap += conflict(best, mi, r);
            }
            if (top >= old.y1() - tol || overlap > 1e-9 * area) {
                ++st.noGain;  // the module would not get lower (or the region is not free)
                continue;
            }

            Floorplan cand = best;
            cand.place[mi].rects = shape;
            // fixed during legalization: reshaped modules, m_i, and modules lower than m_i
            std::vector<char> frozen = reshaped;
            frozen[mi] = 1;
            for (int j = 0; j < n; ++j)
                if (cand.place[j].bbox().y1() <= bottom + tol) frozen[j] = 1;
            ++st.attempts;
            LegalizeStats ls;
            Floorplan leg = legalize(d, cand, opt.leg, &ls, &frozen);
            Metrics m = evaluate(d, leg);
            Score sc = score(leg, m);
            Legality L = checkLegality(d, leg, kDefaultTol, 1000000);
            size_t outside = 0;
            for (const std::string& msg : L.messages) outside += msg.find("outside outline") != std::string::npos;
            bool ok = L.count == outside && ls.fixedViolation <= tol && sc.excess <= bs.excess + 1e-12 &&
                      sc.ws <= bs.ws + 1e-9 && sc.hpwl <= bs.hpwl * (1 + opt.hpwlTol);
            if (!ok) {
                ++st.rejected;
                continue;
            }
            best = std::move(leg);
            bs = sc;
            reshaped[mi] = 1;
            ++st.accepted;
            failed.pop_back();
            progress = true;
        }
    }
    st.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (stats) *stats = st;
    return best;
}

}  // namespace tofu
