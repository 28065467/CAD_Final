#!/usr/bin/env bash
# Run Corblivar several times per design to produce the initial ("base") floorplans,
# as in TOFU (DATE'23) footnote 1: 25 runs per design, the legal floorplan with the
# shortest wirelength is kept (selection is done by collect.py).
#
# Usage: scripts/corblivar/run.sh [-r RUNS] [-j JOBS] [design ...]
#   default designs: every design in work/corblivar/inputs
#   CORBLIVAR=<path to binary> overrides the default third_party/Corblivar/Corblivar
# Runs that already have a <design>.results file are skipped, so the script can be resumed.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
CORBLIVAR="${CORBLIVAR:-$ROOT/third_party/Corblivar/Corblivar}"
INPUTS="$ROOT/work/corblivar/inputs"
RUNS_DIR="$ROOT/work/corblivar/runs"
RUNS=25
JOBS=$(nproc)

while getopts "r:j:" opt; do
  case $opt in
    r) RUNS=$OPTARG ;;
    j) JOBS=$OPTARG ;;
    *) echo "usage: $0 [-r RUNS] [-j JOBS] [design ...]"; exit 2 ;;
  esac
done
shift $((OPTIND - 1))

[[ -x "$CORBLIVAR" ]] || { echo "Corblivar binary not found: $CORBLIVAR"; exit 1; }
[[ -d "$INPUTS" ]] || { echo "run scripts/corblivar/make_inputs.py first"; exit 1; }

if [[ $# -gt 0 ]]; then
  designs=("$@")
else
  mapfile -t designs < <(ls "$INPUTS"/*.blocks | xargs -n1 basename | sed 's/\.blocks$//')
fi

jobs_file="$(mktemp)"
trap 'rm -f "$jobs_file"' EXIT
for d in "${designs[@]}"; do
  [[ -f "$INPUTS/$d.conf" ]] || { echo "no inputs for $d"; exit 1; }
  for ((r = 1; r <= RUNS; r++)); do
    dir="$RUNS_DIR/$d/$r"
    [[ -f "$dir/$d.results" ]] && grep -q "^Runtime" "$dir/$d.results" && continue
    echo "$d $r" >> "$jobs_file"
  done
done

n=$(wc -l < "$jobs_file")
echo "Corblivar: $n run(s) to do with $JOBS parallel job(s)"
[[ $n -eq 0 ]] && exit 0

mkdir -p "$RUNS_DIR"
export CORBLIVAR INPUTS RUNS_DIR
# Each run gets its own directory, since Corblivar writes its outputs to the cwd.
# Corblivar seeds its RNG with srand(time(0)), i.e. with the current second, so runs
# started in the same second would be identical: starts are spaced >1 s apart via a lock.
xargs -P "$JOBS" -L 1 bash -c '
  d=$0; r=$1; dir="$RUNS_DIR/$d/$r"
  rm -rf "$dir"; mkdir -p "$dir"; cd "$dir"
  flock "$RUNS_DIR/.seed.lock" sleep 1.1
  if "$CORBLIVAR" "$d" "$INPUTS/$d.conf" "$INPUTS/" > "$d.log" 2>&1; then
    echo "done   $d run $r: $(grep -m1 "^Runtime" "$d.results" 2>/dev/null)"
  else
    echo "FAILED $d run $r (see $dir/$d.log)"
  fi
' < "$jobs_file"
