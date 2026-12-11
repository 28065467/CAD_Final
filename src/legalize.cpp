#include "legalize.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "lagrange.hpp"
#include "socp.hpp"

namespace tofu {

namespace {

struct Packing {
    std::vector<double> x, y, slackX, slackY;
    double W = 0, H = 0, violH = 0, violV = 0;
};

// Longest paths along one axis: earliest positions (pos), extent, pre-placed violation,
// and slack = latest - earliest position for an extent equal to the current one.
void packAxis(const std::vector<std::vector<int>>& pred, const std::vector<std::vector<int>>& succ,
              const std::vector<int>& order, const std::vector<double>& size, const std::vector<char>& fixed,
              const std::vector<double>& fixedPos, std::vector<double>& pos, std::vector<double>& slack,
              double& extent, double& violation) {
    const size_t n = size.size();
    pos.assign(n, 0.0);
    slack.assign(n, 0.0);
    extent = 0;
    violation = 0;
    for (int u : order) {
        double p = 0;
        for (int v : pred[u]) p = std::max(p, pos[v] + size[v]);
        if (fixed[u]) {
            violation += std::max(0.0, p - fixedPos[u]);
            p = fixedPos[u];
        }
        pos[u] = p;
        extent = std::max(extent, p + size[u]);
    }
    std::vector<double> late(n);
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        int u = *it;
        double l = extent - size[u];
        for (int v : succ[u]) l = std::min(l, late[v] - size[u]);
        if (fixed[u]) l = std::min(l, fixedPos[u]);
        late[u] = l;
        slack[u] = l - pos[u];
    }
}

// Lexicographic: pre-placed violation, then how far the outline is exceeded, then the
// bounding-box area (i.e. whitespace) once the floorplan fits.
struct Objective {
    double viol, excess, area;
};

bool better(const Objective& a, const Objective& b, double violScale) {
    if (std::fabs(a.viol - b.viol) > 1e-9 * violScale) return a.viol < b.viol;
    if (a.excess < b.excess - 1e-12) return true;
    if (a.excess > b.excess + 1e-12) return false;
    return a.area < b.area * (1 - 1e-12);
}



}  // namespace

bool parseShapeSolver(const std::string& s, ShapeSolver& v) {
    if (s == "greedy") v = ShapeSolver::Greedy;
    else if (s == "gurobi") v = ShapeSolver::Gurobi;
    else if (s == "lr") v = ShapeSolver::Lagrange;
    else return false;
    return true;
}

