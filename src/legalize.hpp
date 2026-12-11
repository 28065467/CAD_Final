// Constraint-graph-based floorplan legalization (paper Section III-B).
//
// The paper solves Eq. (2) as an SOCP with Gurobi. Here it is solved heuristically:
//   * locations: longest paths in Gh / Gv (every module as far left / down as the
//     constraints allow, i.e. the floorplan is squeezed towards the lower-left corner);
//   * soft-module shapes: iterative slack-based reshaping. Soft modules on a critical path
//     of the dimension that exceeds the outline the most get narrower (or lower), within
//     their aspect-ratio range and the slack they have in the other dimension; a step is
//     kept only if the objective improves, and the step size adapts.
// Objective (lexicographic): pre-placed-module violation, then the excess
// max(W/W', H/H') - 1 over the fixed outline (W', H'), then the area W*H, i.e. the
// whitespace, once the floorplan fits. Every pair of modules is related
// by the constraint graphs, so the result has no overlap whatever the shapes are.
#pragma once

#include <string>
#include <vector>

#include "cgraph.hpp"
#include "design.hpp"
#include "floorplan.hpp"

namespace tofu {

// Shape solver: our slack-based heuristic (greedy), our Lagrangian relaxation followed by
// the heuristic (lr, src/lagrange.hpp), or Gurobi on the SOCP of Eq. (2) (src/socp.hpp).
enum class ShapeSolver { Greedy, Lagrange, Gurobi };
bool parseShapeSolver(const std::string& s, ShapeSolver& v);

struct LegalizeOptions {
    CgRule rule = CgRule::Tofu;
    ShapeSolver solver = ShapeSolver::Lagrange;
    int maxIter = 3000;  // reshaping iterations
    int lrIter = 200;    // Lagrangian iterations per weight
    int lrRounds = 12;   // weights tried (bisection on cW / (cW + cH))
    bool reshape = true; // false: keep the input shapes (soft modules only normalised)
};

struct LegalizeStats {
    CgStats cg;
    int iterations = 0, accepted = 0;
    double initW = 0, initH = 0;   // packed with the initial shapes
    double finalW = 0, finalH = 0;
    double fixedViolation = 0;     // total amount by which pre-placed modules are pushed
    bool fitsOutline = false;
    double seconds = 0;
    double solverSeconds = 0;  // Gurobi
    bool solverFailed = false; // Gurobi failed, the heuristic was used instead
};

// Modules of kind Fixed keep their location and shape; hard modules and rectilinear
// modules keep their shape; soft rectangular modules get area = required area exactly.
// frozen (optional, one flag per module): modules treated like pre-placed ones in this
// call. Every rectangle of a fixed module is a separate fixed node, so fixed rectilinear
// modules keep their exact shape; a movable rectilinear module moves as its bounding box.
Floorplan legalize(const Design& d, const Floorplan& in, const LegalizeOptions& opt,
                   LegalizeStats* stats = nullptr, const std::vector<char>* frozen = nullptr);

}  // namespace tofu
