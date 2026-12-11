#!/usr/bin/env python3
"""Convert a Bookshelf placement (.pl, block positions + hard-block sizes) to our .fp format.

Only designs whose blocks are all hard rectangles with positions in the .pl can be
converted (the GSRC n* designs). Blocks are written as "soft" when --all-soft is given
(the paper treats GSRC blocks as soft), as "hard" otherwise. The outline is the paper's
fixed outline, sqrt(1.3 * total area), unless --outline W H is given.

Usage: pl2fp.py <design_prefix> <out.fp> [--all-soft] [--outline W H]
"""
import math
import re
import sys

PT = re.compile(r"\(\s*([-\d.]+)\s*,\s*([-\d.]+)\s*\)")


def main():
    args = sys.argv[1:]
    all_soft = "--all-soft" in args
    outline = None
    if "--outline" in args:
        i = args.index("--outline")
        outline = (float(args[i + 1]), float(args[i + 2]))
        del args[i:i + 3]
    args = [a for a in args if not a.startswith("--")]
    if len(args) != 2:
        print(__doc__)
        return 2
    prefix, out = args
    dims, order = {}, []
    with open(prefix + ".blocks") as f:
        for line in f:
            t = line.split()
            if len(t) > 1 and t[1] == "hardrectilinear":
                p = [(float(a), float(b)) for a, b in PT.findall(line)]
                dims[t[0]] = (max(q[0] for q in p) - min(q[0] for q in p),
                              max(q[1] for q in p) - min(q[1] for q in p))
                order.append(t[0])
            elif len(t) > 1 and t[1] == "softrectangular":
                raise SystemExit(f"{prefix}: soft block {t[0]} has no size in the .pl")
    pos = {}
    with open(prefix + ".pl") as f:
        for line in f:
            t = line.split()
            if len(t) >= 3 and t[0] in dims:
                pos[t[0]] = (float(t[1]), float(t[2]))
    missing = [b for b in order if b not in pos]
    if missing:
        raise SystemExit(f"{prefix}: no position for {len(missing)} block(s), e.g. {missing[0]}")
    if outline is None:
        side = math.sqrt(1.3 * sum(w * h for w, h in dims.values()))
        outline = (side, side)
    kind = "soft" if all_soft else "hard"
    with open(out, "w") as f:
        f.write(f"# reference placement from {prefix}.pl\n")
        f.write(f"Design {prefix.rsplit('/', 1)[-1]}\nOutline {outline[0]!r} {outline[1]!r}\n")
        f.write(f"NumModules {len(order)}\n")
        for b in order:
            f.write(f"{b} {kind} {pos[b][0]!r} {pos[b][1]!r} {dims[b][0]!r} {dims[b][1]!r}\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
