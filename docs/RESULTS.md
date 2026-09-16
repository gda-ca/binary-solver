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

Total base solutions 147,309,433; elapsed 43 s (12 threads, Apple M2 Max).  Rules of the
class with each property:

| property | rules |
|---|---|
| axis_reflection_symmetric | 1 |
| black_white_symmetric | 1,447 |
| center_blind | 0 |
| diagonal_only | 0 |
| diagonal_reflection_symmetric | 1 |
| diagonal_totalistic | 0 |
| isotropic_non_totalistic | 1 |
| life_like | 1 |
| ortho_diag_semitotalistic | 1 |
| orthogonal_totalistic | 0 |
| outer_totalistic | 1 |
| reflection_anti_diagonal | 173 |
| reflection_left_right | 2,667 |
| reflection_main_diagonal | 173 |
| reflection_top_bottom | 2,667 |
| rotation_180 | 21 |
| rotation_symmetric | 5 |
| totalistic | 0 |
| von_neumann | 0 |

(The nine rigid translations are the only rules with the full symmetries; the 1,447 black–white symmetric rules and the
2,667 rules with one axis reflection are the largest symmetric subclasses; no rule of the class is totalistic,
orthogonal- or diagonal-totalistic, centre-blind, or restricted to the von Neumann or diagonal cross.)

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
