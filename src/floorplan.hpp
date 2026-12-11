// A floorplan: fixed outline plus the shape and location of every module.
#pragma once

#include <string>
#include <vector>

#include "design.hpp"
#include "geometry.hpp"

namespace tofu {

// Shape of one module: one rectangle, or several for a rectilinear module
// (produced by area reallocation, Algorithm 2 of the paper).
struct Placement {
    Kind kind = Kind::Soft;  // may differ from the design (e.g. a module chosen as PPM)
    std::vector<Rect> rects;

    bool isRect() const { return rects.size() == 1; }
    const Rect& rect() const { return rects.front(); }
    Rect& rect() { return rects.front(); }
    Rect bbox() const;
    double area() const;
};

struct Floorplan {
    std::string design;
    double W = 0, H = 0;               // fixed outline, lower-left at (0, 0)
    std::vector<Placement> place;      // indexed like Design::modules

    // Bounding box of all modules measured from the origin (actual outline).
    double actualW() const;
    double actualH() const;
};

// .fp format (one module per line; several "x y w h" groups for a rectilinear module):
//   Design <name>
//   Outline <W> <H>
//   NumModules <n>
//   <module> <soft|hard|fixed> <x> <y> <w> <h> [<x> <y> <w> <h> ...]
// Every module of the design must appear exactly once. Throws std::runtime_error.
Floorplan readFp(const std::string& path, const Design& d);
void writeFp(const std::string& path, const Design& d, const Floorplan& fp,
             const std::string& comment = "");

// Shortest decimal text that reads back as the same double.
std::string fmt(double v);

}  // namespace tofu
