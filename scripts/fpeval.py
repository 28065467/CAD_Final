#!/usr/bin/env python3
"""Independent floorplan checker and evaluator (kept separate from the C++ code).

Reads a Bookshelf design (.blocks/.nets/.pl) and a floorplan in our .fp format
(see README) and reports
  * legality: every module present once, shape (area / aspect ratio / hard size),
    inside the fixed outline, no overlap between modules
  * HPWL: centre-to-centre (pin offsets ignored), IO pads scaled to the actual
    outline as in Corblivar: pad *= actual_outline / max_pad_coordinate per axis
  * whitespace: 1 - total module area / (actual bounding-box area)

Usage: fpeval.py <design_prefix> <floorplan.fp> [--all-soft] [--tol=<abs>] [--json]
  design_prefix: e.g. benchmarks/gsrc/n100 (reads n100.blocks/.nets/.pl)
  --all-soft:    treat hard blocks as soft (paper setting for GSRC/MCNC);
                 default: on for gsrc/ and mcnc/ paths
  --tol=<abs>:   absolute coordinate tolerance (default 1e-6), e.g. for rounded input
"""
import json
import re
import sys

PT = re.compile(r"\(\s*([-\d.]+)\s*,\s*([-\d.]+)\s*\)")
REL_TOL = 1e-6     # relative tolerance for area / aspect-ratio / outline checks
ABS_TOL = 1e-6     # default absolute tolerance for coordinates (our own full-precision output)


class Design:
    def __init__(self, prefix, all_soft=False):
        self.name = prefix.rsplit("/", 1)[-1]
        self.modules = {}   # name -> dict(kind, area, w, h, ar_min, ar_max)
        self.order = []
        self.pads = {}      # name -> (x, y) raw coordinates from .pl
        self.nets = []      # list of lists of pin names
        with open(prefix + ".blocks") as f:
            for line in f:
                t = line.split()
                if len(t) < 2:
                    continue
                if t[1] == "softrectangular":
                    self._add(t[0], dict(kind="soft", area=float(t[2]),
                                         ar_min=float(t[3]), ar_max=float(t[4])))
                elif t[1] == "hardrectilinear":
                    pts = [(float(a), float(b)) for a, b in PT.findall(line)]
                    w = max(p[0] for p in pts) - min(p[0] for p in pts)
                    h = max(p[1] for p in pts) - min(p[1] for p in pts)
                    if all_soft:
                        self._add(t[0], dict(kind="soft", area=w * h, ar_min=0.33, ar_max=3.0))
                    else:
                        self._add(t[0], dict(kind="hard", area=w * h, w=w, h=h))
                elif t[1] == "terminal":
                    self.pads[t[0]] = None
        with open(prefix + ".pl") as f:
            for line in f:
                t = line.split()
                if len(t) >= 3 and t[0] in self.pads:
                    self.pads[t[0]] = (float(t[1]), float(t[2]))
        missing = [p for p, v in self.pads.items() if v is None]
        if missing:
            raise ValueError(f"{len(missing)} pad(s) without coordinates, e.g. {missing[0]}")
        with open(prefix + ".nets") as f:
            cur, left = None, 0
            for line in f:
                t = line.split()
                if not t:
                    continue
                if t[0] == "NetDegree":
                    left = int(t[2] if t[1] == ":" else t[1].lstrip(":"))
                    cur = []
                    self.nets.append(cur)
                elif left > 0:
                    if t[0] not in self.modules and t[0] not in self.pads:
                        raise ValueError(f"net pin {t[0]} is neither module nor pad")
                    cur.append(t[0])
                    left -= 1
        self.total_area = sum(m["area"] for m in self.modules.values())

    def _add(self, name, m):
        if name in self.modules:
            raise ValueError(f"duplicate module {name}")
        self.modules[name] = m
        self.order.append(name)


