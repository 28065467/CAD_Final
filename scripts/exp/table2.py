#!/usr/bin/env python3
"""Our results next to Table II of the paper.

usage: table2.py [--tag full] [--out results/table2_full]

Reads results/corblivar_base.csv (initial floorplans) and results/runs/TAG/*.json (run_flow.py),
writes OUT.csv and OUT.md. dHPWL and dWS are reduction ratios, as in the paper:
d(x) = (x_initial - x_tofu) / x_initial.
"""
import argparse
import csv
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402


def load_base():
    path = os.path.join(common.RESULTS, "corblivar_base.csv")
    with open(path, newline="") as f:
        return {r["design"]: r for r in csv.DictReader(f)}


def fnum(x, nd=2):
    return "-" if x is None else ("{:,.%df}" % nd).format(x)


def pct(x):
    return "-" if x is None else "%.2f%%" % x


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tag", default="full")
    ap.add_argument("--out")
    a = ap.parse_args()
    out = a.out or os.path.join(common.RESULTS, "table2_" + a.tag)
    base = load_base()
    rows = []
    for d in common.ALL:
        p = common.paper(d)
        b = base.get(d, {})
        js = os.path.join(common.RESULTS, "runs", a.tag, d + ".json")
        r = json.load(open(js)) if os.path.exists(js) else None
        row = dict(design=d, soft=p["soft"], hard=p["hard"], nets=p["nets"],
                   base_hpwl=float(b["hpwl"]) if b.get("hpwl") else None,
                   base_ws=float(b["ws_pct"]) if b.get("ws_pct") else None,
                   base_rt=float(b["runtime_s"]) if b.get("runtime_s") else None,
                   paper_base_hpwl=p["corb_hpwl"], paper_base_ws=p["corb_ws"], paper_base_rt=p["corb_rt"],
                   legal=None, hpwl=None, dhpwl=None, ws=None, dws=None, rt=None,
                   paper_hpwl=p["tofu_hpwl"], paper_dhpwl=p["tofu_dhpwl"], paper_ws=p["tofu_ws"],
                   paper_dws=p["tofu_dws"], paper_rt=p["tofu_rt"])
        if r:
            row.update(legal=bool(r["legal"]), hpwl=r["hpwl"], ws=r["ws_pct"], rt=r["run_s"],
                       dhpwl=100 * (1 - r["hpwl"] / r["in_hpwl"]),
                       dws=100 * (1 - r["ws_pct"] / r["in_ws_pct"]) if r["in_ws_pct"] > 0 else None)
        rows.append(row)

    cols = list(rows[0])
    with open(out + ".csv", "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=cols)
        w.writeheader()
        for row in rows:
            w.writerow({k: (round(v, 4) if isinstance(v, float) else v) for k, v in row.items()})

    done = [r for r in rows if r["hpwl"] is not None]
    lines = ["| design | init WS (ours / paper) | TOFU WS (ours / paper) | dWS (ours / paper) "
             "| dHPWL (ours / paper) | RT s (ours / paper) | legal |",
             "|---|---|---|---|---|---|---|"]
    for r in rows:
        lines.append("| %s | %s / %s | %s / %s | %s / %s | %s / %s | %s / %s | %s |" % (
            r["design"], fnum(r["base_ws"]), fnum(r["paper_base_ws"]), fnum(r["ws"]), fnum(r["paper_ws"]),
            pct(r["dws"]), pct(r["paper_dws"]), pct(r["dhpwl"]), pct(r["paper_dhpwl"]),
            fnum(r["rt"]), fnum(r["paper_rt"]), "-" if r["legal"] is None else ("yes" if r["legal"] else "NO")))

    def avg(rs, k):
        v = [r[k] for r in rs if r[k] is not None]
        return sum(v) / len(v) if v else None

    for name, group in (("avg GSRC+MCNC", [r for r in done if r["design"] in common.GSRC_MCNC]),
                        ("avg IBM", [r for r in done if r["design"] in common.IBM]),
                        ("avg all", done)):
        if group:
            lines.append("| %s (%d) | | %s / %s | %s / %s | %s / %s | | %d/%d |" % (
                name, len(group), fnum(avg(group, "ws")), fnum(avg(group, "paper_ws")),
                pct(avg(group, "dws")), pct(avg(group, "paper_dws")),
                pct(avg(group, "dhpwl")), pct(avg(group, "paper_dhpwl")),
                sum(1 for r in group if r["legal"]), len(group)))
    with open(out + ".md", "w") as f:
        f.write("\n".join(lines) + "\n")
    print("\n".join(lines))
    print("\nwrote %s.csv and %s.md" % (out, out))


if __name__ == "__main__":
    main()
