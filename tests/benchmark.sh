#!/bin/sh
# Benchmark of the solver on the standard runs (README "Performance"): about 4 minutes on an idle Apple M2 Max.
#
#   tests/benchmark.sh [OTHER_SOLVER]
#
# Builds src/solve_omp_opt and times, with all cores:
#   1. the 31,206,669 NCCAs that keep an isolated live cell static, count only, twice
#   2. all 147,309,433 NCCAs, count only
#   3. all NCCAs classified against the 19-property panel, every rule written to out/benchmark_panel.bin (9.9 GB;
#      the file is deleted afterwards)
#   4. the 21,020 NCCAs without dependence on one corner cell
# With OTHER_SOLVER (a path to another build of the solver, e.g. of an earlier commit) runs 1 and 2 are repeated
# with it back-to-back, for a comparison on the same machine state.  Run this on an otherwise idle machine; the
# load average before and after is printed.
set -e
cd "$(dirname "$0")/.."
OTHER="$1"
./build.sh src/solve_omp_opt > /dev/null
mkdir -p out
cat equations/dedup/simplified_equations.txt equations/dedup/v0_static_equations.txt > out/benchmark_v0_static.txt
cat equations/dedup/simplified_equations.txt equations/dedup/independent_a_equations.txt > out/benchmark_independent_a.txt
PANEL=""
for p in axis_reflection_symmetric black_white_symmetric center_blind diagonal_only diagonal_reflection_symmetric \
         diagonal_totalistic isotropic_non_totalistic life_like ortho_diag_semitotalistic orthogonal_totalistic \
         outer_totalistic reflection_anti_diagonal reflection_left_right reflection_main_diagonal reflection_top_bottom \
         rotation_180 rotation_symmetric totalistic von_neumann; do
    PANEL="$PANEL --property $p=equations/dedup/${p}_equations.txt"
done

# time <label> <solver> <args...>: prints "<label>: <count> rules in <seconds> s"
time_run() {
    label="$1"; solver="$2"; shift 2
    out=$("$solver" "$@" --report-every 1000000000000 2>/dev/null)
    count=$(printf '%s\n' "$out" | sed -n 's/^Total base-property solutions: //p')
    secs=$(printf '%s\n' "$out" | sed -n 's/^Elapsed: \(.*\) s$/\1/p')
    printf '%-58s %12s rules  %9.2f s\n' "$label" "$count" "$secs"
}

echo "load average before: $(uptime | sed 's/.*load averages*: //')"
echo "threads: $(getconf _NPROCESSORS_ONLN)"
echo
for i in 1 2; do
    [ -n "$OTHER" ] && time_run "isolated cell static, count only ($OTHER) #$i" "$OTHER" --base-property out/benchmark_v0_static.txt --count-only
    time_run "isolated cell static, count only #$i" src/solve_omp_opt --base-property out/benchmark_v0_static.txt --count-only
done
[ -n "$OTHER" ] && time_run "full class, count only ($OTHER)" "$OTHER" --base-property equations/dedup/simplified_equations.txt --count-only
time_run "full class, count only" src/solve_omp_opt --base-property equations/dedup/simplified_equations.txt --count-only
time_run "full class, 19-property panel, all rules written" src/solve_omp_opt --base-property equations/dedup/simplified_equations.txt $PANEL --out-file out/benchmark_panel.bin
rm -f out/benchmark_panel.bin
time_run "without one corner cell, count only" src/solve_omp_opt --base-property out/benchmark_independent_a.txt --count-only
echo
echo "load average after:  $(uptime | sed 's/.*load averages*: //')"
echo "panel metadata: out/benchmark_panel.json"
