# binary-solver: the algorithm and its implementation

*Technical report, September 2026.  Companion to the source in `src/`; section references name the file that
implements what is described.  `tools/reference_solver.py` is the same algorithm in plain Python, without the
parallel decomposition and with the classifiers evaluated directly; reading it alongside Section 2 is the quickest
way in.*

## 1. The problem

The solver enumerates every $\{0,1\}$-solution of a sparse system of integer linear equations

$$\sum_{i} c_{r,i}\, x_i = b_r \qquad (r = 1,\dots,m),\qquad x_i \in \{0,1\},$$

optionally together with implications $x_i = 1 \Rightarrow x_j = 1$, and classifies each solution against further
systems of the same kind (one bit per system).  The systems come from functional identities of a cellular-automaton
rule $f:\{0,1\}^9 \to \{0,1\}$: the unknowns are the entries $x_w = f(w)$ of its truth table, and an identity such
as number conservation, instantiated over all $2^9$ windows, becomes a set of linear relations between entries
(`docs/EQUATIONS.md`).  The instance that matters most:

| | |
|---|---|
| unknowns | 510 ($x_1,\dots,x_{510}$; $x_0 = 0$ and $x_{511} = 1$ are constants) |
| equations | 399, with 4,369 non-zero coefficients (11 per row on average, at most 17) |
| coefficients | $\pm1$ (4,268 of them) and $\pm2$ (101) |
| solutions | 147,309,433 |

Three features shape the design.  The solution count is large, and every solution must be produced (it is classified
and written), so the enumeration cannot be replaced by counting; the target is *constant work per solution*, with a
small constant.  The system is very sparse and its coefficients are tiny, so bounds reasoning on single rows is
strong.  And the solution set is not structured in any way the solver may assume — it is exactly what is to be
discovered.

Generic tools are a poor fit.  Integer programming solvers enumerate solutions one at a time through cuts or
no-good constraints, which is far too slow at $10^8$ solutions; SAT-based model enumeration has the same problem, and
the cardinality constraints would first have to be encoded; BDD-style symbolic methods depend on a good variable
order for a function of 510 variables whose structure is unknown.  A purpose-built depth-first search with strong,
cheap propagation is the natural choice, and the rest of this report is about making every one of its operations as
cheap as possible and, in the parallel setting, keeping every core busy.

## 2. Search

The search (`src/solve_omp_opt.cpp`, `src/search.hpp`) is a binary depth-first search: pick the next unassigned
variable in a fixed order, try $x = 0$ then $x = 1$, after each assignment run propagation, recurse when no row is
violated, undo, continue.  A leaf, i.e. a complete assignment, is a solution and is handed to the output module.

### 2.1 Row bookkeeping in terms of slacks

Fix a row $\sum_i c_i x_i = b$, and at some point of the search let $A$ be the set of its assigned variables and
$U$ the unassigned ones.  Write

$$T = b - \sum_{i\in A} c_i x_i,\qquad N = \sum_{i\in U,\ c_i<0} c_i,\qquad P = \sum_{i\in U,\ c_i>0} c_i .$$

$T$ is what the unassigned part still has to contribute, $[N, P]$ is the exact range of values the unassigned part
can take (every subset of the positive coefficients can be switched on independently of every subset of the negative
ones), so the row is *satisfiable by some completion* iff $N \le T \le P$.  The solver stores neither $T$ nor
$N, P$ but the two slacks

$$\sigma_0 = T - N \ \ (\text{"lo"}),\qquad \sigma_1 = P - T \ \ (\text{"hi"}),$$

with $\sigma_0, \sigma_1 \ge 0$ iff the row is satisfiable, and the invariant
$\sigma_0 + \sigma_1 = P - N = \sum_{i\in U} |c_i|$.

**Lemma 1 (assignment).**  Assigning $x_i = v$ for $i \in U$ decreases exactly one slack, by $|c_i|$, and leaves the
other unchanged:

| | $c_i > 0$ | $c_i < 0$ |
|---|---|---|
| $v = 1$ | $\sigma_0 \mathrel{-}= c_i$ | $\sigma_1 \mathrel{-}= \lvert c_i\rvert$ |
| $v = 0$ | $\sigma_1 \mathrel{-}= c_i$ | $\sigma_0 \mathrel{-}= \lvert c_i\rvert$ |

