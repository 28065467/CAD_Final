# Benchmarks

The 25 designs used in TOFU (DATE'23) Table II, in GSRC Bookshelf format.

| Suite    | Designs                                  | Source |
|----------|------------------------------------------|--------|
| `gsrc/`  | n10, n30, n50, n100, n200, n300          | GSRC floorplanning benchmarks |
| `mcnc/`  | ami33, ami49                             | MCNC floorplanning benchmarks |
| `ibm-hb/`| ibm01–04, ibm06–18 (no ibm05, as in the paper) | IBM-HB+ (ISPD'06 hierarchical-block version) |

Files were copied unchanged from the `exp/benches/` folder of the Corblivar
repository (https://github.com/IFTE-EDA/Corblivar, GPLv3, commit `70309092`),
which is the floorplanner the paper used to produce its initial floorplans.
Corblivar's copies were used because they bundle all three suites in one
consistent format. `scripts/bench_stats.py` checks that #soft / #hard / #nets
match Table II of the paper (all 25 match).

## File formats

* `.blocks`: module list
  * `name softrectangular <area> <minAR> <maxAR>`: soft module (area fixed, shape free)
  * `name hardrectilinear 4 (x0,y0) (x1,y1) (x2,y2) (x3,y3)`: hard module (every hard block here is a rectangle)
  * `name terminal`: IO pad
* `.nets`: `NetDegree : k` followed by k pin lines `<module|pad> B`; pins sit at module centres (paper assumption)
* `.pl`: `name x y`; lower-left coordinates
  * GSRC n*: the .pl holds a reference placement for blocks and pads (not used as the initial floorplan)
  * MCNC: blocks at (0,0), pads placed
  * IBM-HB+: blocks at (0,0), pads placed on the outline boundary

## Experimental settings (from the paper)

* Every GSRC/MCNC block is treated as a **soft** module (area = w·h).
* Soft-module aspect ratio is limited to **[1/3, 3]**.
* Fixed outline: **W = H = sqrt(1.3 × total module area)** (`outline_side` in `stats.csv`).
* HPWL is measured between module centres; IO pad coordinates are scaled to the actual outline.
* PPM experiment (Table I, GSRC + MCNC only): 20% of the modules are picked as pre-placed modules after legalization, and the other modules are perturbed.

`stats.csv` is produced by `python3 scripts/bench_stats.py --csv benchmarks/stats.csv`.
