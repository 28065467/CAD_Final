#include "socp.hpp"

#include <chrono>
#include <cmath>
#include <cstdlib>

#ifdef TOFU_GUROBI
extern "C" {
#include "gurobi_c.h"
}
#endif

namespace tofu {

#ifndef TOFU_GUROBI

bool gurobiAvailable() { return false; }

ShapeResult solveShapesGurobi(ShapeProblem&) {
    ShapeResult r;
    r.message = "built without Gurobi (use make GUROBI=1)";
    return r;
}

#else

bool gurobiAvailable() { return true; }

namespace {

GRBenv* sharedEnv() {
    static GRBenv* env = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        // TOFU_GRB_LOG=1 shows Gurobi's log (for profiling)
        int log = std::getenv("TOFU_GRB_LOG") ? 1 : 0;
        if (GRBemptyenv(&env) || GRBsetintparam(env, "OutputFlag", log) || GRBsetintparam(env, "Threads", 1) ||
            GRBstartenv(env)) {
            env = nullptr;
        }
    }
    return env;
}

}  // namespace

ShapeResult solveShapesGurobi(ShapeProblem& p) {
    auto t0 = std::chrono::steady_clock::now();
    ShapeResult res;
    GRBenv* env = sharedEnv();
    if (!env) {
        res.message = "cannot start Gurobi (license?)";
        return res;
    }
    const int n = p.n;
    // variables: x[n], y[n], w[n], h[n], W, H, sW, sH
    const int X = 0, Y = n, Wv = 2 * n, Hv = 3 * n, BW = 4 * n, BH = 4 * n + 1, SW = 4 * n + 2, SH = 4 * n + 3;
    const int nv = 4 * n + 4;
    const double big = 1e3;  // penalty on exceeding the outline
    std::vector<double> lb(nv, 0.0), ub(nv, GRB_INFINITY), obj(nv, 0.0);
    for (int i = 0; i < n; ++i) {
        if (p.fixed[i]) {
            lb[X + i] = ub[X + i] = p.fx[i];
            lb[Y + i] = ub[Y + i] = p.fy[i];
        }
        if (!p.reshapable[i] || p.fixed[i]) {
            lb[Wv + i] = ub[Wv + i] = p.w[i];
            lb[Hv + i] = ub[Hv + i] = p.h[i];
        } else {
            lb[Wv + i] = std::sqrt(p.area[i] * p.arMin[i]) * (1 - 1e-9);
            lb[Hv + i] = std::sqrt(p.area[i] / p.arMax[i]) * (1 - 1e-9);
        }
    }
    obj[BW] = obj[BH] = 1.0;
    obj[SW] = obj[SH] = big;

    GRBmodel* m = nullptr;
    int err = GRBnewmodel(env, &m, "eq2", nv, obj.data(), lb.data(), ub.data(), nullptr, nullptr);
    auto fail = [&](const char* what) {
        res.message = std::string(what) + ": " + GRBgeterrormsg(env);
        if (m) GRBfreemodel(m);
        res.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        return res;
    };
    if (err) return fail("GRBnewmodel");

    auto lin = [&](std::vector<int> idx, std::vector<double> val, char sense, double rhs) {
        return GRBaddconstr(m, static_cast<int>(idx.size()), idx.data(), val.data(), sense, rhs, nullptr);
    };
    for (int i = 0; i < n && !err; ++i) {
        for (int j : (*p.succH)[i]) err = err || lin({X + i, Wv + i, X + j}, {1, 1, -1}, GRB_LESS_EQUAL, 0);
        for (int j : (*p.succV)[i]) err = err || lin({Y + i, Hv + i, Y + j}, {1, 1, -1}, GRB_LESS_EQUAL, 0);
        // only modules without successors can define the extent
        if ((*p.succH)[i].empty()) err = err || lin({X + i, Wv + i, BW}, {1, 1, -1}, GRB_LESS_EQUAL, 0);
        if ((*p.succV)[i].empty()) err = err || lin({Y + i, Hv + i, BH}, {1, 1, -1}, GRB_LESS_EQUAL, 0);
        if (p.reshapable[i] && !p.fixed[i]) {
            // arMin * h <= w <= arMax * h
            err = err || lin({Wv + i, Hv + i}, {1, -p.arMin[i]}, GRB_GREATER_EQUAL, 0);
            err = err || lin({Wv + i, Hv + i}, {1, -p.arMax[i]}, GRB_LESS_EQUAL, 0);
            // w * h >= area  (rotated cone)
            int qr = Wv + i, qc = Hv + i;
            double qv = 1.0;
            err = err || GRBaddqconstr(m, 0, nullptr, nullptr, 1, &qr, &qc, &qv, GRB_GREATER_EQUAL, p.area[i], nullptr);
        }
    }
    err = err || lin({BW, SW}, {1, -1}, GRB_LESS_EQUAL, p.Wt);
    err = err || lin({BH, SH}, {1, -1}, GRB_LESS_EQUAL, p.Ht);
    if (err) return fail("building the model");

    if (GRBoptimize(m)) return fail("GRBoptimize");
    int status = 0;
    GRBgetintattr(m, GRB_INT_ATTR_STATUS, &status);
    if (status != GRB_OPTIMAL && status != GRB_SUBOPTIMAL) {
        res.message = "Gurobi status " + std::to_string(status);
        GRBfreemodel(m);
        res.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        return res;
    }
    std::vector<double> sol(nv);
    if (GRBgetdblattrarray(m, GRB_DBL_ATTR_X, 0, nv, sol.data())) return fail("reading the solution");
    for (int i = 0; i < n; ++i) {
        if (!p.reshapable[i] || p.fixed[i]) continue;
        double w = sol[Wv + i], h = sol[Hv + i];
        // exact area, same aspect ratio (the cone may leave w * h slightly off a)
        double s = std::sqrt(p.area[i] / (w * h));
        w *= s;
        h *= s;
        // aspect ratio within range despite solver tolerances
        double wMin = std::sqrt(p.area[i] * p.arMin[i]), wMax = std::sqrt(p.area[i] * p.arMax[i]);
        w = std::fmin(std::fmax(w, wMin), wMax);
        p.w[i] = w;
        p.h[i] = p.area[i] / w;
    }
    res.ok = true;
    res.W = sol[BW];
    res.H = sol[BH];
    GRBfreemodel(m);
    res.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return res;
}

#endif

}  // namespace tofu