*Proof.*  For $c_i > 0$, $v = 1$: $T$ and $P$ both drop by $c_i$, so $\sigma_1 = P - T$ is unchanged and
$\sigma_0 = T - N$ drops by $c_i$.  For $c_i > 0$, $v = 0$: only $P$ drops.  For $c_i < 0$, $v = 1$: $T$ and $N$
both rise by $|c_i|$, so $\sigma_0$ is unchanged and $\sigma_1$ drops.  For $c_i < 0$, $v = 0$: only $N$ rises.
$\square$

So every occurrence of a variable in a row carries two constants — the magnitude $|c_i|$ and the *side* consumed by
the value 0 (`Occurrence::side_of_zero`, which is 1 for a positive coefficient) — and the update for value $v$ is
`slack[side_of_zero ^ v] -= magnitude`, branch-free.  Undo is the same with `+=`.

**Lemma 2 (exclusion).**  For $i \in U$, if $|c_i|$ exceeds the slack that the value $v$ would consume (Lemma 1), then
$v$ admits no completion of the row.  Hence if both values are excluded the row is violated, and if exactly one is,
the other is forced.

*Proof.*  After the assignment that slack is negative, and a row with a negative slack has no completion.  $\square$

The converse fails: the interval $[N, P]$ only bounds the attainable sums, which may have gaps ($2x + 2y + z = 2$ has
slacks $(2, 3)$ at the root, yet $z = 0$ is forced; $2x + 2y + 2z = 3$ has slacks $(3, 3)$ and no solution).  So the
rule is a sound but incomplete propagator; completeness of the enumeration (Section 2.4) does not depend on it.

**Corollary 3 (when the rule can fire).**  Let $\mu = \max_{i} |c_i|$ over the row.  If $\sigma_0 \ge \mu$ and
$\sigma_1 \ge \mu$ then Lemma 2 excludes no value and detects no conflict in the row.  Hence a row needs to be
examined only when one of its slacks has just dropped below $\mu$.

This is the filter in `WorkerState::assign`: a row touched by an assignment is queued for propagation only if the
slack that just decreased is now below `max_magnitude`.  On the NCCA system $\mu \in \{1, 2\}$, so a row is examined
only when it is within one or two units of saturation — exactly when it can do something.

### 2.2 Propagation to a fixpoint

`WorkerState::propagate` drains a FIFO of rows.  For a row taken from the queue, `settle_row` repeats: if both
slacks are at least $\mu$, stop (Corollary 3); otherwise visit the unassigned terms, and for each apply Lemma 2 —
return failure on a violated row, assign a forced value (which updates the slacks of *this* row live and may queue
*other* rows) and remember that something changed; repeat the pass while something changed.  A row is marked "in
the queue" only while it is actually in the queue, so a row whose slack drops again after it has been examined is
queued again.  When the queue is empty the state is at a **fixpoint of the exclusion rule**: no row has a negative slack and
Lemma 2 excludes no further value in any row (bounds consistency of each linear equality, in constraint-programming
terms).  The unit tests check this invariant at every node of the search on
hundreds of random systems (`tests/unit_tests.cpp`, `at_fixpoint`).

The predecessor of this solver queued each row *at most once per search node*: a row modified after it had been
examined was not looked at again until the next node.  The consequence was measured on the 737,729-solution family
"NCCA and sparse-frozen" (`equations/dedup/sparse_frozen_equations.txt`):

| | once-per-node queue | fixpoint |
|---|---|---|
| search nodes (branch attempts) | 50,248,510 | 1,477,044 |
| of which fail immediately on the branching assignment | 24,385,216 | 0 |
| of which fail during propagation | 1,486 | 1,030 |
| forced assignments made by propagation | 24,737,037 | 24,603,834 |

Half of all nodes of the old search were attempts to assign a value that a single row already ruled out; the parent's
propagation had simply not revisited that row.  With the fixpoint, the tree has $1{,}477{,}044 \approx 2 \times
737{,}729$ nodes: essentially every internal node has two children with solutions below them, and every leaf is a
solution.  The same holds on the full class: about 300 million nodes for 147 million solutions.  This is the
property that makes the work per solution constant — the tree *is* the solution set, up to a factor 2 — and it is
why nothing stronger than single-row reasoning is worth its cost here: on the 31,206,669-solution family only 176,035
of 62,764,928 branch attempts (0.3 %) end in a contradiction, so no amount of additional pruning could shrink the
tree by more than a fraction of a percent.

