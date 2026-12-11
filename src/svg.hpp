// SVG drawing of a floorplan (soft = red, hard = blue, pre-placed = grey, as in the paper).
#pragma once

#include <string>

#include "design.hpp"
#include "floorplan.hpp"

namespace tofu {

struct SvgOptions {
    int sizePx = 800;      // longer side of the drawing
    bool labels = false;   // module names (only readable for small designs)
    std::string title;     // shown above the drawing
};

void writeSvg(const std::string& path, const Design& d, const Floorplan& fp, const SvgOptions& opt = {});

}  // namespace tofu
