// Optional exact solver for the shapes of Eq. (2) with Gurobi (as the paper does).
//
// Built only with `make GUROBI=1` (defines TOFU_GUROBI); otherwise gurobiAvailable()
// returns false and the legalizer uses its own heuristic.
//
// Model, for given constraint graphs:
//   min  P * (sW + sH) + W + H
//   s.t. x_i + w_i <= x_j            (Gh edges),   y_i + h_i <= y_j   (Gv edges)
//        x_i + w_i <= W,  y_i + h_i <= H,  W <= W' + sW,  H <= H' + sH
//        w_i * h_i >= a_i            (rotated second-order cone, soft modules)
//        arMin * h_i <= w_i <= arMax * h_i
//        fixed sizes for hard modules, fixed sizes and locations for fixed nodes
// where (W', H') is the fixed outline and P a large penalty. The paper's objective
// |W - W'| + |H - H'| would enlarge a floorplan that fits; W + H shrinks it instead.
#pragma once

#include <string>
#include <vector>

namespace tofu {

struct ShapeProblem {
    int n = 0;
    const std::vector<std::vector<int>>* succH = nullptr;
    const std::vector<std::vector<int>>* succV = nullptr;
    std::vector<double> w, h;        // in: current sizes; out: solved sizes
    std::vector<char> fixed;         // location and size fixed (fx, fy, w, h)
    std::vector<double> fx, fy;
    std::vector<char> reshapable;    // soft: area / aspect ratio below, else size fixed
    std::vector<double> area, arMin, arMax;
    double Wt = 0, Ht = 0;           // fixed outline
};

struct ShapeResult {
    bool ok = false;
    std::string message;
    double seconds = 0;
    double W = 0, H = 0;
};

bool gurobiAvailable();
ShapeResult solveShapesGurobi(ShapeProblem& p);

}  // namespace tofu
