# Comparison with general-purpose solvers

*How long do well-known, general tools take to enumerate or count the binary Moore NCCAs, given the same equation
systems?  Scripts, models and raw results: `comparison/`.*

## Setting

The task is the one the solver was built for: given the 399 linear equations over 510 Boolean unknowns
(`equations/dedup/simplified_equations.txt`), produce every solution, or at least count them.  Four families of
increasing size were used, the base system alone and the base system with one more classifier system appended
(the same concatenation the solver takes; `docs/RESULTS.md`):

| family | rules |
|---|---|
| `independent_a` — NCCAs that ignore the north-west cell | 21,020 |
| `sparse_frozen` | 737,729 |
| `v0_static` — an isolated live cell stays | 31,206,669 |
| `full` — all binary Moore NCCAs | 147,309,433 |

Every tool receives the same parsed rows and implications (`comparison/common.py`), modelled in the tool's own
natural form:

* **Constraint programming.**  MiniZinc 2.10 model (`var 0..1` array, one linear equality per row, `x[i] <= x[j]`
  for implications, `int_search(x, input_order, indomain_min)`), flattened once and solved in all-solutions mode by
  **Gecode 6.4** (`fzn-gecode -a`, single-threaded and with `-p 12` parallel search) and by **Chuffed 0.14**
  (lazy-clause-generation CP, built from source).  Solutions are counted from the solvers' separators; Gecode prints
  nothing per solution, Chuffed has to print the variables it distinguishes solutions by.
* **OR-Tools CP-SAT 9.15** with `enumerate_all_solutions` and a solution callback.  That mode is single-worker by
  design.  With the default settings the smallest family took 578 s; switching off the LP linearization
  (`linearization_level = 0`) brings it to 3.4 s, and that configuration is used (a fixed search order changes
  nothing further; disabling presolve does not finish in 3 minutes).
* **Mixed-integer programming.**  **SCIP 10.0** `count`, its exact solution-counting mode for constraint integer
  programs (LP relaxation plus branching with sparse-solution collection), through PySCIPOpt.
* **SAT and #SAT.**  The rows are encoded into CNF with a *functional* Tseitin encoding of a ripple-carry adder
  network per row (`comparison/common.py: CNF`): every gate output is defined by equivalences, so each assignment of
  the 510 rule bits extends to exactly one assignment of the 48,000 auxiliary variables and model counts over all
  variables equal rule counts without projection (validated against brute force on 300 random systems,
  `comparison/test_encoding.py`).  On this CNF: **sharpSAT-td** (exact model counting, the tree-decomposition-guided
  counter that won recent Model Counting Competitions; built from source), **ApproxMC** (approximate counting with
  ε = 0.8, δ = 0.2 guarantees), and **CaDiCaL 1.9.5** through PySAT enumerating with one blocking clause per solution.
* **SMT.**  **Z3 5.1** with pseudo-Boolean equalities over Booleans, enumerating with blocking clauses.

Enumeration tools (Gecode, Chuffed, CP-SAT, CaDiCaL, Z3, and this solver) produce every solution and could
classify or write each one; the counters (SCIP `count`, sharpSAT-td, ApproxMC) only give the number and are shown
for the count itself.  This solver runs in count-only mode here; with the 19-property classifier panel and every
rule written it takes 26 s instead of 16 s for the full class (`README.md`).

Hardware and procedure: Apple M2 Max (8 performance + 4 efficiency cores), macOS 26, otherwise idle, night run of
25 September 2026.  This solver and parallel Gecode ran alone; the single-threaded tools ran three at a time on
separate cores.  Time caps of 10 / 30 / 60 / 120 minutes per family; a tool that timed out on a family was not run
on the larger ones.  Times are wall-clock for the solve (model construction and MiniZinc flattening, at most a
few seconds, excluded; for this solver the whole process).

## Results

