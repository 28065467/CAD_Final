#!/usr/bin/env python3
"""Collect Corblivar runs, check them with fpeval.py and keep the best one per design.

For every run in work/corblivar/runs/<design>/<run>/ the floorplan is read from
Corblivar's gnuplot output <design>_1.gp (rectangle + label per block), converted to
our .fp format, and checked independently against the original benchmark and the
paper's fixed outline. Among the legal runs the one with the shortest HPWL is
written to work/corblivar/best/<design>.fp (paper footnote 1: "run Corblivar for 25
times and pick the legal floorplan with the shortest wirelength").

If no run is legal (ibm14 and ibm17 in our runs), Corblivar writes no .solution, but its
final layout is still in the .gp file. Then the run closest to fitting (smallest
max(width / outline, height / outline), with no violation other than leaving the outline)
is kept instead and marked fits_outline = 0 in the CSV; TOFU handles such inputs.

Writes results/corblivar_base.csv and prints a comparison with Table II of the paper.

Usage: collect.py [design ...]
"""
import csv
import math
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "scripts"))
import fpeval  # noqa: E402

WORK = os.environ.get("CORBLIVAR_WORK", os.path.join(ROOT, "work", "corblivar"))
RUNS = os.path.join(WORK, "runs")
BEST = os.path.join(WORK, "best")
BENCH = os.path.join(ROOT, "benchmarks")
OUT_CSV = os.environ.get("CORBLIVAR_CSV", os.path.join(ROOT, "results", "corblivar_base.csv"))

# Table II, Corblivar columns: HPWL, WS (%), RT (s)
PAPER = {
    "n10": (37986, 10.17, 0.51), "n30": (112947, 9.01, 2.57), "n50": (155775, 11.14, 5.88),
    "n100": (266771, 11.55, 21.74), "n200": (508774, 11.67, 83.26), "n300": (750367, 12.88, 189.04),
    "ami33": (72784, 11.45, 1.72), "ami49": (1159160, 17.16, 4.41),
    "ibm01": (10188200, 15.59, 325.22), "ibm02": (22190500, 16.42, 1046.14),
    "ibm03": (26788000, 15.58, 743.35), "ibm04": (30896400, 13.36, 1214.47),
    "ibm06": (25643300, 13.17, 337.95), "ibm07": (47771700, 17.30, 610.58),
    "ibm08": (53491000, 17.35, 917.82), "ibm09": (64156000, 17.14, 759.60),
    "ibm10": (136315000, 18.54, 1915.04), "ibm11": (98677800, 17.78, 1501.49),
    "ibm12": (120516000, 18.80, 1100.95), "ibm13": (114411000, 18.29, 638.21),
    "ibm14": (240371000, 22.65, 1266.23), "ibm15": (278768000, 13.98, 2172.13),
    "ibm16": (327233000, 19.56, 997.38), "ibm17": (391821000, 21.91, 1618.57),
    "ibm18": (263100000, 18.45, 1012.85),
}
# Corblivar prints coordinates with 6 significant digits (default ostream precision),
# so each one carries a rounding error of up to 5e-6 * |value| <= 5e-6 * outline side.
TOL_REL = 5e-6
RECT = re.compile(r"set obj rect from ([-\d.e+]+),([-\d.e+]+) to ([-\d.e+]+),([-\d.e+]+)")
LABEL = re.compile(r'set label "([^"]+)" at')


def find_design(name):
    for suite in ("gsrc", "mcnc", "ibm-hb"):
        p = os.path.join(BENCH, suite, name)
        if os.path.exists(p + ".blocks"):
            return p, suite != "ibm-hb"
    raise FileNotFoundError(name)


def parse_gp(path):
    """Block rectangles from Corblivar's floorplan gnuplot script: {name: (x0, y0, x1, y1)}."""
    rects, pending = {}, None
    with open(path) as f:
        for line in f:
            m = RECT.match(line)
            if m:
                pending = tuple(float(v) for v in m.groups())
                continue
            m = LABEL.match(line)
            if m and pending is not None:
                rects[m.group(1)] = pending
                pending = None
    return rects


def parse_results(path):
    hpwl = rt = None
    if os.path.exists(path):
        with open(path) as f:
            for line in f:
                if line.startswith("HPWL:"):
                    hpwl = float(line.split(":")[1])
                elif line.startswith("Runtime:"):
                    rt = float(line.split(":")[1].split()[0])
    return hpwl, rt


def write_fp(path, name, side, design, rects):
    with open(path, "w") as f:
        f.write("# initial floorplan produced by Corblivar (see scripts/corblivar)\n")
        f.write(f"Design {name}\nOutline {side:.3f} {side:.3f}\nNumModules {len(rects)}\n")
        for m in design.order:
            if m in rects:
                x0, y0, x1, y1 = rects[m]
                f.write(f"{m} {design.modules[m]['kind']} {x0:g} {y0:g} {x1 - x0:g} {y1 - y0:g}\n")


