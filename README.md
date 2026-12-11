# TOFU reproduction: two-step floorplan refinement for whitespace reduction

CAD Project 5 (final project). This reproduces *TOFU: A Two-Step Floorplan Refinement
Framework for Whitespace Reduction* (DATE 2023), which is paper 4 of the list.

> Work in progress. Done: benchmarks, initial floorplans (Corblivar), phase 1 (I/O, evaluator,
> drawing), phase 2 (legalization), phase 3 (module relocation, Algorithm 1), phase 4 (area
> reallocation, Algorithm 2). Report notes: `docs/report_notes.md`.

## Build and run

```
make                # -> bin/tofu (C++17, no external libraries)
make test           # tests/run_tests.sh
bin/tofu -d benchmarks/gsrc/n100 -i work/corblivar/best/n100.fp --tol 0.003 --svg n100.svg --labels
bin/tofu -d benchmarks/gsrc/n100 -i work/corblivar/best/n100.fp --tol 0.003 --mode legalize -o n100.leg.fp
bin/tofu -d benchmarks/gsrc/n100 -i work/corblivar/best/n100.fp --tol 0.003 --mode relocate -o n100.rel.fp
bin/tofu -d benchmarks/gsrc/n100 -i work/corblivar/best/n100.fp --tol 0.003 --mode full -o n100.tofu.fp   # TOFU
```

`bin/tofu -h` lists the options. The exit code is 0 for a legal result, 1 for an illegal
result, and 2 for an error.

## Layout

```
benchmarks/            GSRC / MCNC / IBM-HB+ designs used in the paper (see benchmarks/README.md)
scripts/bench_stats.py benchmark statistics, checked against Table II of the paper
src/                   C++ implementation (bin/tofu)
tests/                 tests: hand-made cases (tests/tiny) and C++ vs. Python comparison
scripts/fpeval.py      independent legality checker and evaluator (HPWL, whitespace) for .fp files
scripts/pl2fp.py       convert a GSRC reference placement (.pl) to .fp
scripts/corblivar/     produce the initial floorplans with Corblivar, as the paper does
third_party/Corblivar  Corblivar source (GPLv3, external tool; not part of our implementation)
work/                  generated files (Corblivar inputs and runs, initial floorplans)
results/               experiment tables
```

## Floorplan format (`.fp`)

```
# comment
Design <name>
Outline <W> <H>                        # fixed outline, lower-left corner at (0, 0)
NumModules <n>
<module> <soft|hard> <x> <y> <w> <h>   # lower-left corner and size, one line per module
```

IO pads come from the benchmark's `.pl`. For evaluation they are scaled to the actual
outline (pad × actual_outline / max_pad_coordinate per axis), as Corblivar does.

## Initial floorplans (paper Section IV, footnote 1)

The paper refines floorplans produced by Corblivar. They are produced like this:

1. Copy each design with GSRC/MCNC blocks converted to soft (AR in [1/3, 3]). Use power
   files filled with 1s. Configs come from `configs/2dies/regular` with
   layers = 1, block scaling = 1, and outline W = H = sqrt(1.3 × total module area):
   ```
   python3 scripts/corblivar/make_inputs.py          # -> work/corblivar/inputs/
   ```
2. Build Corblivar (needs Boost headers only):
   ```
   git clone https://github.com/IFTE-EDA/Corblivar third_party/Corblivar
   patch -d third_party/Corblivar -p0 src/TimingPowerAnalyser.cpp < scripts/corblivar/corblivar_dag_kahn.patch
   make -C third_party/Corblivar -j8 Corblivar
   ```
   The patch is ours: Corblivar's recursive topological indexing of the timing DAG
   (`determIndicesDAG`) is exponential in the worst case and never finishes for ibm17. The patch
   computes the same longest-path indices with a linear-time Kahn traversal. Floorplanning is unchanged.
3. Run it several times per design. The paper uses 25 runs. The script can be resumed.
   ```
   scripts/corblivar/run.sh -r 25 n10 n30 n50 n100 n200 n300 ami33 ami49
   scripts/corblivar/run.sh -r 5  ibm01 ibm02 ...    # IBM runs take minutes each
   ```
