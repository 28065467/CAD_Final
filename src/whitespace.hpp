// Grid-based whitespace detection (paper Section III-C).
//
// The region [0, W] x [0, H] is cut into nx x ny cells. A cell is empty if no module
// overlaps its interior, so every whitespace found is real whitespace (narrow slivers
// smaller than a cell are not seen). Each cell keeps a module count, so modules can be
// removed, moved and allowed to overlap during module relocation.
#pragma once

#include <vector>

#include "design.hpp"
#include "floorplan.hpp"
#include "geometry.hpp"

namespace tofu {

// A rectangle of cells: lower-left cell (r, c) = (row, column), h rows, w columns.
struct CellRect {
    int r = 0, c = 0, h = 0, w = 0;
    int cells() const { return h * w; }
};

class WsGrid {
public:
    // cell: target cell size; the grid has at most maxCells cells per axis.
    WsGrid(double W, double H, double cell, int maxCells);

    // Adds (delta = +1) or removes (delta = -1) a rectangle; parts outside are clipped.
    void add(const Rect& r, int delta);

    bool empty(int r, int c) const { return cnt_[idx(r, c)] == 0; }
    int nx() const { return nx_; }
    int ny() const { return ny_; }
    double cw() const { return cw_; }
    double ch() const { return ch_; }

    // Largest (by area) empty rectangle whose lower-left cell is (r, c); h = w = 0 if
    // (r, c) is occupied.
    CellRect largestAt(int r, int c) const;
    Rect toReal(const CellRect& cr) const;
    // Cells covered (partly) by a real rectangle: columns [c0, c1), rows [r0, r1).
    void cellRange(const Rect& rect, int& r0, int& r1, int& c0, int& c1) const;
    double emptyArea() const;

private:
    int idx(int r, int c) const { return r * nx_ + c; }
    void recomputeUp(int c0, int c1);

    int nx_, ny_;
    double cw_, ch_;
    std::vector<int> cnt_;  // modules covering each cell
    std::vector<int> up_;   // number of empty cells from (r, c) upwards, (r, c) included
};

// A module next to a whitespace rectangle w.
struct Adjacent {
    int mod;
    int side;       // where the module is: 0 above w, 1 right of w, 2 left of w
    double common;  // length of the common edge
};

// Modules touching w on its top, right or left side (modules below w are not returned),
// sorted top, right, left and by decreasing common edge. A module touches a side if its
// facing edge lies within one cell (cw, ch) of it, since w is snapped to the grid.
// Every module is returned (callers skip fixed or rectilinear ones as they need);
// rectilinear modules are represented by their bounding box.
std::vector<Adjacent> adjacentModules(const Design& d, const Floorplan& fp, const Rect& w, double cw, double ch);

// Cell size used by default: frac * sqrt(median module area).
double defaultCellSize(const Design& d, double frac);

}  // namespace tofu
