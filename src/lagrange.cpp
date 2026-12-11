#include "lagrange.hpp"

#include <algorithm>
#include <cmath>

namespace tofu {

LagrangeSizer::LagrangeSizer(const std::vector<std::vector<int>>& succH, const std::vector<std::vector<int>>& succV,
                             const std::vector<int>& orderH, const std::vector<int>& orderV)
    : n_(static_cast<int>(succH.size())) {
    build(h_, succH, orderH);
    build(v_, succV, orderV);
}

void LagrangeSizer::build(Axis& a, const std::vector<std::vector<int>>& succ, const std::vector<int>& order) {
    a.order = order;
    a.out.assign(n_, {});
    a.in.assign(n_, {});
    a.hasPred.assign(n_, 0);
    a.hasSucc.assign(n_, 0);
    for (int u = 0; u < n_; ++u)
        for (int v : succ[u]) {
            int e = static_cast<int>(a.from.size());
            a.from.push_back(u);
            a.to.push_back(v);
            a.out[u].push_back(e);
            a.in[v].push_back(e);
            a.hasSucc[u] = 1;
            a.hasPred[v] = 1;
        }
    a.mult.assign(a.from.size(), 1.0);
    a.src.assign(n_, 0.0);
    a.snk.assign(n_, 0.0);
    for (int u = 0; u < n_; ++u) {
        if (!a.hasPred[u]) a.src[u] = 1.0;
        if (!a.hasSucc[u]) a.snk[u] = 1.0;
    }
}

void LagrangeSizer::project(Axis& a, double v) {
    double total = 0;
    for (int u = 0; u < static_cast<int>(a.snk.size()); ++u) total += a.snk[u];
    if (total <= 0) return;
    for (double& s : a.snk) s *= v / total;
    // reverse topological order: the outputs of u are final when u is reached
    for (auto it = a.order.rbegin(); it != a.order.rend(); ++it) {
        int u = *it;
        double out = a.snk[u];
        for (int e : a.out[u]) out += a.mult[e];
        if (!a.hasPred[u]) {
            a.src[u] = out;
            continue;
        }
        double in = 0;
        for (int e : a.in[u]) in += a.mult[e];
        if (in > 0) {
            for (int e : a.in[u]) a.mult[e] *= out / in;
        } else {
            for (int e : a.in[u]) a.mult[e] = out / a.in[u].size();
        }
    }
}

double LagrangeSizer::paths(const Axis& a, const std::vector<double>& s, std::vector<double>& arr,
                            std::vector<double>& tail) {
    const int n = static_cast<int>(s.size());
    arr.assign(n, 0.0);
    tail.assign(n, 0.0);
    double L = 0;
    for (int u : a.order) {
        double p = 0;
        for (int e : a.in[u]) p = std::max(p, arr[a.from[e]] + s[a.from[e]]);
        arr[u] = p;
        L = std::max(L, p + s[u]);
    }
    for (auto it = a.order.rbegin(); it != a.order.rend(); ++it) {
        int u = *it;
        double t = 0;
        for (int e : a.out[u]) t = std::max(t, tail[a.to[e]]);
        tail[u] = s[u] + t;
    }
    return L;
}

void LagrangeSizer::update(Axis& a, const std::vector<double>& s, const std::vector<double>& arr,
                           const std::vector<double>& tail, double L) {
    if (L <= 0) return;
    for (size_t e = 0; e < a.mult.size(); ++e) {
        int u = a.from[e], v = a.to[e];
        a.mult[e] *= (arr[u] + s[u] + tail[v]) / L;
    }
    for (int u = 0; u < static_cast<int>(s.size()); ++u) {
        if (!a.hasSucc[u]) a.snk[u] *= (arr[u] + s[u]) / L;
    }
}

double LagrangeSizer::run(double cW, double cH, int iters, const std::vector<char>& reshapable,
                          const std::vector<double>& area, const std::vector<double>& wMin,
                          const std::vector<double>& wMax, std::vector<double>& w, std::vector<double>& h,
                          double& W, double& H) {
    project(h_, cW);
    project(v_, cH);
    std::vector<double> arrH, tailH, arrV, tailV, bestW = w, bestH = h;
    double best = -1;
    for (int it = 0; it <= iters; ++it) {
        if (it > 0 || init_) {
            // sizes minimising the Lagrangian for the current multipliers
            for (int u = 0; u < n_; ++u) {
                if (!reshapable[u]) continue;
                double A = h_.snk[u], B = v_.snk[u];
                for (int e : h_.out[u]) A += h_.mult[e];
                for (int e : v_.out[u]) B += v_.mult[e];
                double x;
                if (A <= 1e-300 && B <= 1e-300) x = w[u];
                else if (A <= 1e-300) x = wMax[u];
                else if (B <= 1e-300) x = wMin[u];
                else x = std::sqrt(area[u] * B / A);
                w[u] = std::clamp(x, wMin[u], wMax[u]);
                h[u] = area[u] / w[u];
            }
        }
        double LW = paths(h_, w, arrH, tailH);
        double LH = paths(v_, h, arrV, tailV);
        double val = cW * LW + cH * LH;
        if (best < 0 || val < best) {
            best = val;
            bestW = w;
            bestH = h;
            W = LW;
            H = LH;
        }
        if (it == iters) break;
        update(h_, w, arrH, tailH, LW);
        update(v_, h, arrV, tailV, LH);
        project(h_, cW);
        project(v_, cH);
    }
    init_ = true;
    w = bestW;
    h = bestH;
    return best;
}

}  // namespace tofu
