# Comparison with general-purpose solvers

The scripts in this directory build the NCCA enumeration problem for several well-known general tools and time them
on a ladder of families (21,020 / 737,729 / 31,206,669 / 147,309,433 rules).  Results and discussion:
`docs/COMPARISON.md`.  Everything here is reproducible; the tools are not part of the repository.

## Files

| file | content |
|---|---|
| `common.py` | the families, the equation-file loader, a *functional* CNF encoding (ripple-carry adders with Tseitin equivalences, so every auxiliary variable is a function of the rule bits and model counts over all variables equal the number of rules) |
| `test_encoding.py` | validates the CNF encoding against brute force on 300 random systems |
| `tool_ours.py` | `src/solve_omp_opt --count-only` |
| `tool_cpsat.py`, `tool_cpsat_params.py` | OR-Tools CP-SAT with `enumerate_all_solutions` (single worker by design of that mode); the second script records the parameter exploration |
| `tool_minizinc.py` | a MiniZinc model, flattened once, solved in all-solutions mode by `fzn-gecode -p THREADS` or `fzn-chuffed`; solutions are counted from the solver's separators |
| `tool_scip.py` | SCIP's `count` (exact solution counting of the constraint integer program) |
| `tool_sharpsat.py` | sharpSAT-td, exact model counting on the CNF |
| `tool_approxmc.py` | ApproxMC, approximate model counting with (ε = 0.8, δ = 0.2) guarantees |
| `tool_pysat.py` | CaDiCaL through PySAT, enumeration with one blocking clause per solution |
| `tool_z3.py` | Z3 with pseudo-Boolean constraints, enumeration with blocking clauses |
| `run_all.py`, `run_ladder.sh` | the runner (time cap per family, a tool that times out is not tried on larger families) and the lane layout used for the published run |
| `make_table.py` | renders `results/results.jsonl` as the Markdown table |

## Setting up the tools (macOS, Apple Silicon; the Linux steps are the usual ones)

```bash
uv venv --python 3.13 venv && VIRTUAL_ENV=$PWD/venv uv pip install ortools pyscipopt python-sat z3-solver pyapproxmc
brew install minizinc gecode coreutils gmp mpfr cmake      # MiniZinc registers Gecode; coreutils provides `timeout`
```

Chuffed (not in Homebrew) and sharpSAT-td are built from source with `-O3`; both need small fixes on arm64 macOS:

```bash
git clone --depth 1 https://github.com/chuffed/chuffed && cmake -S chuffed -B chuffed/build -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_FLAGS="-O3 -march=native" -DCMAKE_POLICY_VERSION_MINIMUM=3.5 && cmake --build chuffed/build -j
cp chuffed/build/fzn-chuffed bin/
# bin/chuffed.msc: copy chuffed/build/chuffed.msc and set "executable" to bin/fzn-chuffed and "mznlib" to
# chuffed/chuffed/flatzinc/mznlib (absolute paths); run_all.py points MZN_SOLVER_PATH at bin/

git clone --depth 1 https://github.com/Laakeri/sharpsat-td && cd sharpsat-td
sed -i '' 's/-msse4.1//; s/-mpclmul//' CMakeLists.txt                       # x86-only flags
curl -sL https://raw.githubusercontent.com/DLTcollab/sse2neon/master/sse2neon.h -o src/clhash/sse2neon.h
CPATH=/opt/homebrew/include LIBRARY_PATH=/opt/homebrew/lib cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 && cmake --build build -j
cp build/sharpSAT build/flow_cutter_pace17 ../bin/ && ln -s /opt/homebrew/bin/gtimeout ../bin/timeout
```

(`bin/` is ignored by git.)  Then, from this directory with the virtual environment's Python:

```bash
python test_encoding.py
PY=venv/bin/python STOP="2026-09-25 07:40" ./run_ladder.sh      # or: python run_all.py --only ortools-cpsat --families independent_a
python make_table.py
```
