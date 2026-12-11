#!/usr/bin/env python3
"""Ablation table from run_flow.py results.

usage: ablation.py [--base full] [--variants ufo,noadapt,...] [--out results/ablation]

Steps of the base run (tag "full"): legalization only, + Algorithm 1, + Algorithm 2.
Each variant tag (e.g. run_flow.py --tag ufo all -- --rule ufo) adds its final WS and
whether the result is legal; a missing result is shown as "-".
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402


def load(tag, d):
    p = os.path.join(common.RESULTS, "runs", tag, d + ".json")
    return json.load(open(p)) if os.path.exists(p) else None


def cell(r, key="ws_pct"):
    if r is None:
        return "-"
    return "%.2f%s" % (r[key], "" if r["legal"] else " (illegal)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", default="full")
    ap.add_argument("--variants", default="ufo,noadapt")
    ap.add_argument("--out", default=os.path.join(common.RESULTS, "ablation"))
    a = ap.parse_args()
    variants = [v for v in a.variants.split(",") if v]
    head = ["design", "initial", "legalize", "+Alg.1", "+Alg.2 (TOFU)"] + variants
    lines = ["| " + " | ".join(head) + " |", "|" + "---|" * len(head)]
    rows = []
    for d in common.ALL:
        b = load(a.base, d)
        if b is None:
            continue
        leg_ok = b["leg_legal"]
        vals = [d, "%.2f" % b["in_ws_pct"], "%.2f%s" % (b["leg_ws_pct"], "" if leg_ok else " (illegal)"),
                "%.2f" % b["rel_ws_pct"], cell(b)] + [cell(load(v, d)) for v in variants]
        lines.append("| " + " | ".join(vals) + " |")
        rows.append((d, b, [load(v, d) for v in variants]))

    # summary: legal counts and mean WS over the designs every column has
    def mean(xs):
        return sum(xs) / len(xs) if xs else float("nan")
    common_ds = [r for r in rows if all(v is not None for v in r[2])]
    summ = ["", "legal: legalize %d/%d, TOFU %d/%d" % (
        sum(r[1]["leg_legal"] for r in rows), len(rows), sum(r[1]["legal"] for r in rows), len(rows))]
    for i, v in enumerate(variants):
        have = [r for r in rows if r[2][i] is not None]
        summ.append("%s: legal %d/%d" % (v, sum(r[2][i]["legal"] for r in have), len(have)))
    summ.append("mean WS over %d designs: initial %.2f, legalize %.2f, +Alg.1 %.2f, TOFU %.2f%s" % (
        len(common_ds), mean([r[1]["in_ws_pct"] for r in common_ds]), mean([r[1]["leg_ws_pct"] for r in common_ds]),
        mean([r[1]["rel_ws_pct"] for r in common_ds]), mean([r[1]["ws_pct"] for r in common_ds]),
        "".join(", %s %.2f" % (v, mean([r[2][i]["ws_pct"] for r in common_ds])) for i, v in enumerate(variants))))
    text = "\n".join(lines + summ) + "\n"
    with open(a.out + ".md", "w") as f:
        f.write(text)
    print(text)
    print("wrote", a.out + ".md")


if __name__ == "__main__":
    main()
