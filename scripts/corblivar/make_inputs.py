#!/usr/bin/env python3
"""Prepare Corblivar inputs that reproduce the setup of TOFU (DATE'23), footnote 1.

For each design this writes into OUT_DIR:
  <d>.blocks/.nets/.pl  GSRC/MCNC blocks converted to soft (area = w*h, AR in [0.33, 3]),
                        the same conversion as Corblivar's own n100_soft; IBM copied as is;
                        pin offsets and net names removed from .nets (Corblivar cannot parse them)
  <d>.power             one power density of 1 per module ("power files all filled with 1s")
  <d>.conf              from configs/2dies/regular (Corblivar.conf for GSRC/MCNC, ibm01.conf for IBM)
  <d>_tech.conf         from Technology.conf / ibm01_tech.conf with
                        layers = 1, block scaling = 1, outline W = H = sqrt(1.3 * total area)

Usage: make_inputs.py [--bench benchmarks] [--out work/corblivar/inputs] [design ...]
"""
import argparse
import math
import os
import re
import shutil

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
SUITES = {"gsrc": "gsrc_mcnc", "mcnc": "gsrc_mcnc", "ibm-hb": "ibm"}
PT = re.compile(r"\(\s*([-\d.]+)\s*,\s*([-\d.]+)\s*\)")
WS_FACTOR = 1.3


def set_values(text, updates):
    """Replace the value that follows each comment line starting with a key in `updates`.

    Corblivar parses its config files positionally (the token after each "value"),
    so only the value line is changed and the layout of the file is kept.
    """
    lines = text.split("\n")
    done = set()
    for i, line in enumerate(lines):
        s = line.strip()
        for key, val in updates.items():
            if key not in done and s.startswith("#") and s[1:].strip().startswith(key):
                j = i + 1
                while lines[j].strip() != "value":
                    j += 1
                lines[j + 1] = str(val)
                done.add(key)
    missing = set(updates) - done
    if missing:
        raise KeyError(f"config keys not found: {missing}")
    return "\n".join(lines)


def convert_blocks(src, dst, to_soft):
    """Copy a .blocks file; optionally turn every hard block into a soft one.

    Returns (number of modules, total module area).
    """
    n, area = 0, 0.0
    out = []
    with open(src) as f:
        for line in f:
            t = line.split()
            if len(t) >= 2 and t[1] == "hardrectilinear":
                pts = PT.findall(line)
                w = max(float(p[0]) for p in pts) - min(float(p[0]) for p in pts)
                h = max(float(p[1]) for p in pts) - min(float(p[1]) for p in pts)
                n += 1
                area += w * h
                if to_soft:
                    a = w * h
                    out.append(f"{t[0]} softrectangular {a:g} 0.33 3.0\n")
                    continue
            elif len(t) >= 3 and t[1] == "softrectangular":
                n += 1
                area += float(t[2])
            elif line.startswith("NumSoftRectangularBlocks") and to_soft:
                out.append("NumSoftRectangularBlocks : __NSOFT__\n")
                continue
            elif line.startswith("NumHardRectilinearBlocks") and to_soft:
                out.append("NumHardRectilinearBlocks : 0\n")
                continue
            out.append(line)
    text = "".join(out).replace("__NSOFT__", str(n))
    with open(dst, "w") as f:
        f.write(text)
    return n, area


def strip_pin_offsets(src, dst):
    """Copy a .nets file without pin offsets ("M049 B : %32.1 %-50.0" -> "M049 B").

    Corblivar's net parser does not understand the offsets and reads ":" as a pin name,
    which breaks every net of ami49 and ibm10. The paper puts all pins at module
    centres anyway, so dropping the offsets does not change the problem.
    """
    with open(src) as f, open(dst, "w") as g:
        for line in f:
            if re.match(r"\s*\S+\s+B\s*:", line):
                line = line.split(":", 1)[0].rstrip() + "\n"
            elif line.startswith("NetDegree"):
                # drop a trailing net name ("NetDegree : 2  N0" in ibm10), which Corblivar
                # would also read as a pin
                t = line.replace(":", " : ", 1).split()
                line = f"NetDegree : {t[2]}\n"
            g.write(line)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bench", default=os.path.join(ROOT, "benchmarks"))
    ap.add_argument("--out", default=os.path.join(ROOT, "work", "corblivar", "inputs"))
    ap.add_argument("designs", nargs="*")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)

    count = 0
    for suite, tmpl in SUITES.items():
        d = os.path.join(a.bench, suite)
        if not os.path.isdir(d):
            continue
        for fn in sorted(os.listdir(d)):
            if not fn.endswith(".blocks"):
                continue
            name = fn[:-7]
            if a.designs and name not in a.designs:
                continue
            src = os.path.join(d, name)
            dst = os.path.join(a.out, name)
            n, area = convert_blocks(src + ".blocks", dst + ".blocks", to_soft=(suite != "ibm-hb"))
            strip_pin_offsets(src + ".nets", dst + ".nets")
            shutil.copyfile(src + ".pl", dst + ".pl")
            with open(dst + ".power", "w") as f:
                # Corblivar skips the header up to the token "end"
                f.write("# power density in 10^6 W/m^2 = uW/um^2 (all 1, thermal not considered) end\n")
                f.write("1\n" * n)

            side = math.sqrt(WS_FACTOR * area)
            with open(os.path.join(HERE, "templates", tmpl + ".conf")) as f:
                conf = f.read()
            conf = set_values(conf, {"Technology file": f"{name}_tech.conf"})
            with open(dst + ".conf", "w") as f:
                f.write(conf)
            with open(os.path.join(HERE, "templates", tmpl + "_tech.conf")) as f:
                tech = f.read()
            tech = set_values(tech, {
                "Layers for 3D IC": 1,
                "Fixed die outline (width": f"{side:.3f}",
                "Fixed die outline (height": f"{side:.3f}",
                "Scaling factor for block dimensions": 1,
            })
            with open(dst + "_tech.conf", "w") as f:
                f.write(tech)
            print(f"{name:8} modules={n:5d} area={area:14.0f} outline={side:10.3f}")
            count += 1
    print(f"wrote {count} design(s) to {a.out}")


if __name__ == "__main__":
    main()
