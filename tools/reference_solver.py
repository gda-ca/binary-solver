#!/usr/bin/env python3
"""A reference implementation of binary-solver in plain Python.

Same algorithm as src/solve_omp_opt.cpp, written for reading rather than for speed: the parallel task
decomposition is left out and the classifiers are evaluated directly instead of being compiled into cheap checks.
Everything else - the row slacks, propagation to a fixpoint, the trail-based undo, the static variable order - is
the same, so this file is the place to understand what the fast solver does.

The problem.  Unknowns x_1, ..., x_n take the values 0 or 1.  A system is a list of integer-linear equations
    sum_i c_i x_i = b
plus implications  x_a = 1 => x_b = 1  (written "x_a <= x_b").  We enumerate every solution.

The idea.  Depth-first search assigns the unknowns one by one.  For each equation we keep two numbers, the
*slacks*, that say how much room the equation still has on either side:
    lo = (right-hand side minus the assigned part) - (least the unassigned part can contribute)
    hi = (most the unassigned part can contribute) - (right-hand side minus the assigned part)
The equation can still be satisfied only if lo >= 0 and hi >= 0 (the bounds may leave gaps; the test is sound but
not complete).  Assigning a value to an unknown of the equation
lowers exactly one of the two slacks by the absolute value of its coefficient: for a positive coefficient the
value 1 lowers lo and the value 0 lowers hi, for a negative coefficient it is the other way round.  Hence
    - a negative slack means the branch is dead,
    - if |c| exceeds the slack that a value would consume, that value is impossible and the other one is forced.
After every assignment the values forced by this test are propagated until it forces nothing more; on the systems this solver
was written for, that leaves almost no dead branches, so the search tree has about two nodes per solution.

Usage:  reference_solver.py BASE.txt [--property NAME=FILE]... [--count-only] [--out FILE] [--limit N]
Output records are the solver's hex convention (see tools/catalog.py), one rule per line with its property mask.
"""
from __future__ import annotations
import argparse
import re
import sys
from dataclasses import dataclass, field

# ----------------------------------------------------------------------------------------------- the equation file

@dataclass
class Row:
    terms: list[tuple[int, int]]   # (coefficient, variable), variables are 0-based
    rhs: int

@dataclass
class System:
    nvars: int
    rows: list[Row]
    implications: list[tuple[int, int, int, int]]   # (var, value, implied_var, implied_value)

TERM = re.compile(r'^(-?)(?:(\d+)\*)?x_(\d+)$')

def parse_system(text: str) -> System:
    """The generator's syntax: 'c*x_i + x_j - x_k = b' and 'x_i <= x_j'; white space is ignored."""
    rows, implications, max_var = [], [], -1
    for line in text.splitlines():
        line = line.replace(' ', '')
        if not line:
            continue
        if '<=' in line:
            a, b = (int(s[2:]) - 1 for s in line.split('<='))
            max_var = max(max_var, a, b)
            if a != b:
                implications += [(a, 1, b, 1), (b, 0, a, 0)]   # x_a = 1 => x_b = 1, and its contrapositive
            continue
        lhs, rhs = line.split('=')
        coeffs: dict[int, int] = {}
        if lhs != '0':
            for term in re.findall(r'[+-]?[^+-]+', lhs):
                sign, coeff, var = TERM.match(term.lstrip('+')).groups()
                var = int(var) - 1
                max_var = max(max_var, var)
                coeffs[var] = coeffs.get(var, 0) + (-1 if sign else 1) * (int(coeff) if coeff else 1)
        terms = sorted((c, v) for v, c in coeffs.items() if c != 0)
        if terms or int(rhs) != 0:
            rows.append(Row(terms, int(rhs)))
    return System(max_var + 1, rows, implications)

# ----------------------------------------------------------------------------------------------- the search state

@dataclass
class RowState:
    slack: list[int]          # [lo, hi]
    max_magnitude: int        # largest |coefficient| in the row: below it a slack can force a value

