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
| `build.sh` | build wrapper (macOS with Homebrew `libomp`, Linux with `g++`) |
| `tools/generate_functional_equation_system.py` | compiles a `.func` identity file (written with `f(...)`) into a sparse equation system (instantiation over all 2^9 assignments, substitution of fixed values, deduplication) |
| `tools/catalog.py` | Python reader for both output formats (hex tables, property masks, catalogue indices) |
| `tools/decode_solutions.py` | text dump of solution files |
| `identities/` | 66 identity files: the number-conservation identity and the classifier families (symmetries, totalistic classes, monotonicity, permutivity, single-site irrelevance, one-particle / one-hole microdynamics); see `identities/README.md` |
| `equations/dedup/` | the compiled equation systems of all identities (input of the solver, one file per identity file); `simplified_equations.txt` is the NCCA base system (399 rows) |
| `equations/raw/` | the instantiated equations before deduplication, one block per assignment, for auditing |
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

Options: `--threads N` (default: all cores), `--spawn-depth D` (search depth below which subtrees become OpenMP
tasks, default 8), `--report-every K`, `--write-nonzero-masks-only` (keep only rules with at least one property),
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
2. **Enumeration** (`src/solve_omp_opt.cpp`, `src/search.hpp`).  A depth-first search assigns the Boolean unknowns
   in a static order (most constrained first).  Every row keeps two *slacks*: how far its right-hand side is above
   the least and below the most that its unassigned part can still contribute; an assignment lowers exactly one
   slack of every row it touches, a negative slack prunes the branch, and a slack smaller than a coefficient forces
   the value of that variable.  Propagation runs to a fixpoint (rows are re-examined whenever a slack drops), so
   almost every node of the search tree has two feasible children and every leaf is a solution: the tree has
   about two nodes per rule.  Undo replays the assignment trail backwards.  Above a spawn depth the subtrees are
   OpenMP tasks, so the search scales with the cores; below it the search is sequential and allocation-free.
3. **Classification.**  Each additional identity system is compiled once into cheap per-solution checks: fixed
   values, XOR relations between two variables, implications, and generic rows evaluated directly.  Every leaf
   (a complete rule) is tested against all of them and written with its 64-bit mask.  Counts per property and
   per exact mask are accumulated per thread and reported in the JSON metadata.
4. **Output.**  Per-thread shards are concatenated into one `CPM1` file (header + fixed-size records).
   `tools/catalog.py` reads it, and also the legacy plain-shard layout (`worker_<t>.bin`, 64 bytes per rule, no
   header) in which the original catalogue of the NCCA papers was written by an earlier version of the solver.

## Performance

All figures are for an **Apple M2 Max** (12 cores, MacBook Pro, otherwise idle); the Max chips have much more
multi-processing capacity than the lower M-series lines, on which the solver will be slower (not tested).

| run (12 threads) | previous version | current version |
|---|---|---|
| all 147,309,433 NCCAs, count only | 135 s | 73 s |
| the 31,206,669 NCCAs that keep an isolated live cell static, count only | 18.7–20.1 s | 7.6–7.8 s |
| all NCCAs classified against the 19-property panel, every rule written (9.9 GB) | 43 s recorded in April (older version, see `docs/RESULTS.md`) | 119 s |
| the 21,020 NCCAs without dependence on one corner cell | | 0.04 s |

`tests/benchmark.sh [OTHER_SOLVER]` reproduces this table (about 4 minutes; with the path to another build of the
solver as argument, the count-only runs are repeated with it back-to-back).  A run from a clean checkout on the same
machine with every desktop application closed gave 7.9–8.1 s, 71 s and 117 s for the three current-version rows.

About 2 million rules per second on the full class, 4 million on the restricted family.  The search does about two
nodes per rule (propagation runs to a fixpoint, so almost no branch is a dead end) and some 35 variable assignments
per rule; the remaining cost is the propagation itself.  Memory is negligible: the search state is a few kilobytes
per thread plus the output buffers; the search scales with the number of cores (the top of the tree is split into
OpenMP tasks down to `--spawn-depth`).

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