4. Check every run with `fpeval.py` and keep the legal run with the shortest HPWL:
   ```
   python3 scripts/corblivar/collect.py     # -> work/corblivar/best/<design>.fp, results/corblivar_base.csv
   ```
   Corblivar prints coordinates with 6 significant digits, so these runs are checked with
   a coordinate tolerance of 5e-6 × outline side. Our own outputs are checked at 1e-6.
   Cross-check: on all 8 GSRC/MCNC designs, the HPWL from `fpeval.py` matches the
   value that Corblivar reports in `<design>.results` to within rounding.

   Note: Corblivar cannot parse pin offsets (`M049 B : %32.1 %-50.0`, found in ami49
   and ibm10) and reads `:` as a pin name, which breaks every net. `make_inputs.py`
   therefore removes the offsets. The paper puts pins at module centres anyway.

Check any floorplan on its own:
```
python3 scripts/fpeval.py benchmarks/gsrc/n100 work/corblivar/best/n100.fp
```

## Legalization (paper Section III-B): what is reproduced and what differs

Constraint graph construction (`src/cgraph.cpp`, `src/delaunay.cpp`):
* Neighbours come from a Delaunay triangulation of the module centres. We wrote our own
  Bowyer-Watson implementation. Points get a tiny deterministic perturbation, because
  grid-aligned centres are often degenerate.
* Relative position, as in the paper:
  * containment: the shortest escape direction;
  * disjoint on both axes: the centre-distance rule of [5];
  * otherwise: the longer projection overlap decides. A longer y-overlap gives a Gh edge.
* Completion: we keep the transitive closures of Gh and Gv as bit matrices. Every pair
  that is still unrelated gets an edge, pairs by increasing centre distance. The paper
  gives no order for this step. After this step every pair of modules is constrained, so
  the result never has an overlap.
* Edge directions always follow the centre order. For the containment rule this is the
  same as the shortest escape direction. So both graphs are acyclic, and a legal input
  satisfies every edge. Legalizing a legal input therefore never enlarges it.
* `--rule ufo` is the baseline: the rules of [5] as TOFU Fig. 2 describes them.

Solving Eq. (2) (`src/legalize.cpp`, `src/lagrange.cpp`). **Difference:** the paper uses
Gurobi on an SOCP. We use our own solvers (`--solver lr`, the default), so no commercial
solver is needed. A Gurobi version can be built for comparison (`make GUROBI=1`, `--solver gurobi`).
* Locations come from longest paths, so modules are packed to the lower-left.
* Default (`lr`): Lagrangian relaxation (the paper mentions it as an alternative [8]).
  * For weights cW, cH it minimises cW*W + cH*H over the soft-module widths.
  * The multipliers of each graph form a flow. For given multipliers the best width has
    the closed form sqrt(a*B/A).
  * The multipliers are updated as in Lagrangian gate sizing (Chen, Chu, Wong 1999).
  * A bisection on cW / (cW + cH) fits the aspect ratio of the outline.
  * The result is refined by the heuristic below. The heuristic alone is also run, and
    the better result is kept.
  * Inside Algorithm 2, which legalizes hundreds of times, the heuristic alone is used
    (`--realloc-solver`). It gives almost the same result there at a fraction of the time.
* `--solver greedy`: the heuristic alone. Soft modules are reshaped iteratively. Soft modules on critical paths of the axis to
  shrink get narrower or lower. Each one stays within its AR range and within its slack
  on the other axis. While the outline is still exceeded, it may also use the room left
  inside the outline on the other axis.
* A step is kept only if the objective improves, and the step size adapts.
* Objective, compared lexicographically:
  1. violation of pre-placed modules;
  2. excess over the fixed outline, max(W/W', H/H') - 1;
  3. the bounding-box area W*H.
  The paper's objective |W - W'| + |H - H'| would grow a floorplan that already fits.
* Hard modules are snapped to their exact sizes. Soft modules get their exact area.

Tests: `bin/unit_tests` and `tests/legalize_tests.py`.
* The unit tests cover the paper's Fig. 2 cases, the Delaunay properties, and
  completeness and acyclicity of the graphs. They also legalize random overlapping
  inputs and check that the result has no overlap.
* The unit tests also compare the Lagrangian solver with closed-form optima and with a
  brute-force grid search.
* `tests/legalize_tests.py` legalizes the Corblivar bases, the GSRC reference
  placements, and perturbed bases. `fpeval.py` checks every result.

