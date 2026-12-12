#!/usr/bin/env python3
"""LaTeX tables for the report, generated from the result files (no number is typed by hand).

usage: latex_tables.py [--tag full_lr] [--ppm ppm_f02] [--out docs/report/tables]
writes table2.tex (Table II comparison), table1.tex (PPM), ablation.tex, solver.tex
"""
import argparse
import csv
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402


def load(tag, d):
    p = os.path.join(common.RESULTS, "runs", tag, d + ".json")
    return json.load(open(p)) if os.path.exists(p) else None


def name(d):
    base = {r["design"]: r for r in csv.DictReader(open(os.path.join(common.RESULTS, "corblivar_base.csv")))}
    return d + ("$^*$" if base.get(d, {}).get("fits_outline") == "0" else "")


def table2(tag, out):
    rows = []
    sums = {k: [] for k in ("ws", "pws", "dws", "pdws", "dh", "pdh")}
    for d in common.ALL:
        r, p = load(tag, d), common.paper(d)
        ws, dws = r["ws_pct"], 100 * (1 - r["ws_pct"] / r["in_ws_pct"])
        dh = 100 * (1 - r["hpwl"] / r["in_hpwl"])
        rt = r["run_s"]
        rows.append("%s & %d/%d & %.2f & %.2f & %s & %.2f & %.1f & %.1f & %.2f & %.2f & %s & %.2f \\\\" % (
            name(d), p["soft"], p["hard"], r["in_ws_pct"], p["corb_ws"],
            ("\\textbf{%.2f}" if ws <= p["tofu_ws"] else "%.2f") % ws, p["tofu_ws"], dws, p["tofu_dws"],
            dh, p["tofu_dhpwl"], ("%.2f" % rt) if rt >= 0.01 else "$<$0.01", p["tofu_rt"]))
        for k, v in (("ws", ws), ("pws", p["tofu_ws"]), ("dws", dws), ("pdws", p["tofu_dws"]), ("dh", dh),
                     ("pdh", p["tofu_dhpwl"])):
            sums[k].append((d, v))
        if d == "ami49":
            rows.append("\\midrule")

    def avg(k, group):
        v = [x for d, x in sums[k] if d in group]
        return sum(v) / len(v)
    rows.append("\\midrule")
    for label, g in (("平均 GSRC+MCNC", common.GSRC_MCNC), ("平均 IBM", common.IBM), ("平均（全部）", common.ALL)):
        rows.append("\\multicolumn{4}{l}{%s} & %.2f & %.2f & %.1f & %.1f & %.2f & %.2f & & \\\\" % (
            label, avg("ws", g), avg("pws", g), avg("dws", g), avg("pdws", g), avg("dh", g), avg("pdh", g)))
    open(os.path.join(out, "table2.tex"), "w").write("\n".join(rows) + "\n")


def table1(tag, out):
    rows = []
    with open(os.path.join(common.RESULTS, "table1_%s.csv" % tag), newline="") as f:
        data = list(csv.DictReader(f))
    for d in common.GSRC_MCNC:
        rs = [r for r in data if r["design"] == d]
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        from ppm import PAPER_T1
        p = PAPER_T1[d]
        ws = [float(r["ws"]) for r in rs]
        rows.append("%s & %s & %.2f & %.2f & %.2f & %.2f\\,(%.2f--%.2f) & %.2f & %d/%d \\\\" % (
            d, rs[0]["ppm"], float(rs[0]["before_ws"]), p[2],
            sum(float(r["pert_ws"]) for r in rs) / len(rs), sum(ws) / len(ws), min(ws), max(ws), p[4],
            sum(r["legal"] == "True" for r in rs), len(rs)))
    open(os.path.join(out, "table1.tex"), "w").write("\n".join(rows) + "\n")


def ablation(out, base, variants):
    """mean WS over all designs and legal counts per configuration"""
    rows = []
    B = {d: load(base, d) for d in common.ALL}
    n = len(common.ALL)
    mean = lambda vals: sum(vals) / len(vals)
    rows.append("初始（Corblivar） & %.2f & -- \\\\" % mean([B[d]["in_ws_pct"] for d in common.ALL]))
    rows.append("Legalization & %.2f & %d/%d \\\\" % (mean([B[d]["leg_ws_pct"] for d in common.ALL]),
                                                       sum(B[d]["leg_legal"] for d in common.ALL), n))
    rows.append("\\quad + Algorithm 1 & %.2f & -- \\\\" % mean([B[d]["rel_ws_pct"] for d in common.ALL]))
    rows.append("\\quad + Algorithm 2（TOFU） & \\textbf{%.2f} & %d/%d \\\\" % (
        mean([B[d]["ws_pct"] for d in common.ALL]), sum(B[d]["legal"] for d in common.ALL), n))
    rows.append("\\midrule")
    for label, tag in variants:
        V = {d: load(tag, d) for d in common.ALL}
        if any(v is None for v in V.values()):
            rows.append("%s & (未完成) & \\\\" % label)
            continue
        rows.append("%s & %.2f & %d/%d \\\\" % (label, mean([V[d]["ws_pct"] for d in common.ALL]),
                                                  sum(V[d]["legal"] for d in common.ALL), n))
    open(os.path.join(out, "ablation.tex"), "w").write("\n".join(rows) + "\n")


def solver(out):
    """final WS per shape solver: greedy (full), LR (full_lr), Gurobi SOCP (full_gurobi, bin/tofu-gurobi), paper"""
    tags = (("greedy", "full"), ("lr", "full_lr"), ("gurobi", "full_gurobi"))
    rows = []
    for d in common.GSRC_MCNC:
        rows.append("%s & %s & %.2f \\\\" % (d, " & ".join("%.2f" % load(t, d)["ws_pct"] for _, t in tags),
                                              common.paper(d)["tofu_ws"]))
    rows.append("\\midrule")
    for label, ds in (("上列平均", common.GSRC_MCNC), ("IBM 平均", common.IBM), ("全部平均", common.ALL)):
        ws = ["%.2f" % (sum(load(t, d)["ws_pct"] for d in ds) / len(ds)) for _, t in tags]
        rows.append("%s & %s & %.2f \\\\" % (label, " & ".join(ws),
                                              sum(common.paper(d)["tofu_ws"] for d in ds) / len(ds)))
    hours = ["%.1f" % (sum(load(t, d)["run_s"] for d in common.ALL) / 3600) for _, t in tags]
    rows.append("時間 (h) & %s & %.1f \\\\" % (" & ".join(hours),
                                                  sum(common.paper(d)["tofu_rt"] for d in common.ALL) / 3600))
    open(os.path.join(out, "solver.tex"), "w").write("\n".join(rows) + "\n")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tag", default="full_lr")
    ap.add_argument("--ppm", default="ppm_f02")
    ap.add_argument("--out", default=os.path.join(common.ROOT, "docs", "report", "tables"))
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    table2(a.tag, a.out)
    table1(a.ppm, a.out)
    ablation(a.out, a.tag, [("規則改用 UFO [5]", "ufo_lr"), ("關閉 adaptive（論文行為）", "noadapt_lr"),
                            ("Alg.~2 HPWL 容忍 0", "htol0_lr"), ("形狀求解改用 greedy", "full")])
    solver(a.out)
    print("wrote", a.out)


if __name__ == "__main__":
    main()