Floorplan legalize(const Design& d, const Floorplan& in, const LegalizeOptions& opt, LegalizeStats* stats,
                   const std::vector<char>* frozen) {
    auto t0 = std::chrono::steady_clock::now();
    const int nm = d.numModules();
    auto isFixed = [&](int m) { return in.place[m].kind == Kind::Fixed || (frozen && (*frozen)[m]); };

    // Nodes of the constraint graphs: one per movable module (its bounding box), and one per
    // rectangle of a fixed module, so fixed rectilinear modules keep their exact shape.
    std::vector<int> nodeMod;
    std::vector<int> firstNode(nm);
    std::vector<Rect> box;
    for (int m = 0; m < nm; ++m) {
        firstNode[m] = static_cast<int>(nodeMod.size());
        if (isFixed(m)) {
            for (const Rect& r : in.place[m].rects) {
                nodeMod.push_back(m);
                box.push_back(r);
            }
        } else {
            nodeMod.push_back(m);
            box.push_back(in.place[m].bbox());
        }
    }
    const int n = static_cast<int>(nodeMod.size());
    std::vector<double> w(n), h(n), fx(n), fy(n);
    std::vector<char> fixed(n, 0), reshapable(n, 0);
    for (int i = 0; i < n; ++i) {
        const Placement& p = in.place[nodeMod[i]];
        const Module& m = d.modules[nodeMod[i]];
        w[i] = box[i].w;
        h[i] = box[i].h;
        if (isFixed(nodeMod[i])) {
            fixed[i] = 1;
            fx[i] = box[i].x;
            fy[i] = box[i].y;
        } else if (m.kind == Kind::Hard && p.isRect()) {
            // exact size of the design, keeping the orientation of the input (which may be
            // rounded, e.g. Corblivar's 6 significant digits)
            bool rotated = std::fabs(w[i] - m.h0) + std::fabs(h[i] - m.w0) < std::fabs(w[i] - m.w0) + std::fabs(h[i] - m.h0);
            w[i] = rotated ? m.h0 : m.w0;
            h[i] = rotated ? m.w0 : m.h0;
        } else if (m.kind == Kind::Soft && p.isRect()) {
            reshapable[i] = 1;
            // exact area, aspect ratio within range (input may be rounded or off-range)
            double wMin = std::sqrt(m.area * m.arMin), wMax = std::sqrt(m.area * m.arMax);
            w[i] = std::clamp(w[i], wMin, wMax);
            h[i] = m.area / w[i];
        }
    }

    LegalizeStats st;
    ConstraintGraph g = buildConstraintGraph(box, opt.rule, &st.cg);

    const double Wt = in.W, Ht = in.H;
    const double scale = std::max(Wt, Ht);
    Packing P;
    auto pack = [&](Packing& q) {
        packAxis(g.predH, g.succH, g.orderH, w, fixed, fx, q.x, q.slackX, q.W, q.violH);
        packAxis(g.predV, g.succV, g.orderV, h, fixed, fy, q.y, q.slackY, q.H, q.violV);
    };
    auto objective = [&](const Packing& q) {
        double rw = q.W / Wt, rh = q.H / Ht;
        return Objective{q.violH + q.violV, std::max(0.0, std::max(rw, rh) - 1.0), rw * rh};
    };

    pack(P);
    st.initW = P.W;
    st.initH = P.H;
    Objective cur = objective(P);

    bool useGreedy = opt.reshape;
    const std::vector<double> w0 = w, h0 = h;  // shapes before any solver, for the greedy-only run
    const Packing P0 = P;
    const Objective cur0 = cur;
    if (opt.reshape && opt.solver == ShapeSolver::Lagrange) {
        auto tl = std::chrono::steady_clock::now();
        std::vector<double> area(n), wMin(n), wMax(n);
        for (int i = 0; i < n; ++i) {
            const Module& m = d.modules[nodeMod[i]];
            area[i] = m.area;
            wMin[i] = std::sqrt(m.area * m.arMin);
            wMax[i] = std::sqrt(m.area * m.arMax);
        }
        LagrangeSizer lr(g.succH, g.succV, g.orderH, g.orderV);
        std::vector<double> bestW = w, bestH = h;
        Objective best = cur;
        // r = cW / (cW + cH): bisection so that W / W' and H / H' come out equal
        double lo = 0.02, hi = 0.98, r = 0.5;
        Packing trial;
        for (int k = 0; k < opt.lrRounds; ++k) {
            std::vector<double> w2 = w, h2 = h;
            double LW, LH;
            lr.run(r / Wt, (1 - r) / Ht, opt.lrIter, reshapable, area, wMin, wMax, w2, h2, LW, LH);
            std::swap(w, w2);
            std::swap(h, h2);
            pack(trial);
            Objective o = objective(trial);
            if (better(o, best, scale)) {
                best = o;
                bestW = w;
                bestH = h;
            }
            std::swap(w, w2);
            std::swap(h, h2);
            if (LW / Wt > LH / Ht) lo = r;
            else hi = r;
            r = 0.5 * (lo + hi);
        }
        w = bestW;
        h = bestH;
        pack(P);
        cur = objective(P);
        st.solverSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - tl).count();
    }
    if (opt.reshape && opt.solver == ShapeSolver::Gurobi) {
        ShapeProblem sp;
        sp.n = n;
        sp.succH = &g.succH;
        sp.succV = &g.succV;
        sp.w = w;
        sp.h = h;
        sp.fixed = fixed;
        sp.fx = fx;
        sp.fy = fy;
        sp.reshapable = reshapable;
        sp.area.resize(n);
        sp.arMin.resize(n);
        sp.arMax.resize(n);
        for (int i = 0; i < n; ++i) {
            const Module& m = d.modules[nodeMod[i]];
            sp.area[i] = m.area;
            sp.arMin[i] = m.arMin;
            sp.arMax[i] = m.arMax;
        }
        sp.Wt = Wt;
        sp.Ht = Ht;
        ShapeResult sr = solveShapesGurobi(sp);
        st.solverSeconds = sr.seconds;
        if (sr.ok) {
            w = sp.w;
            h = sp.h;
            pack(P);
            cur = objective(P);
            useGreedy = false;
        } else {
            st.solverFailed = true;  // fall back to the heuristic
        }
    }

    auto runGreedy = [&]() {
        double step[2] = {0.1, 0.1};
        const double minStep = 1e-5;
        std::vector<double> saveW, saveH;
        Packing trial;
        for (int it = 0; it < opt.maxIter; ++it) {
            st.iterations = it + 1;
            double rw = P.W / Wt, rh = P.H / Ht;
            // the axis to shrink first: one with pre-placed violations, else the worse ratio
            int primary = P.violH > 0 ? 0 : P.violV > 0 ? 1 : (rw >= rh ? 0 : 1);
            bool accepted = false, any = false;
            for (int k = 0; k < 2 && !accepted; ++k) {
                int ax = k == 0 ? primary : 1 - primary;
                if (step[ax] < minStep) continue;
                any = true;
                double extent = ax == 0 ? P.W : P.H;
                const auto& slackMain = ax == 0 ? P.slackX : P.slackY;
                const auto& slackOther = ax == 0 ? P.slackY : P.slackX;
                saveW = w;
                saveH = h;
                bool changed = false;
                for (int i = 0; i < n; ++i) {
                    if (!reshapable[i] || slackMain[i] > 1e-9 * extent) continue;
                    const Module& m = d.modules[nodeMod[i]];
                    double& a = ax == 0 ? w[i] : h[i];   // dimension to shrink
                    double& b = ax == 0 ? h[i] : w[i];   // dimension that grows
                    // smallest value allowed by the aspect ratio and by the other axis' slack
                    double aMin = ax == 0 ? std::sqrt(m.area * m.arMin) : std::sqrt(m.area / m.arMax);
                    // The other dimension may grow into its slack. While the outline is still
                    // exceeded it may also use the room left inside the outline on that axis
                    // (needed when one axis is too long and the other too short); once the
                    // floorplan fits this is not allowed, so the bounding box only shrinks.
                    double room = cur.excess <= 0 ? 0.0
                                  : ax == 0     ? std::max(0.0, Ht - P.H)
                                                : std::max(0.0, Wt - P.W);
                    aMin = std::max(aMin, m.area / (b + std::max(0.0, slackOther[i]) + room));
                    double na = std::max(a * (1 - step[ax]), aMin);
                    if (na < a * (1 - 1e-12)) {
                        a = na;
                        b = m.area / na;
                        changed = true;
                    }
                }
                if (!changed) {
                    step[ax] = 0;  // nothing left to reshape on this axis for now
                    continue;
                }
                pack(trial);
                Objective o = objective(trial);
                if (better(o, cur, scale)) {
                    std::swap(P, trial);
                    cur = o;
                    accepted = true;
                    ++st.accepted;
                    step[ax] = std::min(0.3, step[ax] * 1.5);
                    if (step[1 - ax] < minStep) step[1 - ax] = 0.02;  // the other axis may have new room
                } else {
                    w = saveW;
                    h = saveH;
                    step[ax] *= 0.5;
                }
            }
            if (!any) break;
        }
    };
    if (useGreedy) {
        runGreedy();
        if (opt.solver == ShapeSolver::Lagrange) {
            // also the heuristic alone from the original shapes; keep the better result
            std::vector<double> wl = w, hl = h;
            Packing Pl = P;
            Objective cl = cur;
            w = w0;
            h = h0;
            P = P0;
            cur = cur0;
            runGreedy();
            if (!better(cur, cl, scale)) {
                w = std::move(wl);
                h = std::move(hl);
                P = std::move(Pl);
                cur = cl;
            }
        }
    }

    Floorplan out;
    out.design = in.design;
    out.W = in.W;
    out.H = in.H;
    out.place.resize(nm);
    for (int m = 0; m < nm; ++m) {
        const Placement& p = in.place[m];
        Placement& q = out.place[m];
        q.kind = p.kind;
        int i = firstNode[m];
        if (isFixed(m)) {
            q.rects = p.rects;
        } else if (p.isRect()) {
            q.rects = {{P.x[i], P.y[i], w[i], h[i]}};
        } else {  // movable rectilinear module: move all pieces together
            double dx = P.x[i] - box[i].x, dy = P.y[i] - box[i].y;
            for (Rect r : p.rects) {
                r.x += dx;
                r.y += dy;
                q.rects.push_back(r);
            }
        }
    }
    st.finalW = P.W;
    st.finalH = P.H;
    st.fixedViolation = P.violH + P.violV;
    st.fitsOutline = st.fixedViolation <= 1e-9 * scale && P.W <= Wt * (1 + 1e-12) && P.H <= Ht * (1 + 1e-12);
    st.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (stats) *stats = st;
    return out;
}

}  // namespace tofu
