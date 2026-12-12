"""Shared data for the experiment scripts: design lists, paths and the paper's Table II."""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BENCH = os.path.join(ROOT, "benchmarks")
BASE = os.path.join(ROOT, "work", "corblivar", "best")   # initial floorplans from Corblivar
TOFU = os.environ.get("TOFU_BIN", os.path.join(ROOT, "bin", "tofu"))  # e.g. bin/tofu-gurobi
RESULTS = os.path.join(ROOT, "results")

GSRC_MCNC = ["n10", "n30", "n50", "n100", "n200", "n300", "ami33", "ami49"]
IBM = ["ibm%02d" % i for i in range(1, 19) if i != 5]
ALL = GSRC_MCNC + IBM

# Table II of the paper (TOFU, DATE 2023).
# design: (#soft, #hard, #nets,
#          Corblivar HPWL, WS%, RT s,
#          TOFU HPWL, dHPWL%, WS%, dWS%, RT s)
PAPER = {
    "n10":   (10, 0, 118, 37986, 10.17, 0.51, 35213, 7.30, 1.52, 85.06, 1.35),
    "n30":   (30, 0, 349, 112947, 9.01, 2.57, 109189, 3.33, 0.61, 93.18, 0.97),
    "n50":   (50, 0, 485, 155775, 11.14, 5.88, 147650, 5.22, 0.56, 94.94, 1.55),
    "n100":  (100, 0, 885, 266771, 11.55, 21.74, 250942, 5.93, 1.22, 89.39, 2.58),
    "n200":  (200, 0, 1585, 508774, 11.67, 83.26, 484507, 4.77, 1.57, 86.52, 3.81),
    "n300":  (300, 0, 1893, 750367, 12.88, 189.04, 712547, 5.04, 1.54, 88.05, 8.21),
    "ami33": (33, 0, 123, 72784, 11.45, 1.72, 71069, 2.36, 0.63, 94.48, 1.15),
    "ami49": (49, 0, 408, 1159160, 17.16, 4.41, 1144620, 1.25, 0.56, 96.75, 1.58),
    "ibm01": (665, 246, 5829, 10188200, 15.59, 325.22, 9831540, 3.50, 3.64, 76.68, 64.67),
    "ibm02": (1200, 271, 8508, 22190500, 16.42, 1046.14, 21433600, 3.41, 5.57, 66.11, 125.66),
    "ibm03": (999, 290, 10279, 26788000, 15.58, 743.35, 26704700, 0.31, 6.48, 58.45, 169.35),
    "ibm04": (1289, 295, 12456, 30896400, 13.36, 1214.47, 29999500, 2.90, 3.18, 76.23, 174.93),
    "ibm06": (571, 178, 9963, 25643300, 13.17, 337.95, 24975600, 2.60, 3.72, 71.78, 40.58),
    "ibm07": (829, 291, 15047, 47771700, 17.30, 610.58, 46887900, 1.85, 7.03, 59.38, 86.01),
    "ibm08": (968, 301, 16075, 53491000, 17.35, 917.82, 52933700, 1.04, 4.64, 73.27, 119.87),
    "ibm09": (860, 253, 18913, 64156000, 17.14, 759.60, 62747600, 2.20, 3.82, 77.73, 99.52),
    "ibm10": (809, 786, 27508, 136315000, 18.54, 1915.04, 133782000, 1.86, 16.16, 12.85, 53.95),
    "ibm11": (1124, 373, 27477, 98677800, 17.78, 1501.49, 94878900, 3.85, 8.95, 49.66, 57.6),
    "ibm12": (582, 651, 26320, 120516000, 18.80, 1100.95, 119978000, 0.45, 15.98, 14.99, 32.10),
    "ibm13": (530, 424, 27011, 114411000, 18.29, 638.21, 110913000, 3.06, 9.69, 47.02, 13.67),
    "ibm14": (1021, 614, 43062, 240371000, 22.65, 1266.23, 219871000, 8.53, 8.71, 61.56, 57.42),
    "ibm15": (1019, 393, 52779, 278768000, 13.98, 2172.13, 272761000, 2.15, 8.13, 41.81, 32.97),
    "ibm16": (633, 458, 47821, 327233000, 19.56, 997.38, 313025000, 4.34, 11.52, 41.13, 19.02),
    "ibm17": (682, 760, 56517, 391821000, 21.91, 1618.57, 368221000, 6.02, 9.78, 55.35, 43.36),
    "ibm18": (658, 285, 42200, 263100000, 18.45, 1012.85, 246894000, 6.16, 3.45, 81.32, 23.66),
}
PAPER_KEYS = ["soft", "hard", "nets", "corb_hpwl", "corb_ws", "corb_rt",
              "tofu_hpwl", "tofu_dhpwl", "tofu_ws", "tofu_dws", "tofu_rt"]


def paper(design):
    return dict(zip(PAPER_KEYS, PAPER[design]))


def prefix(design):
    for suite in ("gsrc", "mcnc", "ibm-hb"):
        p = os.path.join(BENCH, suite, design)
        if os.path.exists(p + ".blocks"):
            return p
    raise FileNotFoundError(design)


def base_fp(design):
    return os.path.join(BASE, design + ".fp")


def outline_side(fp):
    with open(fp) as f:
        for line in f:
            t = line.split()
            if t and t[0] == "Outline":
                return max(float(t[1]), float(t[2]))
    raise ValueError("no Outline line in " + fp)


def input_tol(fp):
    """Coordinate tolerance for Corblivar's 6-significant-digit output (see scripts/corblivar/collect.py)."""
    return 5e-6 * outline_side(fp)


def expand(names):
    out = []
    for n in names:
        out += {"all": ALL, "gsrc": GSRC_MCNC[:6], "mcnc": GSRC_MCNC[6:], "small": GSRC_MCNC,
                "ibm": IBM}.get(n, [n])
    return out
