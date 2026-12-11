// Area-reallocation-based whitespace removal (paper Algorithm 2).
//
// Repeatedly: scan the whitespace from the lower-left corner; for a candidate whitespace
// w_i choose the soft module m_i that fills it best (adjacent on the top, right or left of
// w_i, longest common edge; skipped if the common edge is shorter than 20% of the
// module's facing edge); also take the other whitespaces next to m_i for which m_i is the
// best filler; cut the region "m_i + whitespaces" horizontally into slabs and fill it with
// the area of m_i from the bottom, so m_i becomes rectilinear and lower. Then legalize with
// every module lower than m_i and every reshaped module fixed; reshaped modules stay fixed.
//
// Choices where the paper gives no detail (see docs/report_notes.md):
//  * whitespaces = the rectangles of the same grid scan as Algorithm 1;
//  * a whitespace snapped to the grid is extended to touch m_i when the strip between them
//    is free; if the filled shape is not connected, only w_i is used, else m_i is skipped;
//  * "lower than m_i" = the module's top is not above the bottom of m_i's new shape;
//  * a step is kept if the outline excess and the whitespace do not get worse and HPWL
//    grows by at most hpwlTol (a single step rarely shrinks the bounding box by itself,
//    but frees room for the modules above).
#pragma once

#include <vector>

#include "design.hpp"
#include "floorplan.hpp"
#include "legalize.hpp"

namespace tofu {

struct ReallocateOptions {
    LegalizeOptions leg;
    double minCommon = 0.20;    // common edge / facing edge of the module, at least
    double maxWsAspect = 9.0;
    double cellFrac = 0.10;
    int maxCells = 2048;
    double hpwlTol = 0.001;     // relative HPWL increase allowed per step
    int maxAttempts = 2000;     // legalizations at most
};

struct ReallocateStats {
    int whitespaces = 0;    // candidate whitespaces looked at
    int noFiller = 0;       // no module can fill it (20% rule, hard / fixed modules only)
    int noGain = 0;         // filling would not lower the module
    int disconnected = 0;   // filled shape not connected
    int attempts = 0;       // legalizations run
    int rejected = 0;       // legalized but worse
    int accepted = 0;       // modules reshaped
    double seconds = 0;
};

Floorplan reallocate(const Design& d, const Floorplan& fp, const ReallocateOptions& opt,
                     ReallocateStats* stats = nullptr);

// Fills the union of disjoint rectangles from the bottom with the given area: the region is
// cut into horizontal slabs at every rectangle edge, each slab is taken completely until
// the area is used up, the last one partly. Vertically adjacent pieces with the same
// x-range are merged. Exposed for unit tests.
std::vector<Rect> fillFromBottom(const std::vector<Rect>& region, double area);

}  // namespace tofu
