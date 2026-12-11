// Soft-module sizing by Lagrangian relaxation (our own solver for Eq. (2) of the paper,
// which the paper solves as an SOCP with Gurobi; the paper also mentions Lagrangian
// relaxation [8]).
//
// For fixed constraint graphs Gh, Gv the problem
//     minimize  cW * W + cH * H
//     s.t.      x_u + w_u <= x_v  (u -> v in Gh),  0 <= x_u,  x_u + w_u <= W
//               y_u + h_u <= y_v  (u -> v in Gv),  0 <= y_u,  y_u + h_u <= H
//               w_u * h_u = a_u,  wMin_u <= w_u <= wMax_u   (soft modules; others fixed size)
// is convex (in w with h = a / w). With a multiplier per constraint, the Karush-Kuhn-Tucker
// conditions say the multipliers of Gh form a flow of value cW from the source to the sink
// (those of Gv: value cH). For such flows the Lagrangian is minimised by
//     w_u = clamp( sqrt(a_u * B_u / A_u) ),   A_u / B_u = flow through u in Gh / Gv,
// which is the closed form used here. The multipliers are updated as in Lagrangian
// gate sizing (Chen, Chu, Wong, TCAD 1999): each edge is scaled by (longest path through
// the edge / longest path), so flow concentrates on the critical paths, and is then
// projected back onto the flow conservation constraints. The best sizes seen are kept.
//
// Locations of fixed (pre-placed) nodes are not modelled: they are treated as ordinary
// nodes of constant size, and the caller evaluates the result with the real packing.
#pragma once

#include <vector>

namespace tofu {

class LagrangeSizer {
public:
    // succH / succV: successors of each node; orderH / orderV: topological orders.
    LagrangeSizer(const std::vector<std::vector<int>>& succH, const std::vector<std::vector<int>>& succV,
                  const std::vector<int>& orderH, const std::vector<int>& orderV);

    // One run of `iters` iterations for weights (cW, cH), starting from the multipliers of
    // the previous run (warm start) or uniform flows. w / h are updated for the nodes with
    // reshapable[i] (area, wMin, wMax per node) to the best sizes found for cW*W + cH*H.
    // Returns that best value; W / H receive the extents.
    double run(double cW, double cH, int iters, const std::vector<char>& reshapable, const std::vector<double>& area,
               const std::vector<double>& wMin, const std::vector<double>& wMax, std::vector<double>& w,
               std::vector<double>& h, double& W, double& H);

private:
    struct Axis {
        std::vector<int> from, to;                 // internal edges
        std::vector<std::vector<int>> out, in;     // edge ids per node
        std::vector<double> mult;                  // multipliers of internal edges
        std::vector<double> src, snk;              // multipliers of source / sink edges per node
        std::vector<int> order;
        std::vector<char> hasPred, hasSucc;
    };
    void build(Axis& a, const std::vector<std::vector<int>>& succ, const std::vector<int>& order);
    // flow conservation with total value v, keeping the proportions of each node's inputs
    static void project(Axis& a, double v);
    // longest paths for sizes s: arrival (start) and tail (from start to the sink)
    static double paths(const Axis& a, const std::vector<double>& s, std::vector<double>& arr,
                        std::vector<double>& tail);
    static void update(Axis& a, const std::vector<double>& s, const std::vector<double>& arr,
                       const std::vector<double>& tail, double L);

    int n_;
    Axis h_, v_;
    bool init_ = false;
};

}  // namespace tofu
