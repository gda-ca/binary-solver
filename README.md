# binary-solver — exhaustive enumeration of binary cellular-automaton rules from functional identities

`binary-solver` enumerates **all** binary local rules on a finite neighbourhood that satisfy a set of *functional
identities* — linear relations between values of the unknown rule table — and, while enumerating, classifies every
solution against any number of further identities, recording the result as a bit mask.  It was written for the
2D binary Moore-neighbourhood **number-conserving cellular automata** (NCCAs): the number-conservation identity
compiles to 399 sparse integer equations in 510 Boolean unknowns, and the solver lists all
**147,309,433** solutions in about a minute on an Apple M2 Max laptop, writing each rule's 512-bit table together with a mask of
the symmetry / dependence / monotonicity / microdynamics properties it satisfies.  Everything in this repository is
generic: any identity of the form "a linear combination of table entries equals a constant" (equalities,
inequalities `<=`, `>=`, and `!=`) can be used as the base family or as a classifier.

The catalogue produced by this solver is the foundation of the papers on binary Moore NCCAs (the structural
classification of the class and the computationally universal rule *Domino*); those projects point here.

## Contents

| path | content |
|---|---|
| `src/solve_omp_opt.cpp` | the solver (C++23, OpenMP): the depth-first enumeration (sequential + OpenMP tasks) and `main()` |
| `src/model.hpp`, `search.hpp`, `properties.hpp`, `cli.hpp`, `output.hpp` | header-only modules of the solver: the equation-file grammar and the `Model`; the `SearchSystem` (read-only search form of a model) and the `WorkerState` (assignment, fixpoint propagation on row slacks, undo); classifier systems compiled into per-solution checks (union–find with parity); command line; per-thread counters and buffers, the `CPM1` file and the JSON metadata — each file starts with a description of what it does and why |
| `build.sh` | build wrapper (macOS: Apple clang with Homebrew `libomp`, or `CXX=g++-16` for Homebrew GCC; Linux: `g++`) |
| `tools/generate_functional_equation_system.py` | compiles a `.func` identity file (written with `f(...)`) into a sparse equation system (instantiation over all 2^9 assignments, substitution of fixed values, deduplication) |
| `tools/reference_solver.py` | the same algorithm in about 200 lines of plain Python (no parallelism, classifiers evaluated directly), written to be read: parse, slacks, propagation to a fixpoint, trail-based undo, static order; `tests/test_reference_solver.py` checks it against brute force and against the C++ solver record by record; 21,020 rules in 4 s and 737,729 in 47 s on one core (the full class would take about three hours) |
| `tools/reversibility_screen.py` | reproduces the small-torus reversibility screening of the enumeration paper: builds a projection class with the solver and tests every rule for injectivity on the 2×3/3×2, 3×3 and 2×4/4×2 tori, printing the reduction sequence (40,810,505 → 98,143 → 5 → 1 for the class (Id,Id); 80,633 → 2,545 → 5 → 1 for (Sl,Id)) and the surviving tables |
| `tools/sort_catalogue.py` | puts a `CPM1` file into the canonical order (increasing 512-bit table value), in which two independent runs give byte-identical files; the published catalogue is in this order |
| `tools/catalog.py` | Python reader for both output formats (hex tables, property masks, catalogue indices) |
| `tools/decode_solutions.py` | text dump of solution files |
| `identities/` | 66 identity files: the number-conservation identity and the classifier families (symmetries, totalistic classes, monotonicity, permutivity, single-site irrelevance, one-particle / one-hole microdynamics); see `identities/README.md` |
| `equations/dedup/` | the compiled equation systems of all identities (input of the solver, one file per identity file); `simplified_equations.txt` is the NCCA base system (399 rows) |
| `equations/raw/` | the instantiated equations before deduplication, one block per assignment, for auditing |
| `docs/COMPARISON.md`, `comparison/` | the same enumeration given to general-purpose tools (Gecode, Chuffed, OR-Tools CP-SAT, SCIP `count`, sharpSAT-td, ApproxMC, CaDiCaL, Z3): models, runner, raw results and the comparison table |
| `docs/TECHNICAL_REPORT.md` | technical report on the algorithm and its implementation: slack bookkeeping and the forcing lemmas, fixpoint propagation and why the search tree is the solution set, data structures and per-step costs, variable order experiments, the backlog-driven parallel decomposition, classification, correctness, measurements |
| `docs/EQUATIONS.md` | the mathematics: table encoding, the number-conservation identity, how identities become equations and checks |
| `docs/FORMATS.md` | file formats (`.func`, equation text, `CPM1`, metadata JSON, the legacy shard layout of the published catalogue) and the command line |
| `docs/RESULTS.md` | reproducible counts (147,309,433 NCCAs; the classifier panel; restricted families; neighbourhood subsets); `docs/results/` holds the metadata JSON of the panel run |
| `tests/` | C++ unit tests of the modules (`tests/run_unit_tests.sh`: grammar, search against brute force with the propagation-fixpoint invariant checked at every node, union–find, classifier compilation), Python tests (`python3 -m unittest discover -s tests`: the generator against the checked-in systems; the built solver against brute force on random small systems with classifiers) and an end-to-end smoke test (`tests/smoke_test.sh`, a few seconds, checks four known family sizes); `tests/benchmark.sh` times the standard runs of the README |