| tool | independent_a (21,020) | sparse_frozen (737,729) | v0_static (31,206,669) | full (147,309,433) |
|---|---|---|---|---|
| binary-solver, 12 threads | 0.05 s | 0.12 s | 3.45 s | 16.4 s |
| binary-solver, 1 thread | 0.12 s | 0.66 s | 27.0 s | 2.1 min |
| MiniZinc + Gecode, 12 threads | 0.46 s | 15.3 s | 10.6 min | 49.4 min |
| MiniZinc + Gecode, 1 thread | 0.41 s | 5.14 s | 4.3 min | 21.7 min |
| MiniZinc + Chuffed | 2.56 s | 78.6 s | 56.9 min | timed out |
| OR-Tools CP-SAT (enumeration) | 3.49 s | 48.0 s | timed out | — |
| SCIP `count` | 7.21 s | 2.8 min | timed out | — |
| sharpSAT-td (exact #SAT) | 3.8 min | 71.5 s | 3.5 min | 8.1 min |
| ApproxMC (approximate #SAT) | 16.6 s (≈ 18,176, 0.86×) | 2.75 s (≈ 770,048, 1.04×) | 26.9 s (≈ 30,932,992, 0.99×) | 3.2 min (≈ 150,994,944, 1.03×) |
| CaDiCaL via PySAT, blocking clauses | 29.2 s | 14.2 min | timed out | — |
| Z3, blocking clauses | timed out | — | — | — |

All exact tools that finished agree with each other on every family: the count 147,309,433 is reproduced
independently by Gecode (enumeration) and by sharpSAT-td (model counting on a completely different formulation), on
top of the earlier independent Python solver of D. Falkiewicz.  ApproxMC's estimates lie within its guarantee
(within a factor 1.8 with probability 0.8) on every family.

## Reading the table

* **Enumeration.**  Among the general tools Gecode is by far the best enumerator here: single-threaded it
  produces all 147,309,433 rules in 21.7 min (113,000 rules/s).  Its parallel search is a loss on this problem
  (49 min with 12 threads: work stealing over a tree of tiny, extremely unequal subtrees).  This solver enumerates
  the same set in 2.1 min on one thread — 10× Gecode's single-thread rate — and in 16 s on 12 threads, 80× faster
  than the best general-tool time.  Chuffed needs an hour for the 31 M family and did not finish the full class in
  two hours; CP-SAT, even after the linearization fix that made it 170× faster, manages 15,000 rules/s on the
  737,729 family and did not finish the 31 M family in an hour.  Enumeration by blocking clauses — the textbook
  SAT/SMT approach — scales quadratically: CaDiCaL takes 14 min for 737,729 rules and times out on the next family,
  Z3 cannot finish the 21,020-rule family in ten minutes.
* **Counting.**  sharpSAT-td is remarkable: it counts the full class exactly in 8.1 min from a CNF that has no
  knowledge of the problem, and it is the *second* independent confirmation of 147,309,433 in this table (its time
  is dominated by finding a good decomposition, which is why the smallest family takes it longer than the largest).
  ApproxMC's estimates are within 2.5% on the two large families in 3 min (observed error; its guarantee is a factor 1.8 with probability 0.8).  SCIP's `count` handles 737,729 rules in
  2.8 min but not 31 M in an hour.  None of the counters can classify or write the rules, which is what the
  enumeration is for.
* **Fairness.**  Every tool was used through its standard interface with a straightforward model; the one
  parameter exploration (CP-SAT) is recorded, and the MiniZinc runs count solutions from the solvers' output
  separators with no per-solution text (Chuffed excepted, see `comparison/README.md`).  Tuning by an expert of each
  tool could improve some of these numbers; the gap to a purpose-built search — three orders of magnitude to the
  best general enumerator on 12 cores, one order single-threaded — is not the kind that tuning closes.  The
  concurrency of three single-threaded runs on separate cores may have slowed those runs slightly; this solver and
  the parallel Gecode run were measured alone.
* **Reproducibility.**  `comparison/results/results.jsonl` holds every run (counts, times, notes, timestamps),
  `comparison/results/cpsat_params.log` the CP-SAT exploration, and `comparison/README.md` the exact setup.

