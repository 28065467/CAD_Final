#!/usr/bin/env python3
"""Run bin/tofu on a set of designs and keep each result as JSON.

usage: run_flow.py --tag TAG [-j JOBS] [--force] [--input PATTERN] DESIGNS... [-- TOFU_ARGS...]

  DESIGNS   design names, or the groups all, small (GSRC+MCNC), gsrc, mcnc, ibm
  --input   input floorplan; {d} is replaced by the design name
            (default: the Corblivar initial floorplan work/corblivar/best/{d}.fp)
  TOFU_ARGS passed to bin/tofu as they are (default: --mode full)

Writes results/runs/TAG/<design>.{json,fp,log}. A design whose JSON exists is skipped unless --force.
Runs with -j > 1 share the CPU: use -j 1 on an idle machine when the runtime matters.
"""
import argparse
import json
import os
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402


def run_one(design, outdir, inp_pattern, tofu_args, force):
    js = os.path.join(outdir, design + ".json")
    if os.path.exists(js) and not force:
        return design, "skipped", None
    inp = inp_pattern.format(d=design)
    if not os.path.exists(inp):
        return design, "missing input " + inp, None
    cmd = [common.TOFU, "-d", common.prefix(design), "-i", inp, "-o", os.path.join(outdir, design + ".fp"),
           "--json", "--tol", repr(common.input_tol(inp))] + tofu_args
    t0 = time.time()
    p = subprocess.run(cmd, capture_output=True, text=True)
    wall = time.time() - t0
    with open(os.path.join(outdir, design + ".log"), "w") as f:
        f.write(" ".join(cmd) + "\n\n" + p.stderr)
    if p.returncode == 2:
        return design, "error (see .log)", None
    try:
        r = json.loads(p.stdout)
    except json.JSONDecodeError:
        return design, "bad JSON output", None
    r["wall_s"] = wall
    r["cmd"] = cmd[1:]
    with open(js, "w") as f:
        json.dump(r, f, indent=1)
    return design, "legal" if r.get("legal") else "ILLEGAL", r


def main():
    argv = sys.argv[1:]
    extra = []
    if "--" in argv:
        i = argv.index("--")
        argv, extra = argv[:i], argv[i + 1:]
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--tag", required=True)
    ap.add_argument("-j", "--jobs", type=int, default=1)
    ap.add_argument("--force", action="store_true")
    ap.add_argument("--input", default=os.path.join(common.BASE, "{d}.fp"))
    ap.add_argument("designs", nargs="+")
    a = ap.parse_args(argv)
    if not any(x == "--mode" for x in extra):
        extra = ["--mode", "full"] + extra

    outdir = os.path.join(common.RESULTS, "runs", a.tag)
    os.makedirs(outdir, exist_ok=True)
    designs = common.expand(a.designs)
    # the largest designs first so that parallel jobs finish at about the same time
    designs.sort(key=lambda d: -sum(common.PAPER.get(d, (0, 0))[:2]))
    with ThreadPoolExecutor(max_workers=a.jobs) as ex:
        futs = [ex.submit(run_one, d, outdir, a.input, extra, a.force) for d in designs]
        for f in futs:
            d, status, r = f.result()
            if r is None:
                print("%-6s %s" % (d, status), flush=True)
            else:
                print("%-6s %-7s WS %6.2f%% -> %6.2f%%  HPWL %+.2f%%  %.1f s" % (
                    d, status, r.get("in_ws_pct", float("nan")), r["ws_pct"],
                    100 * (r["hpwl"] / r["in_hpwl"] - 1) if r.get("in_hpwl") else float("nan"),
                    r["run_s"]), flush=True)


if __name__ == "__main__":
    main()
