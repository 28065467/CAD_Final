#include "relocate.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "evaluate.hpp"
#include "whitespace.hpp"

namespace tofu {

namespace {

// Overlap of r with all modules except `self`, plus the part of r outside the outline.
double conflictArea(const Floorplan& fp, int self, const Rect& r) {
    double a = 0;
    for (int j = 0; j < static_cast<int>(fp.place.size()); ++j) {
        if (j == self) continue;
        for (const Rect& q : fp.place[j].rects) a += overlapArea(r, q);
    }
    Rect inside{0, 0, fp.W, fp.H};
    return a + (r.area() - overlapArea(r, inside));
}

// One relocation pass (lines 1-12 of Algorithm 1) on a copy of fp.
Floorplan relocationPass(const Design& d, const Floorplan& fp, const RelocateOptions& opt, RelocatePass& st) {
    Floorplan cur = fp;
    double W = fp.actualW(), H = fp.actualH();
    WsGrid grid(W, H, defaultCellSize(d, opt.cellFrac), opt.maxCells);
    for (const Placement& p : cur.place)
        for (const Rect& r : p.rects) grid.add(r, +1);
    std::vector<char> visited(static_cast<size_t>(grid.nx()) * grid.ny(), 0);

    for (int r = 0; r < grid.ny(); ++r) {
        for (int c = 0; c < grid.nx(); ++c) {
            if (st.maxMoves >= 0 && st.moves >= st.maxMoves) return cur;
            if (!grid.empty(r, c) || visited[static_cast<size_t>(r) * grid.nx() + c]) continue;
            CellRect cr = grid.largestAt(r, c);
            for (int rr = cr.r; rr < cr.r + cr.h; ++rr)
                for (int cc = cr.c; cc < cr.c + cr.w; ++cc) visited[static_cast<size_t>(rr) * grid.nx() + cc] = 1;
            Rect w = grid.toReal(cr);
            if (std::max(w.w / w.h, w.h / w.w) > opt.maxWsAspect) continue;
            ++st.whitespaces;
            for (const Adjacent& cand : adjacentModules(d, cur, w, grid.cw(), grid.ch())) {
                const Placement& cp = cur.place[cand.mod];
                if (cp.kind == Kind::Fixed || !cp.isRect()) continue;
                ++st.attempts;
                int m = cand.mod;
                const Module& mod = d.modules[m];
                Rect old = cur.place[m].rect();
                grid.add(old, -1);
                Rect w2 = grid.toReal(grid.largestAt(r, c));
                Rect nr{w2.x, w2.y, old.w, old.h};
                if (mod.kind == Kind::Soft) {
                    double ar = std::clamp(w2.w / w2.h, mod.arMin, mod.arMax);
                    nr.w = std::sqrt(mod.area * ar);
                    nr.h = mod.area / nr.w;
                }
                if (w2.w > 0 && conflictArea(cur, m, nr) < opt.maxOverlap * mod.area) {
                    cur.place[m].rect() = nr;
                    grid.add(nr, +1);
                    ++st.moves;
                    break;
                }
                grid.add(old, +1);
            }
        }
    }
    return cur;
}

// broken: the floorplan has violations other than "outside outline" (overlaps, which
// legalization leaves when pre-placed modules are in the way, or wrong shapes)
// Repair pass: each movable rectangular module overlapping a pre-placed one goes to an
// empty grid rectangle where it overlaps nothing: the one that enlarges the bounding box
// of the floorplan the least, then the one nearest to it (centre distance).
Floorplan repairPass(const Design& d, const Floorplan& fp, const RelocateOptions& opt, RelocatePass& st) {
    Floorplan cur = fp;
    st.repair = true;
    st.maxMoves = -1;
    double W = std::max(fp.W, fp.actualW()), H = std::max(fp.H, fp.actualH());
    WsGrid grid(W, H, defaultCellSize(d, opt.cellFrac), opt.maxCells);
    for (const Placement& p : cur.place)
        for (const Rect& r : p.rects) grid.add(r, +1);
    const int nm = static_cast<int>(cur.place.size());
    for (int m = 0; m < nm; ++m) {
        Placement& p = cur.place[m];
        if (p.kind == Kind::Fixed || !p.isRect()) continue;
        Rect old = p.rect();
        bool hit = false;
        for (int j = 0; j < nm && !hit; ++j)
            if (j != m && cur.place[j].kind == Kind::Fixed)
                for (const Rect& q : cur.place[j].rects) hit = hit || overlapArea(old, q) > 1e-9 * old.area();
        if (!hit) continue;
        ++st.attempts;
        const Module& mod = d.modules[m];
        grid.add(old, -1);
        double cx = old.x + old.w / 2, cy = old.y + old.h / 2, bestDist = -1, bestGrow = 0;
        double BW = 0, BH = 0;  // bounding box of the other modules
        for (int j = 0; j < nm; ++j)
            if (j != m)
                for (const Rect& q : cur.place[j].rects) {
                    BW = std::max(BW, q.x1());
                    BH = std::max(BH, q.y1());
                }
        Rect best;
        for (int r = 0; r < grid.ny(); ++r)
            for (int c = 0; c < grid.nx(); ++c) {
                if (!grid.empty(r, c)) continue;
                Rect w = grid.toReal(grid.largestAt(r, c));
                if (w.area() < old.area() * (1 - 1e-9)) continue;
                Rect nr{w.x, w.y, old.w, old.h};
                if (mod.kind == Kind::Soft) {
                    double ar = std::clamp(w.w / w.h, mod.arMin, mod.arMax);
                    nr.w = std::sqrt(mod.area * ar);
                    nr.h = mod.area / nr.w;
                }
                double dist = std::hypot(nr.x + nr.w / 2 - cx, nr.y + nr.h / 2 - cy);
                double grow = std::max(BW, nr.x1()) * std::max(BH, nr.y1()) - BW * BH;
                if (bestDist >= 0 && (grow > bestGrow + 1e-9 * BW * BH ||
                                      (grow >= bestGrow - 1e-9 * BW * BH && dist >= bestDist)))
                    continue;
                if (conflictArea(cur, m, nr) <= 1e-9 * old.area()) {
                    bestDist = dist;
                    bestGrow = grow;
                    best = nr;
                }
            }
        if (bestDist >= 0) {
            p.rect() = best;
            ++st.moves;
        }
        grid.add(p.rect(), +1);
    }
    return cur;
}

struct Score {
    bool broken;
    double excess, ws, hpwl;
};

Score score(const Design& d, const Floorplan& fp, const Metrics& m) {
    Legality L = checkLegality(d, fp, kDefaultTol, 1000000);
    size_t outside = 0;
    for (const std::string& msg : L.messages) outside += msg.find("outside outline") != std::string::npos;
    double ex = std::max(0.0, std::max(m.actualW / fp.W, m.actualH / fp.H) - 1.0);
    return {L.count != outside, ex, m.wsPct, m.hpwl};
}

bool improves(const Score& a, const Score& b) {
    const double eps = 1e-9;
    if (a.broken != b.broken) return !a.broken;
    if (a.excess < b.excess - eps) return true;
    if (a.excess > b.excess + eps) return false;
    return a.ws < b.ws - eps || (a.ws <= b.ws + eps && a.hpwl < b.hpwl * (1 - 1e-12));
}

}  // namespace

Floorplan relocate(const Design& d, const Floorplan& fp, const RelocateOptions& opt, RelocateStats* stats) {
    auto t0 = std::chrono::steady_clock::now();
    RelocateStats st;
    Floorplan best = fp;
    Score bs = score(d, best, evaluate(d, best));
    for (int k = 0; opt.repair && bs.broken && k < opt.repairPasses; ++k) {
        RelocatePass ps;
        Floorplan moved = repairPass(d, best, opt, ps);
        if (ps.moves == 0) {
            st.passes.push_back(ps);
            break;
        }
        Floorplan leg = legalize(d, moved, opt.leg);
        Metrics m = evaluate(d, leg);
        Score sc = score(d, leg, m);
        ps.legal = !sc.broken && sc.excess <= 1e-12;
        ps.excess = sc.excess;
        ps.ws = m.wsPct;
        ps.hpwl = m.hpwl;
        ps.accepted = improves(sc, bs) || (sc.broken && !improves(bs, sc));
        st.passes.push_back(ps);
        if (!ps.accepted) break;
        best = std::move(leg);
        bs = sc;
        ++st.acceptedPasses;
    }
    int maxMoves = -1;  // no limit
    for (int pass = 0; pass < opt.maxPasses; ++pass) {
        RelocatePass ps;
        ps.maxMoves = maxMoves;
        Floorplan moved = relocationPass(d, best, opt, ps);
        if (ps.moves == 0) {
            st.passes.push_back(ps);
            break;
        }
        LegalizeStats ls;
        Floorplan leg = legalize(d, moved, opt.leg, &ls);  // line 13
        Metrics m = evaluate(d, leg);
        Score sc = score(d, leg, m);
        ps.legal = !sc.broken && sc.excess <= 1e-12;
        ps.excess = sc.excess;
        ps.ws = m.wsPct;
        ps.hpwl = m.hpwl;
        // no overlap and correct shapes (the outline is handled by the score), and better
        ps.accepted = !sc.broken && improves(sc, bs);  // line 14
        st.passes.push_back(ps);
        if (ps.accepted) {
            best = std::move(leg);
            bs = sc;
            ++st.acceptedPasses;
            // after a limited pass, allow twice as many moves next time (not all at once,
            // which would only repeat the passes that were just discarded)
            maxMoves = maxMoves < 0 ? -1 : 2 * maxMoves;
        } else if (opt.adaptive && ps.moves > 1) {
            maxMoves = ps.moves / 2;  // retry with fewer moves
        } else {
            break;
        }
    }
    st.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (stats) *stats = st;
    return best;
}

}  // namespace tofu