## Quick start

```bash
./build.sh src/solve_omp_opt                       # needs a C++23 compiler with OpenMP (macOS: brew install libomp)
./tests/run_unit_tests.sh && python3 -m unittest discover -s tests && ./tests/smoke_test.sh   # optional: all tests

# count all binary Moore number-conserving rules (no output written)
src/solve_omp_opt --base-property equations/dedup/simplified_equations.txt --count-only
#   Total base-property solutions: 147309433

# enumerate them and classify each against a panel of properties (one bit per property in every record)
src/solve_omp_opt --base-property equations/dedup/simplified_equations.txt \
    --property rot90=equations/dedup/rotation_symmetric_equations.txt \
    --property bw=equations/dedup/black_white_symmetric_equations.txt \
    --property monotone=equations/dedup/monotone_equations.txt \
    --out-file out/ncca.bin                        # + out/ncca.json (counts per property and per exact mask)

# read the result from Python
python3 -c "import sys; sys.path.insert(0,'tools'); from catalog import *; C=CPM1('out/ncca.bin'); print(len(C)); m,b=C[86056]; print(C.names(m), bits_to_hex(b))"

# compile your own identity into an equation system
python3 tools/generate_functional_equation_system.py identities/rotation_180.func --skip-rank \
    --sparse-out my_rot180.txt --raw-out my_rot180_raw.txt --matrix-out my_rot180.csv
```

Options: `--threads N` (default: all cores), `--task-backlog T` (subtrees become OpenMP tasks while fewer than T
tasks are waiting or running, default 4 per thread), `--report-every K`, `--write-nonzero-masks-only` (keep only
rules with at least one property),
`--metadata-file`.  Combining identities: concatenate their equation files (all use the same variables), e.g.
`cat simplified_equations.txt independent_a_equations.txt > ncca_no_nw.txt` gives the 21,020 NCCAs that do not
depend on the north-west cell.

## How it works

1. **Identity → equations** (`tools/generate_functional_equation_system.py`).  A `.func` file declares the
   variable order (`x y z / t u w / a b c`, the 3×3 window) and identities between values of the unknown rule
   `f`.  Every identity is instantiated over all assignments of its free variables; each instance is a linear
   relation between truth-table entries `x_w = f(w)`, `w` = the window read as a 9-bit integer.  Fixed values
   (`f(0…0)=0`, `f(1…1)=1`) are substituted, duplicates removed.  The NCCA identity (a local flux form of
   number conservation, see `docs/EQUATIONS.md`) gives 399 equations over the 510 remaining unknowns.
2. **Enumeration** (`src/solve_omp_opt.cpp`, `src/search.hpp`; the readable version is `tools/reference_solver.py`).  A depth-first search assigns the Boolean unknowns
   in a static order (most constrained first).  Every row keeps two *slacks*: how far its right-hand side is above
   the least and below the most that its unassigned part can still contribute; an assignment lowers exactly one
   slack of every row it touches, a negative slack prunes the branch, and a slack smaller than a coefficient forces
   the value of that variable.  Propagation runs to a fixpoint (rows are re-examined whenever a slack drops), so
   almost every node of the search tree has two feasible children and every leaf is a solution: the tree has
   about two nodes per rule.  Undo replays the assignment trail backwards.  Whenever fewer than a few tasks per
   thread are waiting, the next subtree is handed to an OpenMP task with its own copy of the state; otherwise the
   search continues in place, sequential and allocation-free.  The subtrees are extremely unequal, so this
   backlog-driven split (rather than a cut at a fixed depth) is what keeps all cores busy to the end.
3. **Classification.**  Each additional identity system is compiled once into cheap per-solution checks: fixed
   values, XOR relations between two variables, implications, and generic rows evaluated directly.  Every leaf
   (a complete rule) is tested against all of them and written with its 64-bit mask.  Counts per property and
   per exact mask are accumulated per thread and reported in the JSON metadata.
