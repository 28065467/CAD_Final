// Module-relocation-based whitespace removal (paper Algorithm 1).
//
// One pass: scan the grid from the lower-left corner row by row. For each empty cell not
// yet covered by a whitespace handled in this pass, take the largest empty rectangle w
// with that cell as lower-left corner (skipped if its aspect ratio exceeds 9). The modules
// adjacent to w (top, then right, then left; longer common edge first; modules below are
// skipped) are tried one by one: the module is removed, the largest whitespace w' at the
// same corner is computed again, and the module is put at the lower-left corner of w'
// (soft modules take the aspect ratio of w', clamped to their range). The move is kept if
// the module then overlaps other modules (or leaves the outline) by less than 10% of its
// area. After the pass the floorplan is legalized.
// Passes are repeated while the result improves. Results are compared by the excess over
// the fixed outline first (so an overlap-free floorplan that is still too large can be
// repaired), then whitespace, then HPWL. A pass that does not improve is discarded.
// Extension (not in the paper): when a pass is discarded, it is retried with at most half
// as many moves (the first ones in scan order), until no move is allowed; disable with
// adaptive = false to get the paper's behaviour (stop at the first discarded pass).
// Extension (not in the paper): pre-placed modules can make legalization leave overlaps
// (a movable module cannot fit between the outline border and a pre-placed module). The
// whitespace scan above rarely moves that module, so before the passes a repair pass moves
// every movable rectangular module that overlaps a pre-placed one to an empty grid
// rectangle that holds it without any overlap (the one that enlarges the bounding box the
// least, then the nearest), then legalizes. It is
// repeated while it helps (at most repairPasses times); disable with repair = false.
#pragma once

#include <vector>

#include "design.hpp"
#include "floorplan.hpp"
#include "legalize.hpp"

namespace tofu {

struct RelocateOptions {
    LegalizeOptions leg;
    int maxPasses = 50;
    double maxOverlap = 0.10;   // allowed overlap, fraction of the module's area
    double maxWsAspect = 9.0;   // whitespace with a larger aspect ratio is skipped
    double cellFrac = 0.10;     // grid cell = cellFrac * sqrt(median module area)
    int maxCells = 2048;        // per axis
    bool adaptive = true;       // retry a discarded pass with fewer moves
    bool repair = true;         // move modules overlapping pre-placed ones first
    int repairPasses = 5;
};

struct RelocatePass {
    bool repair = false;  // a repair pass (see above), not a whitespace scan
    int maxMoves = 0;     // move limit of this pass (-1: none)
    int attempts = 0, moves = 0, whitespaces = 0;
    bool legal = false, accepted = false;
    double excess = 0, ws = 0, hpwl = 0;  // after legalization
};

struct RelocateStats {
    std::vector<RelocatePass> passes;
    int acceptedPasses = 0;
    double seconds = 0;
};

// fp is normally the output of legalize(). The result is not worse; a result without
// overlaps is preferred to one with overlaps.
Floorplan relocate(const Design& d, const Floorplan& fp, const RelocateOptions& opt,
                   RelocateStats* stats = nullptr);

}  // namespace tofu
