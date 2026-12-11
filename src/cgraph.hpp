// Constraint graphs (paper Section III-B-1).
//
// Gh: edge i -> j means x_i + w_i <= x_j (j right of i).
// Gv: edge i -> j means y_i + h_i <= y_j (j above i).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "geometry.hpp"

namespace tofu {

// How the relative position of two modules is decided.
//   Tofu: the paper's rules (containment -> shortest escape; disjoint on both axes ->
//         centre-distance rule of [5]; otherwise the axis with the longer overlap of
//         projections becomes the *other* constraint graph, e.g. longer y-overlap -> Gh).
//   Ufo:  the rules of [5] as described in TOFU Fig. 2 (overlapping: overlap region taller
//         than wide -> Gv; otherwise compare centre distances), used as a baseline.
enum class CgRule { Tofu, Ufo };
bool parseCgRule(const std::string& s, CgRule& r);
const char* cgRuleName(CgRule r);

enum class Axis { H, V };
struct Relation {
    Axis axis;
    bool aFirst;  // true: a is left of (H) / below (V) b
};

// Relative position of rectangles a and b. Directions always follow the centre order
// (smaller centre first, ties broken by aBeforeB), which keeps both graphs acyclic.
Relation relate(const Rect& a, const Rect& b, bool aBeforeB, CgRule rule);

// Square bit matrix.
class BitMatrix {
public:
    explicit BitMatrix(int n = 0) : n_(n), words_((n + 63) / 64), bits_(static_cast<size_t>(n) * words_, 0) {}
    bool get(int r, int c) const { return (row(r)[c >> 6] >> (c & 63)) & 1ULL; }
    void set(int r, int c) { row(r)[c >> 6] |= 1ULL << (c & 63); }
    uint64_t* row(int r) { return bits_.data() + static_cast<size_t>(r) * words_; }
    const uint64_t* row(int r) const { return bits_.data() + static_cast<size_t>(r) * words_; }
    int words() const { return words_; }

private:
    int n_, words_;
    std::vector<uint64_t> bits_;
};

struct ConstraintGraph {
    int n = 0;
    std::vector<std::vector<int>> succH, succV, predH, predV;
    std::vector<int> orderH, orderV;  // topological orders (by centre x / centre y)

    void addEdge(Axis a, int from, int to);
    size_t numEdges() const;
};

struct CgStats {
    size_t dtEdges = 0;        // Delaunay neighbour pairs
    size_t addedEdges = 0;     // edges added for pairs left unrelated (completion step)
    size_t removedEdges = 0;   // transitively implied edges removed at the end
    size_t edgesH = 0, edgesV = 0;
    double seconds = 0;
};

// Builds Gh and Gv from the current rectangles (one per module; bounding boxes of
// rectilinear modules): Delaunay neighbours are related directly, then every pair that is
// still unrelated in the transitive closure gets an edge (pairs processed by increasing
// centre distance), so every pair of modules is constrained. Finally, edges implied by
// others are removed (transitive reduction); the constraints stay the same.
ConstraintGraph buildConstraintGraph(const std::vector<Rect>& rects, CgRule rule, CgStats* stats = nullptr);

}  // namespace tofu