The fixpoint does *not* by itself make the search faster: computed naively (re-scanning whole rows), the extra
propagation work on the old data structures cost more than the dead nodes it removed (0.36 s → 0.80 s on the family
above).  The gain comes from making each propagation step cheap, which is the subject of the next section.

### 2.3 Data structures and the cost of one step

Everything the search reads is in `SearchSystem` (read-only, shared by all threads) and everything it modifies is in
`WorkerState` (one per thread or task):

* rows in compressed-sparse form: `row_begin[r]`, `terms[i] = {var, coeff}`;
* the transposed adjacency: `var_begin[v]`, `occurrences[k] = {row, magnitude, side_of_zero, position}`, where
  `position` is the index of the term inside its row;
* per row a `RowState { slack[2], max_magnitude, open }`, `open` being a 64-bit mask with bit $k$ set iff term
  $k$ of the row is unassigned (rows longer than 64 terms are marked and scanned in full; none of the systems here has
  more than 17);
* the assignment `x[v]` $\in \{-1, 0, 1\}$ as a byte array;
* the propagation queue with its in-queue flags, and the trail of assigned variables.

For the NCCA system all of this is about 15 kB per worker and stays in the first-level cache.

The costs.  **Assigning** $x_v = \text{value}$ touches the $\deg v$ rows of $v$ (8.6 on average, up to 228 for
one variable): per row one subtraction on the selected slack, one `and-not` on the open mask, one comparison to
detect a violation, one comparison against `max_magnitude` and possibly a queue push.  Violation is accumulated into
a flag rather than returned early, so that the state after a failed assignment is consistent and undo is uniform.
**Examining a row** iterates over the set bits of `open` with count-trailing-zeros, so only unassigned terms are
visited (2–3 of 11 on average near the leaves), each with two comparisons (Lemma 2); the early exit of Corollary 3
is one comparison per row.  **Undo** walks the trail backwards and reverses every assignment arithmetically
(`+= magnitude`, `|= bit`); this costs the same as the assignments did and needs no snapshots.  Snapshot-based undo
(saving each row's state on first touch within a node) was measured and was not faster, so the simpler scheme stays.

Per solution this adds up to about 35 assignments (measured: 1,060,439,091 forced plus 62,764,928 branching
assignments for 31,206,669 solutions), i.e. roughly 300 row updates plus the row scans they trigger, in
$0.83\ \mu$s of one core (31.2 M solutions in 26 s single-threaded): a few nanoseconds per row update, within a small
factor of the cost of the memory operations themselves.

### 2.4 Soundness and completeness

*Soundness.*  At a leaf every variable is assigned, so for every row $U = \emptyset$, $N = P = 0$, and
$\sigma_0 = T$, $\sigma_1 = -T$.  Both are non-negative (otherwise the assignment that made one negative would have
failed), hence $T = 0$: the row is satisfied.  Implications are followed eagerly by `assign`, so every recorded
leaf satisfies them as well.  Nothing in the fixpoint machinery is needed for soundness — a leaf is checked by the
slacks alone.

*Completeness.*  The search only ever discards a value for a variable when Lemma 2 shows that no completion of some
single row admits it, or when an implication forces the opposite value.  Every branching node tries both values.
Hence every solution is reached exactly once (assignments are made along a unique root-to-leaf path determined by
the solution's values).

*Termination* is obvious: every assignment reduces the number of unassigned variables, and propagation of a row
either assigns a variable or stops.

Beyond the proofs, the implementation is checked against brute force on random systems with random classifiers
(C++ and Python tests), and the rewrite was verified to produce byte-identical sorted records and identical counts
against the previous solver, which in turn reproduces the 147,309,433 obtained independently by D. Falkiewicz with a
different program.

## 3. Variable order

The branching order is static: variables sorted by the sum of $|c|$ over their rows (descending), then by the number
of rows, then by index (`SearchSystem` constructor).  Since the tree is already the solution set, the order cannot
change the number of leaves; what it changes is *where on a root-to-leaf path the forced assignments happen*, and
therefore how many times each of them is redone across the subtree below.  A forced assignment made near the root is
made once; one made just above the leaves is made once per leaf.  Measured on the 737,729-solution family (forced
assignments in total):

| order | forced assignments |
|---|---|
| weight descending (the one used) | 24,603,834 |
| rows sorted by length, longest first, variables in row order | 23,602,223 |
| greedy: next variable with most occurrences in already-touched rows | 23,831,725 |
| rows by largest coefficient first | 23,796,034 |
| rows sorted by length, shortest first | 25,427,388 |
| natural index order $x_1, x_2, \dots$ | 27,159,987 |
| dynamic: variable from the row with least remaining weight (smallest domain first) | 30,895,047 |
| weight ascending (least constrained first) | not finished in 10 minutes |

Every reasonable static order is within a few percent, the classical dynamic heuristic is worse (it also pays for
scanning all rows at every node), and the wrong direction is catastrophic.  The order was therefore left as it was,
documented as near-optimal rather than optimal.

## 4. Parallel decomposition

### 4.1 What the tree looks like

The search tree is extremely unbalanced.  Its 20 or so top levels contain subtrees whose sizes differ by many
orders of magnitude: some early decisions leave a nearly saturated system with few solutions, others leave most of
the class.  Any scheme that cuts the tree into independent pieces at a fixed depth $d$ therefore produces at most
$2^d$ pieces of wildly different sizes, and the wall-clock time is set by the largest piece a single thread gets.
This was the previous solver's design (tasks at depth 8), and it is the reason its full-class count took 135 s on
12 cores: 8 threads finished the job faster than 12, and merely deepening the cut reduced the time dramatically.

| fixed spawn depth (previous decomposition, current search core, 12 threads, full class) | time |
|---|---|
| 8 | 71.4 s |
| 12 | 58.5 s |
| 16 | 22.9 s |
| 20 | 17.8 s |
| 24 | 15.8 s |
| 28 | 17.2 s (task creation begins to cost) |

### 4.2 Backlog-driven spawning

The current solver decides at *every* node whether the next child subtree becomes an OpenMP task or is searched in
place (`search` and `spawn_child` in `src/solve_omp_opt.cpp`).  A global atomic counter holds the number of tasks
created and not yet finished; if it is below a threshold $B$ (`--task-backlog`, default 4 per thread), the child is
copied into a fresh `WorkerState` and submitted as a task, otherwise the thread recurses in place.  The effect is a
self-regulating supply: while other threads have nothing to do the backlog is low and every running thread sheds its
next subtree; once every thread is busy and a few tasks are waiting, all threads run sequentially at full speed, with
one relaxed atomic load per node as the only overhead.  Because the check is made at every node down to the leaves,
even a thread that ends up deep inside the last huge subtree keeps handing out pieces of it as soon as the others
run dry — the tail of the computation is balanced as well as its beginning.

The threshold barely matters: $B$ from 12 to 192 (with 12 threads) gives full-class times within 5 %.  Memory is
bounded by $B$ waiting copies of the state (15 kB each).  Correctness needs no locks: OpenMP tasks are tied, so a
task runs on one thread from start to finish, and every thread accumulates its counts, mask statistics and output
records in its own `ThreadOutput` (over-aligned to avoid false sharing); the per-thread data are merged after the
parallel region.  The barrier at the end of the `single` construct that starts the search waits for all tasks.

Result: 135 s → 15–17 s for the full class on the 12-core M2 Max, of which a factor of about 2.5 is the search core
(Section 2) and the rest is load balance.  Single-threaded the solver does 31.2 M solutions in 26 s, 12 threads in
3.3 s (speed-up 7.9 on 8 performance and 4 efficiency cores).

### 4.3 A runtime pitfall

GCC's OpenMP runtime (libgomp) executes a task *immediately, on the creating thread*, when a `firstprivate` variable
requires a non-trivial copy constructor — a struct containing a `std::vector` is enough.  With the task's state
passed by value, a GCC build ran the entire search on one thread while eleven others waited.  The state is therefore
handed to the task as a raw pointer (owned by a `unique_ptr` inside the task), which both runtimes distribute
normally.  With that, GCC 16 produces code that is about 6 % faster single-threaded than Apple clang 21 and about
10 % slower in the parallel runs (libgomp's task scheduling), so clang remains the default on macOS.

## 5. Classification

Every leaf is tested against each additional system (`src/properties.hpp`).  A system is compiled once, before the
search, into checks that cost a few loads each:

* **affine rows** — $a\,x_i = c$, $x_i - x_j = 0$, $x_i + x_j = 1$ (up to a common sign) — are absorbed into a
  union–find with parity over the variables plus a distinguished node for the constant 0.  Each class of the
  structure yields one *fixed check* per variable tied to the constant, and one *xor check* per further variable
  against the first variable of the class.  An inconsistency found while absorbing (e.g. $x_1 = x_2$ together with
  $x_1 + x_2 = 1$) marks the system `always_false`;
* **implications** $x_i \le x_j$ become one check `x[i] == 1 && x[j] == 0 → false`;
* **every other row** is evaluated arithmetically.

For the NCCA classifier panel almost everything is affine, so a classification is a few dozen byte comparisons; the
19-property panel adds about 9 s to a 17 s count of the full class, most of it the 9.9 GB of output.  The 64-bit mask
of a solution is counted in a per-thread hash map behind a one-entry cache (consecutive solutions almost always share
the mask); per-property counts are derived from the exact mask counts at the end.

## 6. Output

Records (`mask_bytes` of mask, then the solution as little-endian 64-bit words, bit $v$ = $x_{v+1}$) are appended to
a per-thread buffer and flushed in 1 MB pieces to a per-thread shard file, opened on first use; after the search the
shards are concatenated behind a 32-byte `CPM1` header, and a JSON side file records the run (`docs/FORMATS.md`).
Nothing in the output path is shared between threads during the search.

## 7. Measurements

Apple M2 Max (8 performance + 4 efficiency cores), Apple clang 21, Homebrew libomp 23, machine otherwise idle:

| run | 12 threads |
|---|---|
| all 147,309,433 NCCAs, count only | 15–17 s (≈ 9 million rules/s) |
| the same with the 19-property panel, all rules written (9.9 GB) | 26 s |
| the 31,206,669 NCCAs keeping an isolated live cell static, count only | 3.3–3.4 s (26 s on one thread) |
| the 21,020 NCCAs without dependence on one corner cell | 0.02 s |

AMD Ryzen 7 PRO 250 (8 cores / 16 threads), Ubuntu 26.04, GCC 15.2: 19.5 s, 30.9 s, 3.7 s, 0.01 s for the same
four runs.  `tests/benchmark.sh` reproduces the table.

Where the time goes, per solution of the full class: $15.5\ \text{s} \times 12 / 1.47\times10^8 \approx
1.3\ \mu$s of core time, of which the search (35 assignments, some 300 row updates, the row scans they trigger, the
undo) is nearly all; recording a solution without output is under 2 % of the profile.

## 8. What was tried and rejected

* *Snapshot undo* (save a row's state on first touch in a node, restore on undo): no faster than replaying the trail;
  more code.
* *Packed 8-byte occurrence records and a combined per-row struct*: no measurable change; the readable layout stays.
* *Dynamic variable ordering* (smallest remaining row weight): 25 % more forced assignments and slower.
* *Re-scanning a row after its own forced assignments only* (without re-queueing rows changed elsewhere): no effect
  — the missed forcings came from rows modified by *other* rows' propagation.
* *Stronger inference* (Gaussian elimination on the equalities, LP bounds): not attempted, because the tree is
  already within 0.3 % of the solution set (Section 2.2).

## 9. Limitations and possible extensions

Rows of more than 64 terms fall back to a full scan (correct, slower); at most 64 classifiers per run; coefficients
and right-hand sides must fit a 32-bit integer.  For *count-only* runs, a decomposition of the remaining system into
independent components near the leaves would allow multiplying sub-counts instead of enumerating; this is
incompatible with per-solution classification and output and was not pursued.  Symmetries of the equation system
(the dihedral group of the square acts on the NCCA system) could reduce enumeration to orbit representatives when
only symmetry-invariant statistics are wanted.