class Solver:
    def __init__(self, system: System):
        self.system = system
        n = system.nvars
        self.x: list[int | None] = [None] * n
        # for every variable, its occurrences: (row index, |coefficient|, side consumed by the value 0, coefficient)
        # where side 0 is lo and side 1 is hi; the value 1 consumes the other side
        self.occurrences: list[list[tuple[int, int, int]]] = [[] for _ in range(n)]
        self.rows: list[RowState] = []
        for r, row in enumerate(system.rows):
            least = sum(c for c, _ in row.terms if c < 0)
            most = sum(c for c, _ in row.terms if c > 0)
            self.rows.append(RowState([row.rhs - least, most - row.rhs], max((abs(c) for c, _ in row.terms), default=0)))
            for c, v in row.terms:
                self.occurrences[v].append((r, abs(c), 1 if c > 0 else 0))
        self.implied: dict[tuple[int, int], list[tuple[int, int]]] = {}
        for var, value, implied_var, implied_value in system.implications:
            self.implied.setdefault((var, value), []).append((implied_var, implied_value))
        # static branching order: most constrained first (sum of |coefficients|, then number of rows)
        weight = [sum(a for _, a, _ in occ) for occ in self.occurrences]
        self.order = sorted(range(n), key=lambda v: (-weight[v], -len(self.occurrences[v]), v))
        self.trail: list[int] = []          # assigned variables, in order of assignment (for undo)
        self.queue: list[int] = []          # rows that may force a value and have not been examined since
        self.in_queue = [False] * len(self.rows)
        self.nodes = 0

    # -- the three operations of the search --------------------------------------------------------------------

    def assign(self, v: int, value: int) -> bool:
        """x_v = value.  Updates the slacks of the rows of v; returns False if a row becomes unsatisfiable."""
        if self.x[v] is not None:
            return self.x[v] == value
        self.x[v] = value
        self.trail.append(v)
        ok = True
        for r, magnitude, side_of_zero in self.occurrences[v]:
            row = self.rows[r]
            side = side_of_zero ^ value
            row.slack[side] -= magnitude
            if row.slack[side] < 0:
                ok = False
            if row.slack[side] < row.max_magnitude and not self.in_queue[r]:
                self.in_queue[r] = True
                self.queue.append(r)
        if not ok:
            return False
        for implied_var, implied_value in self.implied.get((v, value), ()):
            if not self.assign(implied_var, implied_value):
                return False
        return True

    def propagate(self) -> bool:
        """Assign every forced value until no row can force anything more.  False on a contradiction."""
        head = 0
        while head < len(self.queue):
            r = self.queue[head]
            head += 1
            self.in_queue[r] = False
            if not self.settle_row(r):
                return False
        return True

    def settle_row(self, r: int) -> bool:
        row = self.rows[r]
        while True:
            if row.slack[0] >= row.max_magnitude and row.slack[1] >= row.max_magnitude:
                return True                       # neither value of any variable can be excluded
            changed = False
            for c, v in self.system.rows[r].terms:
                if self.x[v] is not None:
                    continue
                side_of_zero = 1 if c > 0 else 0
                zero_impossible = abs(c) > row.slack[side_of_zero]
                one_impossible = abs(c) > row.slack[side_of_zero ^ 1]
                if zero_impossible and one_impossible:
                    return False
                if zero_impossible or one_impossible:
                    if not self.assign(v, 1 if zero_impossible else 0):
                        return False
                    changed = True                # the slacks of this row moved: look at its terms again
            if not changed:
                return True

    def undo(self, mark: int) -> None:
        """Return to the state at trail position `mark` by reversing the assignments made since."""
        while len(self.trail) > mark:
            v = self.trail.pop()
            value = self.x[v]
            self.x[v] = None
            for r, magnitude, side_of_zero in self.occurrences[v]:
                self.rows[r].slack[side_of_zero ^ value] += magnitude

    # -- the enumeration ----------------------------------------------------------------------------------------

    def solutions(self):
        """Yield every solution as a list of 0/1 values (the list is reused: copy it if you keep it)."""
        if any(row.slack[0] < 0 or row.slack[1] < 0 for row in self.rows):
            return
        self.queue = list(range(len(self.rows)))
        self.in_queue = [True] * len(self.rows)
        if self.propagate():
            yield from self.search(0)

    def search(self, pos: int):
        while pos < len(self.order) and self.x[self.order[pos]] is not None:
            pos += 1
        if pos == len(self.order):
            yield self.x
            return
        v = self.order[pos]
        for value in (0, 1):
            self.nodes += 1
            for r in self.queue:
                self.in_queue[r] = False
            self.queue = []
            mark = len(self.trail)
            if self.assign(v, value) and self.propagate():
                yield from self.search(pos + 1)
            self.undo(mark)

# ----------------------------------------------------------------------------------------------- classification

def satisfies(system: System, x: list[int]) -> bool:
    """Does the complete assignment x satisfy the system?  (The C++ solver compiles this into cheaper checks.)"""
    return all(sum(c * x[v] for c, v in row.terms) == row.rhs for row in system.rows) and \
        all(x[a] != value or x[b] == implied for a, value, b, implied in system.implications)

def to_hex(x: list[int]) -> str:
    """The catalogue convention of tools/catalog.py: f(4j+k) = bit k of hex digit j, with f(0)=0, f(2^n-1)=1."""
    bits = [0] + list(x) + [1]
    return ''.join(format(sum(bits[4 * j + k] << k for k in range(4)), 'x') for j in range(len(bits) // 4))

def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('base')
    ap.add_argument('--property', action='append', default=[], metavar='NAME=FILE')
    ap.add_argument('--count-only', action='store_true')
    ap.add_argument('--out', help='write "mask hex" lines here (default: stdout unless --count-only)')
    ap.add_argument('--limit', type=int, default=0, help='stop after N solutions (0 = all)')
    args = ap.parse_args(argv)

    system = parse_system(open(args.base).read())
    properties = []
    for spec in args.property:
        name, _, path = spec.partition('=')
        properties.append((name, parse_system(open(path).read())))
    out = None if args.count_only else (open(args.out, 'w') if args.out else sys.stdout)

    solver = Solver(system)
    total, counts = 0, [0] * len(properties)
    for x in solver.solutions():
        total += 1
        mask = 0
        for i, (_, prop) in enumerate(properties):
            if satisfies(prop, x):
                mask |= 1 << i
                counts[i] += 1
        if out:
            print(f'{mask:x} {to_hex(x)}', file=out)
        if args.limit and total >= args.limit:
            break
    print(f'solutions: {total}   search nodes: {solver.nodes}', file=sys.stderr)
    for (name, _), count in zip(properties, counts):
        print(f'  {name}: {count}', file=sys.stderr)
    return 0

if __name__ == '__main__':
    sys.exit(main())