def main():
    if sys.argv[1:]:
        designs = sys.argv[1:]
    else:
        designs = sorted(os.listdir(RUNS)) if os.path.isdir(RUNS) else []
    os.makedirs(BEST, exist_ok=True)
    os.makedirs(os.path.dirname(OUT_CSV), exist_ok=True)
    tmp_fp = os.path.join(BEST, ".tmp.fp")
    rows = []
    for name in designs:
        ddir = os.path.join(RUNS, name)
        if not os.path.isdir(ddir):
            continue
        prefix, all_soft = find_design(name)
        design = fpeval.Design(prefix, all_soft)
        side = math.sqrt(1.3 * design.total_area)
        runs, legal, seen, near = 0, [], {}, []
        for r in sorted(os.listdir(ddir), key=lambda s: int(s) if s.isdigit() else 0):
            rdir = os.path.join(ddir, r)
            gp = os.path.join(rdir, f"{name}_1.gp")
            if not os.path.exists(gp):
                continue
            runs += 1
            corb_hpwl, rt = parse_results(os.path.join(rdir, f"{name}.results"))
            rects = parse_gp(gp)
            write_fp(tmp_fp, name, side, design, rects)
            res = fpeval.evaluate(design, *fpeval.load_fp(tmp_fp), tol=TOL_REL * side)
            if not os.path.exists(os.path.join(rdir, f"{name}.solution")):
                # Corblivar found no layout fitting the outline; keep it as a fallback
                if len(rects) == len(design.order) and res["violations"] == res["outside_violations"]:
                    excess = max(res["actual_w"], res["actual_h"]) / side
                    near.append((excess, res["hpwl"], r, res, corb_hpwl, rt, rects))
                continue
            key = round(res["hpwl"], 3)
            if key in seen:
                print(f"  warning: {name} run {r} identical to run {seen[key]} (same RNG seed?)")
            seen[key] = r
            if res["legal"]:
                legal.append((res["hpwl"], r, res, corb_hpwl, rt, rects))
            else:
                print(f"  {name} run {r}: rejected, {res['first_violations'][:2]}")
        fits = 1
        if not legal:
            if not near:
                print(f"{name}: no legal run out of {runs}")
                rows.append(dict(design=name, runs=runs, legal_runs=0))
                continue
            near.sort(key=lambda t: (t[0], t[1]))
            excess, _, r, res, corb_hpwl, rt, rects = near[0]
            print(f"{name}: no legal run out of {runs}; keeping run {r}, which exceeds the outline "
                  f"({res['actual_w'] / side:.3f} x {res['actual_h'] / side:.3f})")
            legal = [(res["hpwl"], r, res, corb_hpwl, rt, rects)]
            fits = 0
        legal.sort(key=lambda t: t[0])
        hpwl, r, res, corb_hpwl, rt, rects = legal[0]
        write_fp(os.path.join(BEST, f"{name}.fp"), name, side, design, rects)
        p = PAPER.get(name, (None, None, None))
        rows.append(dict(design=name, runs=runs, legal_runs=len(legal) if fits else 0, best_run=r, fits_outline=fits,
                         excess_w=round(res["actual_w"] / side, 4), excess_h=round(res["actual_h"] / side, 4),
                         hpwl=round(hpwl, 1), corblivar_reported_hpwl=corb_hpwl,
                         ws_pct=round(res["ws_pct"], 2), runtime_s=rt,
                         avg_runtime_s=round(sum(t[4] or 0 for t in legal) / len(legal), 2),
                         paper_hpwl=p[0], paper_ws_pct=p[1], paper_runtime_s=p[2]))
    if os.path.exists(tmp_fp):
        os.remove(tmp_fp)

    cols = ["design", "runs", "legal_runs", "best_run", "fits_outline", "excess_w", "excess_h", "hpwl", "corblivar_reported_hpwl",
            "ws_pct", "runtime_s", "avg_runtime_s", "paper_hpwl", "paper_ws_pct", "paper_runtime_s"]
    # keep the rows of designs that were not collected this time
    order = list(PAPER)
    merged = {}
    if os.path.exists(OUT_CSV):
        with open(OUT_CSV, newline="") as f:
            merged = {r["design"]: r for r in csv.DictReader(f)}
    merged.update({r["design"]: r for r in rows})
    with open(OUT_CSV, "w", newline="") as f:
        w = csv.DictWriter(f, cols)
        w.writeheader()
        w.writerows(sorted(merged.values(),
                           key=lambda r: order.index(r["design"]) if r["design"] in order else len(order)))

    fmt = "{:7} {:>5} {:>13} {:>13} {:>7} {:>7} {:>8} {:>8} {:>8}"
    print(fmt.format("design", "legal", "HPWL", "paper HPWL", "ratio", "WS%", "paperWS%", "RT(s)", "paperRT"))
    for r in rows:
        if not r.get("hpwl"):
            print(fmt.format(r["design"], "0/" + str(r["runs"]), "-", "-", "-", "-", "-", "-", "-"))
            continue
        ratio = f"{r['hpwl'] / r['paper_hpwl']:.3f}" if r["paper_hpwl"] else "-"
        print(fmt.format(r["design"], f"{r['legal_runs']}/{r['runs']}" + ("" if r["fits_outline"] else "*"), f"{r['hpwl']:.0f}",
                         str(r["paper_hpwl"]), ratio, f"{r['ws_pct']:.2f}", str(r["paper_ws_pct"]),
                         f"{r['avg_runtime_s']:.1f}", str(r["paper_runtime_s"])))
    if any(r.get("hpwl") and not r["fits_outline"] for r in rows):
        print("* no legal run: the run closest to the outline is kept (it exceeds the outline)")
    print(f"\nwrote {OUT_CSV} and {BEST}/<design>.fp")


if __name__ == "__main__":
    main()
