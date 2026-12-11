#!/usr/bin/env python3
"""Phase-2/3 tests: bin/tofu --mode legalize / relocate, checked with scripts/fpeval.py.

1. Corblivar base floorplans (legal input): output legal, bounding-box area not larger
2. GSRC reference placements (illegal: aspect ratios, outline, n300 overlaps): output legal
3. perturbed base floorplans (every module moved by up to 25% of its own size, which
   creates overlaps): never any overlap; legal for GSRC / MCNC (as in Table I of the
   paper). For IBM the result is only reported: legalization alone cannot always undo
   the misread relative positions, which is what Algorithm 1 is for.
4. relocation (Algorithm 1) on 1 and 3: no overlap, never worse than legalization alone,
   legal whenever legalization was, and legal for GSRC / MCNC
5. full flow (+ Algorithm 2) on the GSRC / MCNC cases of 4 (IBM bases with TOFU_TEST_IBM=1):
   legal, shapes connected, whitespace not worse than after Algorithm 1
6. if bin/tofu-gurobi exists: full flow with the Gurobi shape solver on the GSRC / MCNC
   bases: legal
Both constraint-graph rules are run in 1-3; only the paper's rule (tofu) must pass, the
baseline rule (ufo) is reported for comparison.
"""
import json
import os
import random
import subprocess
import sys
import tempfile

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
TOFU = os.path.join(ROOT, "bin", "tofu")
TOFU_GRB = os.path.join(ROOT, "bin", "tofu-gurobi")
sys.path.insert(0, os.path.join(ROOT, "scripts"))
import fpeval  # noqa: E402

failures, checks = [], 0


def check(cond, msg):
    global checks
    checks += 1
    if not cond:
        failures.append(msg)
        print("  FAIL " + msg)


def prefix_of(name):
    for s in ("gsrc", "mcnc", "ibm-hb"):
        p = os.path.join(ROOT, "benchmarks", s, name)
        if os.path.exists(p + ".blocks"):
            return p
    raise FileNotFoundError(name)


def legalize(prefix, fp, out, rule, tol, mode="legalize", solver=None):
    cmd = [TOFU_GRB if solver == "gurobi" else TOFU, "-d", prefix, "-i", fp, "--mode", mode, "--rule", rule,
           "-o", out, "--json", "--tol", repr(tol)] + (["--solver", solver] if solver else [])
    p = subprocess.run(cmd, capture_output=True, text=True)
    if p.returncode not in (0, 1):
        raise RuntimeError(p.stderr)
    r = json.loads(p.stdout)
    d = fpeval.Design(prefix, "/gsrc/" in prefix or "/mcnc/" in prefix)
    ref = fpeval.evaluate(d, *fpeval.load_fp(out))
    return r, ref


def perturb(src, dst, frac, seed):
    """Move every module by up to frac of its own width / height, staying inside the outline."""
    (W, H), mods = fpeval.load_fp(src)
    rng = random.Random(seed)
    with open(dst, "w") as f:
        f.write(f"Design x\nOutline {W!r} {H!r}\n")
        for n, (k, rs) in mods.items():
            if len(rs) != 1:
                raise ValueError("perturb: rectangular modules only")
            x, y, w, h = rs[0]
            x = min(max(0.0, x + rng.uniform(-frac, frac) * w), W - w)
            y = min(max(0.0, y + rng.uniform(-frac, frac) * h), H - h)
            f.write(f"{n} {k} {x!r} {y!r} {w!r} {h!r}\n")


def close_or_less(a, b):
    return a <= b + 1e-9


def row(label, rule, r, ref):
    status = "LEGAL  " if ref["legal"] else f"ILLEGAL({ref['violations']})"
    print(f"  {label:24} {rule:4} {status:12} WS {r['in_ws_pct']:6.2f} -> {ref['ws_pct']:6.2f}   "
          f"HPWL {100 * (ref['hpwl'] / r['in_hpwl'] - 1):+6.2f}%   {r['run_s']:.2f} s")


