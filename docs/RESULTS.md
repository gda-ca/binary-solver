# Reproducible counts

All numbers below come from runs of `src/solve_omp_opt` on the compiled systems in `equations/dedup/`; the JSON
metadata of the runs is preserved in the internal project (`results/catalog_studies/`), the commands are given here.

## The class

```
src/solve_omp_opt --base-property equations/dedup/simplified_equations.txt --count-only
```

**147,309,433** binary Moore-neighbourhood number-conserving rules (399 equations, 510 unknowns).  The number was
first obtained by Dominik Falkiewicz with an independent Python solver; this solver, developed from the ground up,
reproduces it exactly; it was also reproduced with an independently constructed equation system and, in the
structural paper, recounted exactly from the lattice-of-orientations structure of the class.

## The classifier panel

```
src/solve_omp_opt --base-property equations/dedup/simplified_equations.txt \
    --property axis_reflection_symmetric=equations/dedup/axis_reflection_symmetric_equations.txt ... (19 properties) \
    --out-file out/ncca_panel.bin
```

Total base solutions 147,309,433; elapsed 26 s (12 threads, Apple M2 Max, idle; metadata of the run:
`docs/results/ncca_panel_metadata.json`).  Rules of the class with each property:

| property | rules |
|---|---|
| axis_reflection_symmetric | 1 |
| black_white_symmetric | 1,447 |
| center_blind | 144 |
| diagonal_only | 9 |
| diagonal_reflection_symmetric | 1 |
| diagonal_totalistic | 1 |
| isotropic_non_totalistic | 1 |
| life_like | 1 |
| ortho_diag_semitotalistic | 1 |
| orthogonal_totalistic | 1 |
| outer_totalistic | 1 |
| reflection_anti_diagonal | 173 |
| reflection_left_right | 2,667 |
| reflection_main_diagonal | 173 |
| reflection_top_bottom | 2,667 |
| rotation_180 | 21 |
| rotation_symmetric | 5 |
| totalistic | 0 |
| von_neumann | 9 |

Only the identity has the full symmetry of the square (it is the only rule invariant under both axis reflections, and the only one invariant under both diagonal reflections); the 1,447 black–white symmetric rules and
the 2,667 rules with one axis reflection are the largest symmetric subclasses.  No rule of the class is totalistic;
the 144 centre-blind rules, the 9 von Neumann rules and the 9 diagonal-only rules agree with the neighbourhood-subset
counts below (`independent_u`, `von_neumann`, `diagonal_von_neumann`), and each of these counts is reproduced by
enumerating the concatenated system directly.

*Correction.*  An earlier run of this panel (April 2026, with a previous version of the classifier compilation)
reported 0 for `center_blind`, `diagonal_only`, `diagonal_totalistic`, `orthogonal_totalistic` and `von_neumann`:
classifiers whose systems contain fixed values `x_w = c` were compiled with the wrong parity relative to the
constant node of the union–find, so every such classifier tested as false.  The present numbers come from the
current solver and were cross-checked against direct enumeration.

## Further restricted families (checked by `tests/smoke_test.sh`)

NCCAs that in addition satisfy one classifier, counted with the base system concatenated with the classifier's system
(`cat equations/dedup/simplified_equations.txt equations/dedup/<name>_equations.txt > out/x.txt; src/solve_omp_opt
--base-property out/x.txt --count-only`):

| classifier | rules |
|---|---|
| `v0_static` (an isolated live cell stays), also `isolated_particle_static` | 31,206,669 |
| `sparse_frozen` | 737,729 |
| `center_monotone` | 42,979 |
| `independent_a` | 21,020 |
| `independent_b` | 1,756 |
| `monotone` | 9 |

## Neighbourhood subsets

Single-site irrelevance classifiers (`independent_<cell>.func`) give, for every subset of the nine cells, the number of
NCCAs that can be written using only those cells (`representable_count`: rules whose exact mask contains every ignored
cell).  Selected subsets:

| subset | cells | NCCAs representable |
|---|---|---|
| full_3x3 | x y z t u w a b c | 147,309,433 |
| top_2x3 | x y z t u w | 74 |
| top_2x3_plus_a | x y z t u w a | 151 |
| top_2x3_plus_b | x y z t u w b | 215 |
| top_2x3_plus_c | x y z t u w c | 151 |
| full_minus_a | x y z t u w b c | 21,020 |
| full_minus_b | x y z t u w a c | 1,756 |
| full_minus_c | x y z t u w a b | 21,020 |
| top_2x3_minus_x | y z t u w | 11 |
| top_2x3_minus_y | x z t u w | 7 |
| top_2x3_minus_z | x y t u w | 11 |
| top_2x3_minus_t | x y z u w | 11 |
| top_2x3_minus_u | x y z t w | 7 |
| top_2x3_minus_w | x y z t u | 11 |
| von_neumann | y t u w b | 9 |
| diagonal_von_neumann | x z u a c | 9 |
| center_only | u | 1 |
| center_blind | x y z t w a b c | 144 |
| top_row | x y z | 5 |
| middle_row | t u w | 5 |
| bottom_row | a b c | 5 |

By size of the subset (number of subsets, subsets with at least one rule, largest count):

| size | subsets | non-empty | largest count |
|---|---|---|---|
| 0 | 1 | 0 | 0 |
| 1 | 9 | 9 | 1 |
| 2 | 36 | 36 | 2 |
| 3 | 84 | 84 | 5 |
| 4 | 126 | 126 | 6 |
| 5 | 126 | 126 | 11 |
| 6 | 84 | 84 | 74 |
| 7 | 36 | 36 | 503 |
| 8 | 9 | 9 | 21,020 |
| 9 | 1 | 1 | 147,309,433 |

The 2×3 sub-neighbourhood reproduces the known count of 74 rules; the jump to 147,309,433 happens only at the full
3×3 window.

## Intersections as base systems

```
cat equations/dedup/simplified_equations.txt equations/dedup/independent_a_equations.txt > ncca_no_nw.txt
src/solve_omp_opt --base-property ncca_no_nw.txt --count-only        # 21,020 rules, 0.1 s
```

`tests/smoke_test.sh` runs this system with two classifiers and checks the counts (rotation by 180°: 1; black–white
symmetric: 40).
