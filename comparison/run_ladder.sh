#!/bin/sh
# The full comparison: our solver and parallel Gecode alone first (they use every core), then three concurrent
# lanes of single-threaded tools.  Caps 10/30/60/120 min per family; nothing starts that could pass STOP.
cd "$(dirname "$0")"
PY=${PY:-python}
STOP=${STOP:-"2026-09-25 07:40"}
export MZN_SOLVER_PATH="$PWD/bin"
$PY run_all.py --stop-at "$STOP" --only binary-solver-1,binary-solver-12,minizinc-gecode-12 > results/lane0.log 2>&1
$PY run_all.py --stop-at "$STOP" --only ortools-cpsat,minizinc-chuffed > results/lane1.log 2>&1 &
$PY run_all.py --stop-at "$STOP" --only minizinc-gecode-1,scip-count > results/lane2.log 2>&1 &
$PY run_all.py --stop-at "$STOP" --only sharpsat-td,approxmc,pysat-cadical,z3 > results/lane3.log 2>&1 &
wait
echo "ladder finished $(date)" >> results/lane0.log
