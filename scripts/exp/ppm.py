#!/usr/bin/env python3
"""Experiment with pre-placed modules (PPM), as in Section IV-B / Table I of the paper.

usage: ppm.py [--seeds 1,2,3,4,5] [--frac 0.25] [--ratio 0.2] [--from legalize|full] [-j JOBS] [--tag ppm] [DESIGNS...]

For each design (default: GSRC + MCNC, as in the paper) and seed:
  1. legalize the Corblivar floorplan (bin/tofu --mode legalize)        -> "before perturbation"
     (--from full: run the whole flow instead. The paper says "legalize", but its "before
     perturbation" whitespace is as low as its final TOFU results, which our greedy
     legalization alone does not reach)
  2. pick floor(ratio * #modules) modules at random as PPMs
  3. keep the PPMs where legalization put them (kind "fixed" in the .fp)
  4. move every other module by up to frac of its own width / height (inside the outline)
  5. run the full flow (bin/tofu --mode full) and check that it is legal and that no PPM moved
Writes results/runs/TAG/<design>.s<seed>.{pert.fp,fp,json} and results/table1_TAG.{csv,md}.
"""
import argparse
import csv
import json
import os
import random
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import common  # noqa: E402
import fpeval  # noqa: E402

# Table I of the paper: design -> (#PPM, HPWL before, WS% before, HPWL TOFU, WS% TOFU)
PAPER_T1 = {
    "n10": (2, 36059, 1.76, 35186, 0.70), "n30": (6, 109222, 0.62, 109075, 0.73),
    "n50": (10, 148419, 0.76, 148009, 0.86), "n100": (20, 252250, 1.30, 252100, 1.40),
    "n200": (40, 485313, 1.63, 484949, 1.58), "n300": (60, 713212, 1.56, 715668, 2.18),
    "ami33": (6, 71039, 0.63, 71071, 0.59), "ami49": (9, 1144420, 0.56, 1141580, 0.69),
}


def tofu(design, inp, out, mode, tol=None, extra=()):
    cmd = [common.TOFU, "-d", common.prefix(design), "-i", inp, "-o", out, "--json", "--mode", mode]
    if tol:
        cmd += ["--tol", repr(tol)]
    p = subprocess.run(cmd + list(extra), capture_output=True, text=True)
    if p.returncode == 2:
        raise RuntimeError("%s failed:\n%s" % (" ".join(cmd), p.stderr))
    return json.loads(p.stdout)


def make_ppm_input(src, dst, ratio, frac, seed):
    """PPMs keep their place (and shape); the other modules are moved. Returns the PPM rectangles.

    A movable rectilinear module (made by Algorithm 2) becomes a rectangle of the same area at
    its bounding box, with the bounding box's aspect ratio clamped to [1/3, 3]."""
    (W, H), mods = fpeval.load_fp(src)
    rng = random.Random(seed)
    names = sorted(mods)
    ppm = set(rng.sample(names, int(ratio * len(names))))
    fixed = {}
    with open(dst, "w") as f:
        f.write("# PPM experiment: seed %d, ratio %g, perturbation %g\n" % (seed, ratio, frac))
        f.write("Outline %r %r\n" % (W, H))
        for n in names:
            k, rs = mods[n]
            if n in ppm:
                fixed[n] = rs
                f.write("%s fixed %s\n" % (n, " ".join("%r %r %r %r" % r for r in rs)))
                continue
            if len(rs) == 1:
                x, y, w, h = rs[0]
            else:
                x, y = min(r[0] for r in rs), min(r[1] for r in rs)
                bw = max(r[0] + r[2] for r in rs) - x
                bh = max(r[1] + r[3] for r in rs) - y
                area = sum(r[2] * r[3] for r in rs)
                ar = min(max(bw / bh, 0.33), 3.0)
                w = (area * ar) ** 0.5
                h = area / w
            x = min(max(0.0, x + rng.uniform(-frac, frac) * w), W - w)
            y = min(max(0.0, y + rng.uniform(-frac, frac) * h), H - h)
            f.write("%s %s %r %r %r %r\n" % (n, k, x, y, w, h))
    return fixed


def overlaps(mods):
    rs = [r for _, (_, rr) in mods.items() for r in rr]
    n = 0
    for i in range(len(rs)):
        for j in range(i + 1, len(rs)):
            a, b = rs[i], rs[j]
            if min(a[0] + a[2], b[0] + b[2]) - max(a[0], b[0]) > 1e-9 and \
               min(a[1] + a[3], b[1] + b[3]) - max(a[1], b[1]) > 1e-9:
                n += 1
    return n


