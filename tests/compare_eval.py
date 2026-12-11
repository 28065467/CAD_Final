#!/usr/bin/env python3
"""Phase-1 tests: C++ evaluator (bin/tofu --mode eval) against hand-computed values and
against the independent Python checker (scripts/fpeval.py).

1. tests/tiny: hand-made cases, expected violations / HPWL / whitespace in expected.txt
2. real designs: every Corblivar base floorplan in work/corblivar/best and the GSRC
   reference placements (n300's is illegal); C++ and Python must agree exactly
3. round trip: tofu -o writes the floorplan again; re-reading it gives the same result
"""
import json
import math
import os
import subprocess
import sys
import tempfile

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
TOFU = os.path.join(ROOT, "bin", "tofu")
sys.path.insert(0, os.path.join(ROOT, "scripts"))
import fpeval  # noqa: E402

failures = []
checks = 0


def check(cond, msg):
    global checks
    checks += 1
    if not cond:
        failures.append(msg)
        print("  FAIL " + msg)


def run_cpp(prefix, fp, tol=None, extra=()):
    cmd = [TOFU, "-d", prefix, "-i", fp, "--json", *extra]
    if tol is not None:
        cmd += ["--tol", repr(tol)]
    p = subprocess.run(cmd, capture_output=True, text=True)
    if p.returncode not in (0, 1):
        raise RuntimeError(f"{' '.join(cmd)} failed: {p.stderr}")
    return json.loads(p.stdout)


def run_py(prefix, fp, tol=None):
    all_soft = "/gsrc/" in prefix or "/mcnc/" in prefix
    d = fpeval.Design(prefix, all_soft)
    return fpeval.evaluate(d, *fpeval.load_fp(fp), tol=tol if tol is not None else fpeval.ABS_TOL)


def close(a, b, rel=1e-9):
    return abs(a - b) <= rel * max(1.0, abs(a), abs(b))


def compare(label, prefix, fp, tol=None):
    c, p = run_cpp(prefix, fp, tol), run_py(prefix, fp, tol)
    check(c["legal"] == p["legal"], f"{label}: legal C++={c['legal']} py={p['legal']}")
    check(c["violations"] == p["violations"], f"{label}: violations C++={c['violations']} py={p['violations']}")
    check(close(c["hpwl"], p["hpwl"]), f"{label}: HPWL C++={c['hpwl']} py={p['hpwl']}")
    check(close(c["ws_pct"], p["ws_pct"]), f"{label}: WS C++={c['ws_pct']} py={p['ws_pct']}")
    return c


def main():
    if not os.path.exists(TOFU):
        print("build first: make")
        return 2
    tiny = os.path.join(ROOT, "tests", "tiny")

    print("[1] hand-made cases (tests/tiny)")
    with open(os.path.join(tiny, "expected.txt")) as f:
        for line in f:
            t = line.split("#", 1)[0].split()
            if not t:
                continue
            case, nviol, hp, ws = t[0], int(t[1]), t[2], t[3]
            fp = os.path.join(tiny, case + ".fp")
            c = compare(f"tiny/{case}", os.path.join(tiny, "tiny"), fp)
            check(c["violations"] == nviol, f"tiny/{case}: {c['violations']} violation(s), expected {nviol}")
            if hp != "-":
                check(close(c["hpwl"], float(hp)), f"tiny/{case}: HPWL {c['hpwl']}, expected {hp}")
            if ws != "-":
                check(close(c["ws_pct"], float(ws)), f"tiny/{case}: WS {c['ws_pct']}, expected {ws}")
            print(f"  tiny/{case:9} violations={c['violations']} HPWL={c['hpwl']:g} WS={c['ws_pct']:.4f}%")

    print("[2] real designs: C++ vs Python")
    with tempfile.TemporaryDirectory() as tmp:
        cases = []
        for n in ("n10", "n30", "n50", "n100", "n200", "n300"):
            prefix = os.path.join(ROOT, "benchmarks", "gsrc", n)
            out = os.path.join(tmp, n + ".ref.fp")
            subprocess.run([sys.executable, os.path.join(ROOT, "scripts", "pl2fp.py"), prefix, out, "--all-soft"],
                           check=True)
            cases.append((f"{n} reference .pl", prefix, out, None))
        best = os.path.join(ROOT, "work", "corblivar", "best")
        if os.path.isdir(best):
            for fn in sorted(os.listdir(best)):
                if not fn.endswith(".fp"):
                    continue
                n = fn[:-3]
                prefix = next(os.path.join(ROOT, "benchmarks", s, n) for s in ("gsrc", "mcnc", "ibm-hb")
                              if os.path.exists(os.path.join(ROOT, "benchmarks", s, n + ".blocks")))
                outline, _ = fpeval.load_fp(os.path.join(best, fn))
                cases.append((f"{n} Corblivar base", prefix, os.path.join(best, fn), 5e-6 * outline[0]))
        for label, prefix, fp, tol in cases:
            c = compare(label, prefix, fp, tol)
            print(f"  {label:22} {'LEGAL  ' if c['legal'] else 'ILLEGAL'} violations={c['violations']:4d} "
                  f"HPWL={c['hpwl']:14.1f} WS={c['ws_pct']:6.2f}%  read {c['read_s']*1000:.1f} ms")

        print("[3] round trip through tofu -o")
        for label, prefix, fp, tol in cases:
            out = os.path.join(tmp, "rt.fp")
            extra = ["-o", out] + (["--tol", repr(tol)] if tol else [])
            a = run_cpp(prefix, fp, None, extra)
            b = run_cpp(prefix, out, tol)
            same = a["violations"] == b["violations"] and a["hpwl"] == b["hpwl"] and a["ws_pct"] == b["ws_pct"]
            check(same, f"{label}: round trip changed the result")
            check(fpeval.load_fp(fp)[1] == fpeval.load_fp(out)[1], f"{label}: round trip changed coordinates")
        print(f"  {len(cases)} floorplans written and re-read")

    print(f"\n{checks - len(failures)}/{checks} checks passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