Known limitation: strongly perturbed IBM inputs can still exceed the outline after
legalization alone. Many small overlaps make the graphs misread relative positions, and
chains get longer. The paper handles these with Algorithm 1 (module relocation).

## Module relocation (paper Algorithm 1): what is reproduced and what differs

Code: `src/whitespace.cpp` (grid) and `src/relocate.cpp`.

* **Grid.** The current bounding box is cut into cells. The paper does not give the
  resolution. Our cell size is 0.1 × the median module side, with at most 2048 cells per
  axis. We measured 0.25, 0.1 and 0.05 (`--cell-frac`); 0.1 works best, see the notes. A cell is empty only if no module touches its interior, so all whitespace found
  is real whitespace.
* **Scan, as in the paper.** Empty cells are scanned from the lower-left, row by row.
  Each one gives the largest empty rectangle with that cell as its lower-left corner.
  Rectangles with an aspect ratio above 9 are skipped.
* **Candidate modules, as in the paper.** Adjacent modules are tried in the order top,
  right, left. Within one side, the module with the longer common edge goes first; the
  paper gives no order there.
* **Moving a module, as in the paper.** The module is removed and the whitespace is
  recomputed. The module goes to the lower-left corner of the new whitespace. A soft
  module takes that whitespace's aspect ratio, clamped to its own range. The move is
  accepted if overlap (plus any area outside the outline) is under 10% of the module area.
* **Visited cells.** Cells of a whitespace already handled in the current pass are not
  scanned again. Otherwise one whitespace would be handled once per cell.
* **Acceptance (line 14).** After each pass we legalize, then compare lexicographically:
  1. excess over the outline;
  2. whitespace;
  3. HPWL.
  So relocation also runs on a legalized floorplan that has no overlap but is still too
  large. Such a floorplan can then be repaired.
* **Extension, not in the paper.** A discarded pass is retried with at most half as
  many moves. After an accepted limited pass, the limit doubles. `--no-adaptive` gives
  the paper's behaviour: stop at the first discarded pass. On IBM, the first full pass
  is almost always discarded, because moving hundreds of modules at once disturbs the
  graphs too much.

## Area reallocation (paper Algorithm 2): what is reproduced and what differs

Code: `src/reallocate.cpp`. Mode `--mode full` runs legalization, then Algorithm 1, then
Algorithm 2. `--no-relocate` skips Algorithm 1.

* **Whitespace, as in the paper.** We use the rectangles of the same lower-left grid scan
  as Algorithm 1. Whitespace with an aspect ratio above 9 is not used as w_i.
* **Choosing the module (paper).** Only soft rectangular modules that are not reshaped
  yet are candidates. They must be adjacent above, right or left of w_i. The longest
  common edge wins. A module is skipped if the common edge is shorter than 20% of the
  module's facing edge.
* **Adding whitespaces (paper).** Other whitespaces next to m_i join W_f when m_i is the
  best filler for them.
* **Filling (paper).** The region m_i ∪ W_f is cut horizontally at every rectangle edge.
  It is filled from the bottom with exactly the area of m_i. Vertically adjacent pieces
  with the same x-range are merged.
* **Our choices:**
  * A whitespace snapped to the grid is extended to touch m_i, if the strip between them
    is free.
  * If the filled shape is not connected, only w_i is used. If it is still not connected,
    m_i is skipped.
  * Filling never makes m_i taller. If the top of m_i would not get lower, the step is
    skipped without legalizing.
* **Legalization (paper).** m_i, every module whose top is not above the bottom of m_i's
  new shape, and all reshaped modules are fixed. Each rectangle of a fixed rectilinear
  module is a separate fixed node in the constraint graphs. Reshaped modules stay fixed.
* **Acceptance (our choice).** The paper only says "while utilization can be improved".
  A step is kept if the outline excess and the whitespace do not get worse, and HPWL
  grows by at most 0.1% (`--hpwl-tol`). A single step rarely shrinks the bounding box,
  but it frees room for the modules above.
* **Checks.** Both checkers accept rectilinear modules: the area is the sum of the
  pieces, the pieces must be connected and must not overlap, and the aspect ratio is not
  checked. The pin is at the centre of the bounding box.
