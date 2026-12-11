// Floorplan metrics and legality check. Mirrors scripts/fpeval.py, which is the
// independent reference implementation used to verify this code.
#pragma once

#include <string>
#include <vector>

#include "design.hpp"
#include "floorplan.hpp"

namespace tofu {

struct Metrics {
    double hpwl = 0;          // centre-to-centre, pads scaled to the actual outline
    double wsPct = 0;         // 100 * (1 - module area / actual bounding-box area)
    double wsOutlinePct = 0;  // 100 * (1 - module area / fixed-outline area)
    double actualW = 0, actualH = 0;
};

Metrics evaluate(const Design& d, const Floorplan& fp);

// HPWL alone, for a given actual outline (pads are scaled to it).
double hpwl(const Design& d, const Floorplan& fp, double actualW, double actualH);

struct Legality {
    bool legal() const { return count == 0; }
    size_t count = 0;                   // number of violations
    std::vector<std::string> messages;  // the first few, for reporting
};

constexpr double kDefaultTol = 1e-6;

// tol: absolute error allowed on each coordinate (see fpeval.py).
Legality checkLegality(const Design& d, const Floorplan& fp, double tol = kDefaultTol,
                       size_t maxMessages = 10);

}  // namespace tofu