def main():
    best = os.path.join(ROOT, "work", "corblivar", "best")
    bases = sorted(fn[:-3] for fn in os.listdir(best) if fn.endswith(".fp")) if os.path.isdir(best) else []
    summary = {"tofu": [0, 0], "ufo": [0, 0]}
    with tempfile.TemporaryDirectory() as tmp:
        out = os.path.join(tmp, "out.fp")
        print("[1] Corblivar base floorplans")
        for n in bases:
            fp = os.path.join(best, n + ".fp")
            tol = 5e-6 * fpeval.load_fp(fp)[0][0]
            for rule in ("tofu", "ufo"):
                r, ref = legalize(prefix_of(n), fp, out, rule, tol)
                row(n, rule, r, ref)
                summary[rule][0] += ref["legal"]
                summary[rule][1] += 1
                if rule == "tofu":
                    check(ref["legal"], f"{n}: legalized base is illegal: {ref['first_violations'][:2]}")
                    prefix = prefix_of(n)
                    d = fpeval.Design(prefix, "/ibm-hb/" not in prefix)
                    inp = fpeval.evaluate(d, *fpeval.load_fp(fp), tol=tol)
                    check(ref["actual_w"] * ref["actual_h"] <= inp["actual_w"] * inp["actual_h"] * (1 + 1e-9),
                          f"{n}: bounding box grew")

        print("[2] GSRC reference placements")
        for n in ("n10", "n30", "n50", "n100", "n200", "n300"):
            fp = os.path.join(tmp, n + ".ref.fp")
            subprocess.run([sys.executable, os.path.join(ROOT, "scripts", "pl2fp.py"), prefix_of(n), fp, "--all-soft"],
                           check=True)
            for rule in ("tofu", "ufo"):
                r, ref = legalize(prefix_of(n), fp, out, rule, 1e-6)
                row(n + " reference", rule, r, ref)
                summary[rule][0] += ref["legal"]
                summary[rule][1] += 1
                if rule == "tofu":
                    check(ref["legal"], f"{n} reference: illegal after legalization: {ref['first_violations'][:2]}")

        print("[3] perturbed base floorplans (modules moved by up to 25% of their size)")
        for n in bases:
            for seed in (1, 2, 3):
                fp = os.path.join(tmp, f"{n}.p{seed}.fp")
                perturb(os.path.join(best, n + ".fp"), fp, 0.25, seed)
                for rule in ("tofu", "ufo"):
                    r, ref = legalize(prefix_of(n), fp, out, rule, 1e-6)
                    row(f"{n} seed {seed}", rule, r, ref)
                    summary[rule][0] += ref["legal"]
                    summary[rule][1] += 1
                    if rule == "tofu":
                        over = [v for v in ref["first_violations"] if v.startswith("overlap")]
                        check(not over, f"{n} seed {seed}: overlap after legalization: {over[:2]}")
                        if not n.startswith("ibm"):
                            check(ref["legal"], f"{n} seed {seed}: illegal after legalization: "
                                                f"{ref['first_violations'][:2]}")

        print("[4] module relocation (Algorithm 1) after legalization")
        reloc = [0, 0]
        cases = [(n, os.path.join(best, n + ".fp"), 5e-6 * fpeval.load_fp(os.path.join(best, n + ".fp"))[0][0])
                 for n in bases]
        for n in bases:
            for seed in (1, 2, 3):
                fp = os.path.join(tmp, f"{n}.p{seed}.fp")
                perturb(os.path.join(best, n + ".fp"), fp, 0.25, seed)
                cases.append((f"{n} seed {seed}", fp, 1e-6))
        for label, fp, tol in cases:
            n = label.split()[0]
            r, ref = legalize(prefix_of(n), fp, out, "tofu", tol, mode="relocate")
            print(f"  {label:24} {'LEGAL  ' if ref['legal'] else 'ILLEGAL':8} WS {r['in_ws_pct']:6.2f} -> "
                  f"{r['leg_ws_pct']:6.2f} (legalized) -> {ref['ws_pct']:6.2f}   "
                  f"passes {r['accepted_passes']}/{r['passes']}  {r['run_s']:.2f} s")
            reloc[0] += ref["legal"]
            reloc[1] += 1
            over = [v for v in ref["first_violations"] if v.startswith("overlap")]
            check(not over, f"{label}: overlap after relocation: {over[:2]}")
            check(close_or_less(ref["ws_pct"], r["leg_ws_pct"]) or not r["leg_legal"],
                  f"{label}: relocation made the whitespace worse")
            if r["leg_legal"]:
                check(ref["legal"], f"{label}: legal input of relocation became illegal")
            if not n.startswith("ibm"):
                check(ref["legal"], f"{label}: illegal after relocation: {ref['first_violations'][:2]}")

        print("[5] full flow (legalization + Algorithm 1 + Algorithm 2)"
              + ("" if os.environ.get("TOFU_TEST_IBM") else "; IBM skipped, set TOFU_TEST_IBM=1"))
        full = [0, 0]
        for label, fp, tol in cases:
            n = label.split()[0]
            if n.startswith("ibm") and (not os.environ.get("TOFU_TEST_IBM") or "seed" in label):
                continue
            r, ref = legalize(prefix_of(n), fp, out, "tofu", tol, mode="full")
            print(f"  {label:24} {'LEGAL  ' if ref['legal'] else 'ILLEGAL':8} WS {r['leg_ws_pct']:6.2f} (legalized) -> "
                  f"{r['rel_ws_pct']:6.2f} (Alg. 1) -> {ref['ws_pct']:6.2f} (Alg. 2)   "
                  f"HPWL {100 * (ref['hpwl'] / r['in_hpwl'] - 1):+6.2f}%  reshaped {r['realloc_accepted']}  "
                  f"{r['run_s']:.2f} s")
            full[0] += ref["legal"]
            full[1] += 1
            over = [v for v in ref["first_violations"] if v.startswith("overlap") or "connected" in v]
            check(not over, f"{label}: overlap / broken shape after Algorithm 2: {over[:2]}")
            check(close_or_less(ref["ws_pct"], r["rel_ws_pct"]), f"{label}: Algorithm 2 made the whitespace worse")
            check(ref["legal"], f"{label}: illegal after the full flow: {ref['first_violations'][:2]}")

        grb = [0, 0]
        if os.path.exists(TOFU_GRB):
            print("[6] full flow with the Gurobi shape solver (bin/tofu-gurobi), GSRC / MCNC bases")
            for label, fp, tol in cases:
                n = label.split()[0]
                if n.startswith("ibm") or "seed" in label:
                    continue
                r, ref = legalize(prefix_of(n), fp, out, "tofu", tol, mode="full", solver="gurobi")
                print(f"  {label:24} {'LEGAL  ' if ref['legal'] else 'ILLEGAL':8} WS {r['leg_ws_pct']:6.2f} (legalized) -> "
                      f"{r['rel_ws_pct']:6.2f} (Alg. 1) -> {ref['ws_pct']:6.2f} (Alg. 2)   "
                      f"HPWL {100 * (ref['hpwl'] / r['in_hpwl'] - 1):+6.2f}%  {r['run_s']:.2f} s")
                grb[0] += ref["legal"]
                grb[1] += 1
                check(ref["legal"], f"{label} (gurobi): illegal after the full flow: {ref['first_violations'][:2]}")
        else:
            print("[6] skipped: bin/tofu-gurobi not built (make GUROBI=1)")

    for rule, (ok, tot) in summary.items():
        print(f"legalization, {rule}: {ok}/{tot} legal")
    print(f"legalization + relocation: {reloc[0]}/{reloc[1]} legal")
    print(f"full flow: {full[0]}/{full[1]} legal")
    if grb[1]:
        print(f"full flow with Gurobi: {grb[0]}/{grb[1]} legal")
    print(f"\n{checks - len(failures)}/{checks} checks passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