def run_case(design, seed, a, outdir):
    leg = os.path.join(outdir, design + ".leg.fp")
    pert = os.path.join(outdir, "%s.s%d.pert.fp" % (design, seed))
    out = os.path.join(outdir, "%s.s%d.fp" % (design, seed))
    lj = json.load(open(leg + ".json"))
    fixed = make_ppm_input(leg, pert, a.ratio, a.frac, seed)
    pmods = fpeval.load_fp(pert)[1]
    r = tofu(design, pert, out, "full")
    # every PPM must be exactly where it was
    moved = 0
    omods = fpeval.load_fp(out)[1]
    for n, rects in fixed.items():
        k, rs = omods[n]
        if k != "fixed" or len(rs) != len(rects) or \
                max(abs(u - v) for a, b in zip(rs, rects) for u, v in zip(a, b)) > 1e-9:
            moved += 1
    row = dict(design=design, seed=seed, modules=len(pmods), ppm=len(fixed),
               before_hpwl=lj["hpwl"], before_ws=lj["ws_pct"], before_legal=lj["legal"],
               pert_overlaps=overlaps(pmods), pert_hpwl=r["in_hpwl"], pert_ws=r["in_ws_pct"],
               hpwl=r["hpwl"], ws=r["ws_pct"], legal=r["legal"], ppm_moved=moved,
               leg_legal=r["leg_legal"], leg_ws=r["leg_ws_pct"], run_s=r["run_s"])
    with open(out + ".json", "w") as f:
        json.dump(dict(row, tofu=r), f, indent=1)
    return row


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--seeds", default="1,2,3,4,5")
    ap.add_argument("--frac", type=float, default=0.25)
    ap.add_argument("--ratio", type=float, default=0.2)
    ap.add_argument("-j", "--jobs", type=int, default=1)
    ap.add_argument("--tag", default="ppm")
    ap.add_argument("--from", dest="start", choices=["legalize", "full"], default="legalize")
    ap.add_argument("designs", nargs="*", default=["small"])
    a = ap.parse_args()
    designs = common.expand(a.designs)
    seeds = [int(s) for s in a.seeds.split(",")]
    outdir = os.path.join(common.RESULTS, "runs", a.tag)
    os.makedirs(outdir, exist_ok=True)

    # step 1: legalize the Corblivar floorplans
    for d in designs:
        leg = os.path.join(outdir, d + ".leg.fp")
        r = tofu(d, common.base_fp(d), leg, a.start, common.input_tol(common.base_fp(d)))
        with open(leg + ".json", "w") as f:
            json.dump(r, f, indent=1)
        if not r["legal"]:
            print("warning: legalized %s is not legal" % d)

    with ThreadPoolExecutor(max_workers=a.jobs) as ex:
        rows = list(ex.map(lambda ds: run_case(ds[0], ds[1], a, outdir), [(d, s) for d in designs for s in seeds]))

    out = os.path.join(common.RESULTS, "table1_" + a.tag)
    with open(out + ".csv", "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)

    lines = ["| design | #PPM (ours / paper) | before: HPWL / WS (ours) | before (paper) "
             "| perturbed: overlaps / WS | TOFU: HPWL / WS mean (min-max) | TOFU (paper) | legal | PPM moved |",
             "|---|---|---|---|---|---|---|---|---|"]
    for d in designs:
        rs = [r for r in rows if r["design"] == d]
        p = PAPER_T1.get(d)
        b = rs[0]
        ws = [r["ws"] for r in rs]
        hp = [r["hpwl"] for r in rs]
        lines.append("| %s | %d / %s | %s / %.2f | %s | %.1f / %.2f | %s / %.2f (%.2f-%.2f) | %s | %d/%d | %d |" % (
            d, b["ppm"], p[0] if p else "-", "{:,.0f}".format(b["before_hpwl"]), b["before_ws"],
            "{:,} / {:.2f}".format(p[1], p[2]) if p else "-",
            sum(r["pert_overlaps"] for r in rs) / len(rs), sum(r["pert_ws"] for r in rs) / len(rs),
            "{:,.0f}".format(sum(hp) / len(hp)), sum(ws) / len(ws), min(ws), max(ws),
            "{:,} / {:.2f}".format(p[3], p[4]) if p else "-",
            sum(1 for r in rs if r["legal"]), len(rs), sum(r["ppm_moved"] for r in rs)))
    with open(out + ".md", "w") as f:
        f.write("start: %s; perturbation %g of each module's size; %g of the modules pre-placed; seeds %s\n\n"
                % (a.start, a.frac, a.ratio, a.seeds) + "\n".join(lines) + "\n")
    print("\n".join(lines))
    print("\nwrote %s.csv and %s.md" % (out, out))


if __name__ == "__main__":
    main()
