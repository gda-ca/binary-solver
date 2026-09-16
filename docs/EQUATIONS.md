# The equations

## Encoding of a rule

A binary rule on the Moore neighbourhood is a Boolean function of the nine cells of the 3×3 window,

```
x y z
t u w          f(x, y, z, t, u, w, a, b, c) ∈ {0, 1}
a b c
```

(`u` is the centre).  Its truth table has 512 entries; entry `w` is the value on the window whose nine bits read as a
binary integer give `w`:

    w = 256 x + 128 y + 64 z + 32 t + 16 u + 8 w + 4 a + 2 b + c        (north-west most significant)

The unknowns of every equation system are these entries, written `x_w` (0 ≤ w ≤ 511).  A rule is a 512-bit vector;
the papers print it as 128 hexadecimal digits with `f(4j+k)` = bit `k` of digit `j` (see `tools/catalog.py`).

## Functional identities and their compilation

An identity file (`.func`) states linear relations between values of `f` at windows built from the free variables
and the constants 0, 1 (complemented variables `!x` are also allowed).  Three relation kinds exist:

| relation | example | meaning after instantiation |
|---|---|---|
| equality | `f(A) = f(B) + f(C) - x;` | integer linear equation `Σ c_w x_w = rhs` |
| inequality | `f(A) <= f(B);` | implication `x_A ≤ x_B` (as Booleans: `x_A = 1 ⇒ x_B = 1`) |
| inequation | `f(A) != f(B);` | `x_A + x_B = 1` (exclusive or) |

The generator (`tools/generate_functional_equation_system.py`) substitutes every assignment of the free variables
(2^9 = 512 for an identity in all nine cells), turning each instance into a relation between concrete entries `x_w`.
The entries `x_0 = f(0,…,0)` and `x_511 = f(1,…,1)` are not unknowns of the solver but the constants 0 and 1 (every
family considered here contains the rigid translations, for which they hold; an identity file that fixes them
otherwise is rejected), and are always eliminated.  Every other entry that an identity fixes (`f(1,0,…,0) = 0`, say)
is substituted into the remaining equations and kept as a one-variable equation `x_w = c`, so that the compiled
system still states it (`--no-substitute-fixed` skips the substitution).  Tautologies are dropped, the equations
deduplicated.  The result is a sparse text system over the 510 remaining unknowns `x_1 … x_510`; the raw
(pre-deduplication) instances are kept in `equations/raw/` for auditing.

## Number conservation

A cellular automaton is number-conserving if every update preserves the number of 1s of every finite configuration
(equivalently of every periodic configuration).  For a 2D rule this is a *local* condition: by the characterisation
of Durand, Formenti and Róka (2003), extending Boccara and Fukś (1998, 2002) to two dimensions, `f` is number-conserving
iff it satisfies, for all windows, the flux identity used in `identities/number_conserving.func`:

```
f(x,y,z,t,u,w,a,b,c) =  x
    + f(0,y,z,0,u,w,0,b,c) + f(0,0,y,0,0,u,0,0,b) + f(0,0,0,0,y,z,0,u,w) + f(0,0,0,0,0,y,0,0,u) + f(0,0,0,0,0,0,0,y,z) + f(0,0,0,0,0,0,0,0,y)
    + f(0,0,0,t,u,w,a,b,c) + f(0,0,0,0,t,u,0,a,b) + f(0,0,0,0,0,t,0,0,a) + f(0,0,0,0,0,0,t,u,w) + f(0,0,0,0,0,0,0,t,u) + f(0,0,0,0,0,0,0,0,t)
    - f(0,x,y,0,t,u,0,a,b) - f(0,0,x,0,0,t,0,0,a) - f(0,0,0,x,y,z,t,u,w) - f(0,0,0,0,x,y,0,t,u) - f(0,0,0,0,0,x,0,0,t)
    - f(0,0,0,0,0,0,x,y,z) - f(0,0,0,0,0,0,0,x,y) - f(0,0,0,0,0,0,0,0,x)
    - f(0,0,0,0,u,w,0,b,c) - f(0,0,0,0,0,u,0,0,b) - f(0,0,0,0,0,0,0,u,w) - f(0,0,0,0,0,0,0,0,u)
```

Read it as follows: the new value of the centre equals the old value of the north-west cell `x` plus the net flux
through the window, where every flux term is `f` evaluated on a translate of the window with the cells outside the
overlap set to 0 — the telescoping structure guarantees that summing the identity over a finite configuration gives
"number of 1s after = number of 1s before".  Conversely every number-conserving `f` satisfies it (the zero-padded
translates are exactly the configurations obtained by cutting the plane along lines through the window), so the
solutions of the instantiated system are precisely the number-conserving rules.  Instantiated over the 512 windows and
deduplicated, the identity gives **399 equations** in the 510 unknowns (`equations/dedup/simplified_equations.txt`),
with 2 to 17 terms per row, coefficients ±1 and right-hand sides in {−1, 0, 1}; two-variable rows such as
`x_56 + x_455 = 1` are the mirror pairs forced by the two constant windows.  The system has exactly
**147,309,433** Boolean solutions.

The alternative characterisation by an explicit motion representation (Kari–Taati, Moreira–Boccara–Goles) is not used
here; the flux identity is what makes the constraint linear in the unknown table.

## Classifier identities

Every other file in `identities/` is a property of the rule expressed the same way; `identities/README.md` lists them.
Some examples:

* symmetries: `f(x,y,z,t,u,w,a,b,c) = f(c,b,a,w,u,t,z,y,x)` (rotation by 180°); the four reflections; the full `D4`;
  black–white symmetry `f(!x,…,!c) = !f(x,…,c)`;
* dependence: `f(0,y,…) = f(1,y,…)` (the rule does not read cell `x`); the von Neumann and diagonal sub-neighbourhoods;
  totalistic and outer-totalistic classes (permutation invariance inside a class of cells);
* order: `f(0,y,…) <= f(1,y,…)` for every cell (monotone), the antitone and one-sided variants;
* permutivity: `f(0,y,…) != f(1,y,…)`;
* microdynamics: the images of the ten one-cell windows fix the one-step motion of an isolated particle
  (`isolated_particle_east.func`: the single 1 moves one cell east), and dually of an isolated hole.

A classifier compiles into per-solution checks that the solver evaluates at every leaf: fixed values `x_w = c`,
XOR relations `x_i ⊕ x_j = c` (from `x_i - x_j = 0`, `x_i + x_j = 1`, `!=`), implications (`<=`), and generic rows
evaluated arithmetically.  A rule satisfies the property iff all checks pass; the property bit is set in its mask.
Because the base family and the classifiers share the variables, any set of identities can also be *intersected* by
concatenating their equation files and using the result as the base property (e.g. NCCAs independent of one cell).

## What the enumeration is

The search is exact and exhaustive: it visits every Boolean assignment consistent with the base system (a leaf of
the propagation-pruned search tree is a complete solution, and every solution is a leaf), so the output is the full
list of rules of the family, each exactly once, in a deterministic order for a fixed variable ordering and thread count
(the order across threads depends on scheduling; the plain-shard catalogue defines the *catalogue index* as the
position in the concatenation of the shards in alphabetical order).