def load_fp(path):
    """Read a .fp file -> (outline (W, H), {name: (kind, [(x, y, w, h), ...])}).

    A module line holds one "x y w h" group per rectangle (several for a rectilinear module).
    """
    outline, mods = None, {}
    with open(path) as f:
        for line in f:
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            t = line.split()
            if t[0] == "Outline":
                outline = (float(t[1]), float(t[2]))
            elif t[0] in ("Design", "NumModules"):
                continue
            else:
                if t[0] in mods:
                    raise ValueError(f"{path}: module {t[0]} listed twice")
                if len(t) < 6 or (len(t) - 2) % 4:
                    raise ValueError(f"{path}: {t[0]}: expected <name> <kind> (x y w h)+")
                if t[1] not in ("soft", "hard", "fixed"):
                    raise ValueError(f"{path}: {t[0]}: bad kind {t[1]}")
                v = [float(a) for a in t[2:]]
                mods[t[0]] = (t[1], [tuple(v[i:i + 4]) for i in range(0, len(v), 4)])
    if outline is None:
        raise ValueError(f"{path}: no Outline line")
    return outline, mods


def overlaps(rects, tol=ABS_TOL):
    """Pairs of rectangles whose intersection is wider and taller than tol (sweep on x)."""
    ev = sorted(range(len(rects)), key=lambda i: rects[i][1])
    active, bad = [], []
    for i in ev:
        n, x0, y0, x1, y1 = rects[i]
        active = [j for j in active if rects[j][3] > x0 + tol]
        for j in active:
            _, a0, b0, a1, b1 = rects[j]
            if min(y1, b1) - max(y0, b0) > tol and min(x1, a1) - max(x0, a0) > tol:
                bad.append((rects[j][0], n))
        active.append(i)
    return bad


def connected(rs, tol):
    """True if the rectangles (x, y, w, h) form one shape (sharing edges of positive length or overlapping)."""
    parent = list(range(len(rs)))

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a
    for a in range(len(rs)):
        for b in range(a + 1, len(rs)):
            ax, ay, aw, ah = rs[a]
            bx, by, bw, bh = rs[b]
            ox = min(ax + aw, bx + bw) - max(ax, bx)
            oy = min(ay + ah, by + bh) - max(ay, by)
            # touching along an edge of positive length, or overlapping (reported separately)
            if (ox > tol and oy >= -tol) or (oy > tol and ox >= -tol):
                parent[find(a)] = find(b)
    return len({find(a) for a in range(len(rs))}) == 1


