# File formats and command line

## `.func` identity files (input of the generator)

```
# comments start with #
vars: x, y, z, t, u, w, a, b, c            # the free variables, in truth-table bit order (most significant first)

f(x, y, z, t, u, w, a, b, c) = f(c, b, a, w, u, t, z, y, x);      # equality (may span several lines, ends with ;)
f(0, y, z, t, u, w, a, b, c) <= f(1, y, z, t, u, w, a, b, c);    # inequality  (also >=)
f(x, y, z, t, 0, w, a, b, c) != f(x, y, z, t, 1, w, a, b, c);    # inequation
f(0, 0, 0, 0, 0, 0, 0, 0, 0) = 0;                                # constants fix table entries
```

Arguments of `f` are variables, constants 0/1, or complemented variables `!x`; a bare variable in a linear expression
(`... = x + f(...)`) contributes its 0/1 value.  Every identity is instantiated over all assignments of the variables
it mentions.

## Equation systems (input of the solver)

One relation per line over the unknowns `x_w` (1-based truth-table indices after the elimination of `x_0`, `x_511`;
the solver internally maps `x_w` to variable `w-1`, so a system may use any contiguous range):

```
x_56 + x_455 = 1            # integer linear equation: terms ±x_w or c*x_w, integer right-hand side
x_7 + x_56 + x_448 = 1
x_1 - x_5 = 0
x_1 <= x_3                  # implication between two unknowns (x_i <= x_j, x_i >= x_j)
x_507 = 1                   # fixed value
x_12 != x_44                # exclusive or
```

Blank lines are ignored.  Concatenating systems intersects the families.

## Command line (`src/solve_omp_opt`)

```
solve_omp_opt --base-property BASE.txt [--property name=PATH]... [--threads N] [--spawn-depth D]
              [--report-every K] [--count-only] [--out-file results.bin] [--metadata-file results.json]
              [--write-nonzero-masks-only]
```

* `--base-property` (or first positional argument): the family to enumerate.
* `--property name=PATH`: a classifier (up to 64); bit `i` of the mask is the `i`-th `--property`.
* `--count-only`: enumerate and count without writing.
* `--out-file`: write the `CPM1` file; the metadata JSON defaults to the same stem with `.json`.
* `--write-nonzero-masks-only`: keep only solutions that satisfy at least one classifier (the counts still cover all).
* `--threads`, `--spawn-depth` (default 8): tuning of the OpenMP task decomposition; `--report-every K`: progress lines.

## `CPM1` output

| offset | size | content |
|---|---|---|
| 0 | 4 | magic `CPM1` |
| 4 | 4 | version (1) |
| 8 | 4 | `nvars` |
| 12 | 4 | `nprops` |
| 16 | 4 | `mask_bytes` = ⌈nprops/8⌉ |
| 20 | 4 | `solution_bytes` = 8·⌈nvars/64⌉ |
| 24 | 8 | `total_records` |
| 32 | … | records: `mask_bytes` (little-endian mask) + `solution_bytes` (bit `w-1` = `x_w`, little-endian 64-bit words) |

The JSON side file (`ca_property_mask_v1`) records the base system (path, `nvars`, `nrows`), every classifier (bit,
name, path, number of rows and of compiled checks), `total_base_solutions`, `written_solution_records`,
`elapsed_seconds`, `property_counts` (per property) and `exact_mask_counts` (per distinct mask).

## Legacy plain shards (the layout of the published catalogue)

An earlier version of the solver wrote one file per thread, `worker_<t>.bin`, without header, `8·⌈nvars/64⌉` bytes
per solution (64 bytes for 510 unknowns), same bit layout as a `CPM1` record without mask.  The
*catalogue index* of a rule is its position in the concatenation of the shards in glob (alphabetical) order —
`worker_0, worker_1, worker_10, worker_11, worker_2, …`.  The original catalogue of the 147,309,433 NCCAs is such a
set of 12 shards (8.8 GB); it is not part of this repository.  The same rules are produced by `solve_omp_opt` from
`equations/dedup/simplified_equations.txt` in `CPM1` form (`out/ncca.bin.part.<t>` are its per-thread shards before
concatenation).  The assignment of rules to threads, hence any position-based index, depends on the thread count and
scheduling; the *content hash* of a rule — sha256 of its hex table, `tools/catalog.py: stable_id` — is the
scheduling-independent identifier.

## Reading the outputs

`tools/catalog.py` (numpy only): `CPM1(path)` — iterate `(mask, bits)`, index by position, `names(mask)`;
`Shards(dir)` — index by catalogue index, `find(lut_hex)`; `bits_to_hex`, `hex_to_bits`, `record_to_bits`.
`tools/decode_solutions.py FILE NVARS` prints solutions as bit strings.