4. **Output.**  Per-thread shards are concatenated into one `CPM1` file (header + fixed-size records).
   `tools/catalog.py` reads it, and also the legacy plain-shard layout (`worker_<t>.bin`, 64 bytes per rule, no
   header) in which the original catalogue of the NCCA papers was written by an earlier version of the solver.

## Performance

The table is for an **Apple M2 Max** (12 cores, MacBook Pro, otherwise idle), Apple clang 21 with Homebrew libomp;
the Max chips have much more multi-processing capacity than the lower M-series lines, on which the solver will be
slower (not tested).

| run (12 threads) | previous version | current version |
|---|---|---|
| all 147,309,433 NCCAs, count only | 135 s | 15–17 s |
| all NCCAs classified against the 19-property panel, every rule written (9.9 GB) | 43 s (April run) | 26 s |
| the 31,206,669 NCCAs that keep an isolated live cell static, count only | 19.7–20.8 s | 3.3–3.4 s |
| the 21,020 NCCAs without dependence on one corner cell | | 0.02 s |

About 9 million rules per second on the full class.  For comparison, the best general-purpose tool given the same
equations (Gecode through MiniZinc) enumerates the class in 21.7 min single-threaded and the exact model counter
sharpSAT-td counts it in 8.1 min, Chuffed needs an hour for the 31-million-rule subfamily and does not finish the class
in two, and CP-SAT, SCIP and blocking-clause SAT/SMT enumeration do not finish that subfamily within an hour
(`docs/COMPARISON.md`).  On a second machine — Lenovo laptop, AMD Ryzen 7 PRO 250
(8 cores, 16 threads), 32 GB, Ubuntu 26.04, GCC 15.2, mains power — the same runs take 19.5 s (full class), 30.9 s
(panel), 3.7 s (isolated cell static) and 0.01 s.  The complete catalogue (147,309,433 records with the 19-property masks, canonical order, one xz-compressed tar
archive of 476 MB, 9.9 GB uncompressed) is published on Zenodo, <https://doi.org/10.5281/zenodo.23415094>; regenerating it takes the solver about
30 s, sorting it (`tools/sort_catalogue.py`) another five minutes.  `tests/benchmark.sh [OTHER_SOLVER]` reproduces this table
(about a minute; with the path to another build of the solver as argument, the count-only runs are repeated with it
back-to-back).

Two things account for the change.  The search itself is about 2.5× faster (propagation to a fixpoint, so the tree
has about two nodes per rule and some 35 variable assignments per rule; the remaining cost is the propagation).  The
rest is load balance: the previous version cut the tree into OpenMP tasks at a fixed depth of 8, and since the
subtrees are extremely unequal a few threads were left with huge subtrees while the others idled (8 threads beat 12);
the current version decides at every node, from the number of tasks waiting, whether to hand the next subtree to a
task, which keeps every core busy to the end and is insensitive to the exact backlog (`--task-backlog` 12 … 192 are
within 5%).  Single-threaded the current version does 31,206,669 rules in 26 s (25 s when built with GCC 16, whose
code is a few percent faster but whose OpenMP runtime is about 10% slower on the parallel runs: 17.1–17.5 s for the
full class against 15.4–15.9 s).  Memory is negligible: the search state is a few kilobytes per thread plus the
output buffers, and at most a few tasks per thread are waiting at any time.

## Background, provenance and citation

The solver was created as an extension of — and as a validation within — the earlier work of Dominik Falkiewicz
and Prof. Barbara Wolnik (University of Gdańsk; Dominik is Barbara's PhD student) on number-conserving cellular
automata.  Dominik Falkiewicz wrote a Python solver for the same problem, less flexible and much slower but correct,
and was the first to obtain the total number of binary Moore NCCAs, 147,309,433.  The present solver was developed
independently from the ground up and reproduces exactly the same number — much faster — which is the strongest
check on both.

Developed by Witold Bołt within the *int-solver* research project on binary Moore number-conserving cellular
automata (2026).  The code was co-authored by AI assistants — OpenAI ChatGPT and Codex and Anthropic Claude — in
interactive sessions: they drafted the solver and the tooling, which were then developed, tested and validated
iteratively; every count was cross-checked as described in `docs/RESULTS.md`.  The count 147,309,433 was reproduced with an independently constructed equation system and, in the
structural paper, recounted exactly from the de Bruijn-graph orientation structure of the class.  If you use the
solver or the catalogue, please cite the papers listed in `CITATION.cff` (to be updated on publication).  License: MIT.
