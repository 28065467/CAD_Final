#include "evaluate.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <sstream>

namespace tofu {

namespace {
constexpr double kRelTol = 1e-6;
}

double hpwl(const Design& d, const Floorplan& fp, double actualW, double actualH) {
    // Pads are scaled with the actual outline, as in Corblivar: pad * outline / max pad coordinate.
    double sx = d.padMaxX > 0 ? actualW / d.padMaxX : 1.0;
    double sy = d.padMaxY > 0 ? actualH / d.padMaxY : 1.0;
    std::vector<double> cx(d.modules.size()), cy(d.modules.size());
    for (size_t i = 0; i < d.modules.size(); ++i) {
        Rect b = fp.place[i].bbox();  // pins at the centre of the module's bounding box
        cx[i] = b.cx();
        cy[i] = b.cy();
    }
    double total = 0;
    for (const Net& n : d.nets) {
        if (n.mods.empty() && n.pads.empty()) continue;
        double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
        for (int m : n.mods) {
            x0 = std::min(x0, cx[m]); x1 = std::max(x1, cx[m]);
            y0 = std::min(y0, cy[m]); y1 = std::max(y1, cy[m]);
        }
        for (int p : n.pads) {
            double px = d.pads[p].x * sx, py = d.pads[p].y * sy;
            x0 = std::min(x0, px); x1 = std::max(x1, px);
            y0 = std::min(y0, py); y1 = std::max(y1, py);
        }
        total += (x1 - x0) + (y1 - y0);
    }
    return total;
}

Metrics evaluate(const Design& d, const Floorplan& fp) {
    Metrics m;
    m.actualW = fp.actualW();
    m.actualH = fp.actualH();
    m.hpwl = hpwl(d, fp, m.actualW, m.actualH);
    m.wsPct = 100.0 * (1.0 - d.totalArea / (m.actualW * m.actualH));
    m.wsOutlinePct = 100.0 * (1.0 - d.totalArea / (fp.W * fp.H));
    return m;
}

Legality checkLegality(const Design& d, const Floorplan& fp, double tol, size_t maxMessages) {
    Legality L;
    auto report = [&](const std::string& msg) {
        if (L.messages.size() < maxMessages) L.messages.push_back(msg);
        ++L.count;
    };
    const double t2 = 2 * tol;  // error of a size computed from two rounded coordinates

    struct Item { int mod; Rect r; };
    std::vector<Item> items;
    for (size_t i = 0; i < d.modules.size(); ++i) {
        const Module& m = d.modules[i];
        const Placement& p = fp.place[i];
        const std::string& n = m.name;
        if (p.rects.empty()) { report(n + ": no shape"); continue; }

        // kind: the floorplan may only turn a module into a pre-placed (fixed) one
        if (p.kind != m.kind && p.kind != Kind::Fixed)
            report(n + ": kind " + kindName(p.kind) + " but design says " + kindName(m.kind));

        bool positive = true;
        for (const Rect& r : p.rects)
            if (!(r.w > 0 && r.h > 0)) positive = false;
        if (!positive) { report(n + ": non-positive size"); continue; }

        if (m.kind == Kind::Hard) {
            if (!p.isRect()) {
                report(n + ": hard module must be a rectangle");
            } else {
                const Rect& r = p.rect();
                bool same = std::abs(r.w - m.w0) <= t2 && std::abs(r.h - m.h0) <= t2;
                bool rotated = std::abs(r.w - m.h0) <= t2 && std::abs(r.h - m.w0) <= t2;
                if (!same && !rotated) {
                    std::ostringstream s;
                    s << n << ": hard size " << r.w << "x" << r.h << " != " << m.w0 << "x" << m.h0;
                    report(s.str());
                }
            }
        } else {
            double areaUpper = 0;  // largest area consistent with the rounding
            for (const Rect& r : p.rects) areaUpper += (r.w + t2) * (r.h + t2);
            if (areaUpper < m.area * (1 - kRelTol)) {
                std::ostringstream s;
                s << n << ": area " << p.area() << " < " << m.area;
                report(s.str());
            }
            if (p.isRect()) {
                const Rect& r = p.rect();
                double arHi = (r.w + t2) / std::max(r.h - t2, 1e-12);
                double arLo = std::max(r.w - t2, 0.0) / (r.h + t2);
                if (arHi < m.arMin * (1 - kRelTol) || arLo > m.arMax * (1 + kRelTol)) {
                    std::ostringstream s;
                    s << n << ": aspect ratio " << r.w / r.h << " outside [" << m.arMin << ", " << m.arMax << "]";
                    report(s.str());
                }
            }
        }

        // rectilinear module: its rectangles must form one connected shape
        if (!p.isRect() && !connectedRects(p.rects, tol)) report(n + ": rectangles are not connected");

        for (const Rect& r : p.rects) {
            if (r.x < -tol || r.y < -tol || r.x1() > fp.W * (1 + kRelTol) + tol ||
                r.y1() > fp.H * (1 + kRelTol) + tol) {
                std::ostringstream s;
                s << n << ": outside outline (" << r.x << "," << r.y << "," << r.x1() << "," << r.y1()
                  << ") vs (" << fp.W << "," << fp.H << ")";
                report(s.str());
            }
            items.push_back({static_cast<int>(i), r});
        }
    }

    // Overlaps: sweep over x; two rectangles conflict if they intersect by more than tol on
    // both axes. Rectangles of the same module must not overlap each other either.
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.r.x < b.r.x; });
    std::vector<size_t> active;
    for (size_t k = 0; k < items.size(); ++k) {
        const Rect& r = items[k].r;
        active.erase(std::remove_if(active.begin(), active.end(),
                                    [&](size_t j) { return items[j].r.x1() <= r.x + tol; }),
                     active.end());
        for (size_t j : active) {
            const Rect& q = items[j].r;
            if (overlapLen(r.y, r.y1(), q.y, q.y1()) > tol && overlapLen(r.x, r.x1(), q.x, q.x1()) > tol) {
                const std::string& a = d.modules[items[j].mod].name;
                const std::string& b = d.modules[items[k].mod].name;
                report(items[j].mod == items[k].mod ? a + ": its rectangles overlap" : "overlap " + a + " " + b);
            }
        }
        active.push_back(k);
    }
    return L;
}

}  // namespace tofu
