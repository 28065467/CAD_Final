#!/usr/bin/env python3
"""Figures for the report (PDF, made with matplotlib).

usage: plots.py [--tag full] [--out results/figs]
  scalability.pdf  runtime of the full flow vs number of modules, ours and the paper's
  ws.pdf           whitespace per design: initial (Corblivar), after TOFU (ours), paper's TOFU
  fp_<dir>_<name>.pdf  floorplans: plots.py fp FILE.fp [FILE.fp ...] draws each one
"""
import argparse
import json
import os
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib.patches import Rectangle  # noqa: E402

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import common  # noqa: E402
import fpeval  # noqa: E402

OURS = "#257de0"    # categorical slot 1
PAPER = "#f47230"   # categorical slot 2
INIT = "#9c9c9c"    # neutral: the common starting point
TEXT = "#333333"
plt.rcParams.update({"font.size": 8, "axes.edgecolor": "#888888", "axes.labelcolor": TEXT,
                     "xtick.color": TEXT, "ytick.color": TEXT, "axes.spines.top": False,
                     "axes.spines.right": False, "pdf.fonttype": 42})


def load_runs(tag):
    out = {}
    for d in common.ALL:
        p = os.path.join(common.RESULTS, "runs", tag, d + ".json")
        if os.path.exists(p):
            out[d] = json.load(open(p))
    return out


def scalability(runs, path):
    fig, ax = plt.subplots(figsize=(3.4, 2.4))
    ds = [d for d in common.ALL if d in runs]
    n = [runs[d]["modules"] for d in ds]
    ax.scatter(n, [max(runs[d]["run_s"], 1e-3) for d in ds], s=14, color=OURS, label="ours", zorder=3,
               edgecolors="white", linewidths=0.5)
    ax.scatter(n, [common.paper(d)["tofu_rt"] for d in ds], s=14, color=PAPER, marker="s", label="paper [TOFU]",
               zorder=3, edgecolors="white", linewidths=0.5)
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_xlabel("modules")
    ax.set_ylabel("runtime (s)")
    ax.grid(True, which="major", color="#e5e5e5", linewidth=0.5)
    ax.legend(frameon=False, loc="upper left")
    ax.text(0.99, 0.02, "ours: i7-9700, paper: Xeon, both 3.0 GHz\nruns under 1 ms drawn at 1 ms",
            transform=ax.transAxes, ha="right", va="bottom", fontsize=6, color="#666666")
    fig.tight_layout()
    fig.savefig(path)
    plt.close(fig)


def ws_chart(runs, path):
    import csv
    base = {r["design"]: r for r in csv.DictReader(open(os.path.join(common.RESULTS, "corblivar_base.csv")))}
    ds = [d for d in common.ALL if d in runs]
    fig, ax = plt.subplots(figsize=(7.0, 2.3))
    x = range(len(ds))
    ax.scatter(x, [runs[d]["in_ws_pct"] for d in ds], s=14, color=INIT, label="initial (Corblivar, ours)", zorder=3)
    # ours and the paper's side by side, so that equal values stay visible
    ax.scatter([i - 0.18 for i in x], [runs[d]["ws_pct"] for d in ds], s=16, color=OURS, label="TOFU, ours",
               zorder=4, edgecolors="white", linewidths=0.5)
    ax.scatter([i + 0.18 for i in x], [common.paper(d)["tofu_ws"] for d in ds], s=16, color=PAPER, marker="s",
               label="TOFU, paper", zorder=4, edgecolors="white", linewidths=0.5)
    for i, d in enumerate(ds):
        ax.plot([i - 0.18, i], [runs[d]["ws_pct"], runs[d]["in_ws_pct"]], color="#d0d0d0", linewidth=1, zorder=1)
    labels = [d + ("*" if base.get(d, {}).get("fits_outline") == "0" else "") for d in ds]
    ax.set_xticks(list(x))
    ax.set_xticklabels(labels, rotation=60, ha="right")
    ax.set_ylabel("whitespace (%)")
    ax.set_ylim(bottom=0)
    ax.grid(True, axis="y", color="#e5e5e5", linewidth=0.5)
    ax.legend(frameon=False, ncol=3, loc="upper left")
    fig.tight_layout()
    fig.savefig(path)
    plt.close(fig)


def floorplan(fp, path, title=None):
    (W, H), mods = fpeval.load_fp(fp)
    fig, ax = plt.subplots(figsize=(2.6, 2.6))
    color = {"soft": "#e8665a", "hard": "#4a7fd0", "fixed": "#9c9c9c"}
    aw = ah = 0
    for _, (k, rs) in mods.items():
        for x, y, w, h in rs:
            ax.add_patch(Rectangle((x, y), w, h, facecolor=color[k], edgecolor="white", linewidth=0.3))
            aw, ah = max(aw, x + w), max(ah, y + h)
    ax.add_patch(Rectangle((0, 0), W, H, fill=False, edgecolor="#333333", linestyle="--", linewidth=0.8))
    lim = max(W, H, aw, ah) * 1.02
    ax.set_xlim(0, lim)
    ax.set_ylim(0, lim)
    ax.set_aspect("equal")
    ax.set_xticks([])
    ax.set_yticks([])
    for s in ax.spines.values():
        s.set_visible(False)
    if title:
        ax.set_title(title, fontsize=8)
    fig.tight_layout(pad=0.2)
    fig.savefig(path)
    plt.close(fig)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("what", nargs="?", default="charts", choices=["charts", "fp"])
    ap.add_argument("files", nargs="*")
    ap.add_argument("--tag", default="full")
    ap.add_argument("--out", default=os.path.join(common.RESULTS, "figs"))
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    if a.what == "fp":
        for f in a.files:
            tag = os.path.basename(os.path.dirname(os.path.abspath(f)))
            name = os.path.basename(f)[:-3].replace(".", "_")
            p = os.path.join(a.out, "fp_%s_%s.pdf" % (tag, name))
            floorplan(f, p)
            print("wrote", p)
        return
    runs = load_runs(a.tag)
    scalability(runs, os.path.join(a.out, "scalability.pdf"))
    ws_chart(runs, os.path.join(a.out, "ws.pdf"))
    print("wrote", os.path.join(a.out, "scalability.pdf"), "and ws.pdf")


if __name__ == "__main__":
    main()
