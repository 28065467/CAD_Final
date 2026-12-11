#!/usr/bin/env bash
# Build and run all tests.
set -euo pipefail
cd "$(dirname "$0")/.."
make -s all bin/unit_tests
bin/unit_tests
python3 tests/compare_eval.py
python3 tests/legalize_tests.py
