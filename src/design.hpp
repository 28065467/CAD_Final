// Problem instance: modules, IO pads and nets, read from GSRC Bookshelf files.
#pragma once

#include <string>
#include <unordered_map>
#include <vector>

namespace tofu {

// Soft: area fixed, shape free within [arMin, arMax].
// Hard: size fixed (w0 x h0), only the location may change.
// Fixed: pre-placed module (PPM), neither shape nor location may change.
enum class Kind { Soft, Hard, Fixed };

const char* kindName(Kind k);
bool parseKind(const std::string& s, Kind& k);

struct Module {
    std::string name;
    Kind kind = Kind::Soft;
    double area = 0;            // required area
    double w0 = 0, h0 = 0;      // given size (hard modules only)
    double arMin = 0.33, arMax = 3.0;  // allowed width / height (soft modules only)
};

struct Pad {
    std::string name;
    double x = 0, y = 0;  // raw coordinates from the .pl file
};

// Pins sit at module centres (paper assumption), so a net is a set of modules and pads.
struct Net {
    std::vector<int> mods;
    std::vector<int> pads;
};

struct Design {
    std::string name;
    std::vector<Module> modules;
    std::vector<Pad> pads;
    std::vector<Net> nets;
    std::unordered_map<std::string, int> modIndex, padIndex;
    double totalArea = 0;
    double padMaxX = 0, padMaxY = 0;  // used to scale pads to the actual outline

    int numModules() const { return static_cast<int>(modules.size()); }
};

// Reads <prefix>.blocks, <prefix>.nets and <prefix>.pl.
// allSoft: treat hard blocks as soft with AR in [0.33, 3] (paper setting for GSRC / MCNC).
// Throws std::runtime_error on malformed input.
Design readBookshelf(const std::string& prefix, bool allSoft);

// Paper setting: GSRC and MCNC blocks are soft; detected from the path.
bool defaultAllSoft(const std::string& prefix);

}  // namespace tofu