def evaluate(design, outline, mods, tol=ABS_TOL):
    """Check and measure a floorplan.

    tol is the absolute error allowed on every coordinate. Floorplans printed with
    limited precision (Corblivar: 6 significant digits) need tol of about the rounding
    step; sizes then have error up to 2*tol, which the area / AR checks account for.
    Rectilinear modules (several rectangles): area = sum of the rectangles, which must be
    connected and must not overlap each other; the aspect ratio is not checked; the pin
    is at the centre of the bounding box.
    """
    viol = []
    t2 = 2 * tol
    W, H = outline
    for name in design.order:
        if name not in mods:
            viol.append(f"missing module {name}")
    for name in mods:
        if name not in design.modules:
            viol.append(f"unknown module {name}")
    rects, centre = [], {}
    for name, (kind, rs) in mods.items():
        m = design.modules.get(name)
        if m is None:
            continue
        if kind != m["kind"] and kind != "fixed":
            viol.append(f"{name}: kind {kind} but design says {m['kind']}")
        if any(w <= 0 or h <= 0 for _, _, w, h in rs):
            viol.append(f"{name}: non-positive size")
            continue
        if m["kind"] == "hard":
            if len(rs) != 1:
                viol.append(f"{name}: hard module must be a rectangle")
            else:
                _, _, w, h = rs[0]
                ok = (abs(w - m["w"]) <= t2 and abs(h - m["h"]) <= t2) or \
                     (abs(w - m["h"]) <= t2 and abs(h - m["w"]) <= t2)
                if not ok:
                    viol.append(f"{name}: hard size {w}x{h} != {m['w']}x{m['h']}")
        else:
            area = sum(w * h for _, _, w, h in rs)
            if sum((w + t2) * (h + t2) for _, _, w, h in rs) < m["area"] * (1 - REL_TOL):
                viol.append(f"{name}: area {area:.3f} < {m['area']}")
            if len(rs) == 1:
                _, _, w, h = rs[0]
                ar_hi = (w + t2) / max(h - t2, 1e-12)   # largest AR consistent with the rounding
                ar_lo = max(w - t2, 0.0) / (h + t2)     # smallest AR consistent with the rounding
                if ar_hi < m["ar_min"] * (1 - REL_TOL) or ar_lo > m["ar_max"] * (1 + REL_TOL):
                    viol.append(f"{name}: aspect ratio {w / h:.4f} outside [{m['ar_min']}, {m['ar_max']}]")
        if len(rs) > 1 and not connected(rs, tol):
            viol.append(f"{name}: rectangles are not connected")
        for x, y, w, h in rs:
            if x < -tol or y < -tol or x + w > W * (1 + REL_TOL) + tol or y + h > H * (1 + REL_TOL) + tol:
                viol.append(f"{name}: outside outline ({x},{y},{x+w},{y+h}) vs ({W},{H})")
            rects.append((name, x, y, x + w, y + h))
        bx0 = min(r[0] for r in rs)
        by0 = min(r[1] for r in rs)
        bx1 = max(r[0] + r[2] for r in rs)
        by1 = max(r[1] + r[3] for r in rs)
        centre[name] = ((bx0 + bx1) / 2, (by0 + by1) / 2)
    for a, b in overlaps(rects, tol):
        viol.append(f"{a}: its rectangles overlap" if a == b else f"overlap {a} {b}")

    aw = max(r[3] for r in rects)
    ah = max(r[4] for r in rects)
    px = max((p[0] for p in design.pads.values()), default=0)
    py = max((p[1] for p in design.pads.values()), default=0)
    sx = aw / px if px > 0 else 1.0
    sy = ah / py if py > 0 else 1.0
    hpwl = 0.0
    for net in design.nets:
        xs, ys = [], []
        for p in net:
            if p in centre:
                c = centre[p]
            elif p in design.pads:
                c = (design.pads[p][0] * sx, design.pads[p][1] * sy)
            else:
                continue
            xs.append(c[0])
            ys.append(c[1])
        if xs:
            hpwl += (max(xs) - min(xs)) + (max(ys) - min(ys))
    return dict(design=design.name, legal=not viol, violations=len(viol),
                outside_violations=sum("outside outline" in v for v in viol),
                first_violations=viol[:10], hpwl=hpwl,
                ws_pct=100.0 * (1 - design.total_area / (aw * ah)),
                ws_outline_pct=100.0 * (1 - design.total_area / (W * H)),
                actual_w=aw, actual_h=ah, outline_w=W, outline_h=H)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if len(args) != 2:
        print(__doc__)
        return 2
    prefix, fp = args
    all_soft = "--all-soft" in sys.argv or "/gsrc/" in prefix or "/mcnc/" in prefix
    tol = ABS_TOL
    for a in sys.argv:
        if a.startswith("--tol="):
            tol = float(a.split("=", 1)[1])
    d = Design(prefix, all_soft)
    r = evaluate(d, *load_fp(fp), tol=tol)
    if "--json" in sys.argv:
        print(json.dumps(r))
    else:
        print(f"{r['design']}: {'LEGAL' if r['legal'] else 'ILLEGAL'}  HPWL={r['hpwl']:.1f}  "
              f"WS={r['ws_pct']:.2f}%  (outline WS={r['ws_outline_pct']:.2f}%)  "
              f"bbox={r['actual_w']:.1f}x{r['actual_h']:.1f}  outline={r['outline_w']:.1f}x{r['outline_h']:.1f}")
        for v in r["first_violations"]:
            print("  " + v)
    return 0 if r["legal"] else 1


if __name__ == "__main__":
    sys.exit(main())
