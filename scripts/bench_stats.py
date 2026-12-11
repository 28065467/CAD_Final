#!/usr/bin/env python3
"""Summarise the Bookshelf floorplanning benchmarks used by TOFU (DATE'23).

For each design it reports module / terminal / net counts, total module area,
the fixed outline used in the paper (W = H = sqrt(1.3 * total area)), and
checks #soft, #hard, #nets against Table II of the paper.

Usage: python3 scripts/bench_stats.py [benchmarks_dir] [--csv out.csv]
"""
import math
import os
import re
import sys

# Table II of the paper: design -> (#soft, #hard, #nets).
# GSRC / MCNC blocks are hard in the files but treated as soft in the paper.
PAPER = {
    "n10": (10, 0, 118), "n30": (30, 0, 349), "n50": (50, 0, 485),
    "n100": (100, 0, 885), "n200": (200, 0, 1585), "n300": (300, 0, 1893),
    "ami33": (33, 0, 123), "ami49": (49, 0, 408),
    "ibm01": (665, 246, 5829), "ibm02": (1200, 271, 8508),
    "ibm03": (999, 290, 10279), "ibm04": (1289, 295, 12456),
    "ibm06": (571, 178, 9963), "ibm07": (829, 291, 15047),
    "ibm08": (968, 301, 16075), "ibm09": (860, 253, 18913),
    "ibm10": (809, 786, 27508), "ibm11": (1124, 373, 27477),
    "ibm12": (582, 651, 26320), "ibm13": (530, 424, 27011),
    "ibm14": (1021, 614, 43062), "ibm15": (1019, 393, 52779),
    "ibm16": (633, 458, 47821), "ibm17": (682, 760, 56517),
    "ibm18": (658, 285, 42200),
}
SUITES = ["gsrc", "mcnc", "ibm-hb"]
WS_FACTOR = 1.3  # outline area = 1.3 x total module area (paper footnote 1)
PT = re.compile(r"\(\s*([-\d.]+)\s*,\s*([-\d.]+)\s*\)")


def parse(prefix):
    soft = hard = term = 0
    area = 0.0
    max_hard_dim = 0.0
    with open(prefix + ".blocks") as f:
        for line in f:
            t = line.split()
            if len(t) < 2:
                continue
            if t[1] == "softrectangular":
                soft += 1
                area += float(t[2])
            elif t[1] == "hardrectilinear":
                hard += 1
                pts = [(float(a), float(b)) for a, b in PT.findall(line)]
                if len(pts) != 4:
                    raise ValueError(f"{prefix}: non-rectangular block {t[0]}")
                w = max(p[0] for p in pts) - min(p[0] for p in pts)
                h = max(p[1] for p in pts) - min(p[1] for p in pts)
                area += w * h
                max_hard_dim = max(max_hard_dim, w, h)
            elif t[1] == "terminal":
                term += 1
    nets = pins = 0
    with open(prefix + ".nets") as f:
        for line in f:
            if line.startswith("NumNets"):
                nets = int(line.split(":")[1])
            elif line.startswith("NumPins"):
                pins = int(line.split(":")[1])
    placed_pads = 0
    with open(prefix + ".pl") as f:
        names = set()
        for line in f:
            t = line.split()
            if len(t) >= 3 and not t[0].startswith(("UCLA", "#")):
                try:
                    x, y = float(t[1]), float(t[2])
                except ValueError:
                    continue
                names.add(t[0])
                if (x, y) != (0.0, 0.0):
                    placed_pads += 1
    return dict(soft=soft, hard=hard, term=term, nets=nets, pins=pins,
                area=area, max_hard=max_hard_dim, nonzero_pl=placed_pads)


def main():
    args = sys.argv[1:]
    csv = None
    if "--csv" in args:
        i = args.index("--csv")
        csv = args[i + 1]
        del args[i:i + 2]
    root = args[0] if args else os.path.join(os.path.dirname(__file__), "..", "benchmarks")

    rows, bad = [], []
    for suite in SUITES:
        d = os.path.join(root, suite)
        if not os.path.isdir(d):
            continue
        designs = sorted({f.rsplit(".", 1)[0] for f in os.listdir(d) if f.endswith(".blocks")},
                         key=lambda s: (re.sub(r"\d+", "", s), int(re.sub(r"\D", "", s) or 0)))
        for n in designs:
            s = parse(os.path.join(d, n))
            side = math.sqrt(WS_FACTOR * s["area"])
            # paper treats every GSRC/MCNC block as soft
            if suite in ("gsrc", "mcnc"):
                soft, hard = s["soft"] + s["hard"], 0
            else:
                soft, hard = s["soft"], s["hard"]
            ok = "-"
            if n in PAPER:
                ok = "OK" if (soft, hard, s["nets"]) == PAPER[n] else "MISMATCH"
                if ok != "OK":
                    bad.append(n)
            fits = "yes" if s["max_hard"] <= side else "NO"
            rows.append((suite, n, soft, hard, s["term"], s["nets"], s["pins"],
                         s["area"], side, fits, s["nonzero_pl"], ok))

    hdr = ("suite", "design", "#soft", "#hard", "#term", "#nets", "#pins",
           "area", "outline_side", "hard_fits", "nonzero_pl", "vs_paper")
    fmt = "{:7} {:7} {:>6} {:>6} {:>6} {:>6} {:>7} {:>12} {:>12} {:>9} {:>10} {:>8}"
    print(fmt.format(*hdr))
    for r in rows:
        print(fmt.format(r[0], r[1], r[2], r[3], r[4], r[5], r[6],
                         f"{r[7]:.0f}", f"{r[8]:.1f}", r[9], r[10], r[11]))
    if csv:
        with open(csv, "w") as f:
            f.write(",".join(hdr) + "\n")
            for r in rows:
                f.write(",".join(str(v) if not isinstance(v, float) else f"{v:.3f}" for v in r) + "\n")
    print(f"\n{len(rows)} designs, {len(bad)} mismatch(es) vs. paper Table II"
          + (": " + ", ".join(bad) if bad else ""))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
