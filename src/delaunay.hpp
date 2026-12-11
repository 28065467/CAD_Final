// Delaunay triangulation (Bowyer-Watson), used only to find neighbouring modules.
#pragma once

#include <utility>
#include <vector>

namespace tofu {

// Returns the edges (i < j) of a Delaunay triangulation of the points (x[i], y[i]).
// Points are perturbed by a tiny deterministic amount to avoid degenerate (collinear /
// co-circular) configurations, which are common for grid-aligned module centres.
// Exact duplicates get no edges (the constraint-graph completion relates them anyway).
std::vector<std::pair<int, int>> delaunayEdges(const std::vector<double>& x, const std::vector<double>& y);

}  // namespace tofu
