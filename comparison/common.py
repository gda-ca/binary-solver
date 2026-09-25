"""Shared pieces of the comparison benchmark: the families, the equation-file loader, a functional CNF encoding.

A family is the NCCA base system optionally concatenated with one classifier system (docs/RESULTS.md).  Every tool
script builds its model from the same parsed rows and implications, and reports {"tool", "family", "count",
"seconds", "threads", "note"} as one JSON line on stdout.
"""
from __future__ import annotations
import itertools, json, os, re, sys, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEDUP = ROOT / 'equations' / 'dedup'
OUT = ROOT / 'out' / 'comparison'

# name -> (restriction file or None, known number of rules)
FAMILIES = {
    'independent_a': ('independent_a_equations.txt', 21020),
    'sparse_frozen': ('sparse_frozen_equations.txt', 737729),
    'v0_static': ('v0_static_equations.txt', 31206669),
    'full': (None, 147309433),
}

def family_file(name: str) -> Path:
    """The equation file of a family (the base system concatenated with the restriction), written under out/."""
    OUT.mkdir(parents=True, exist_ok=True)
    restriction, _ = FAMILIES[name]
    path = OUT / f'ncca_{name}.txt'
    text = (DEDUP / 'simplified_equations.txt').read_text()
    if restriction:
        text += (DEDUP / restriction).read_text()
    path.write_text(text)
    return path

TERM = re.compile(r'^(-?)(?:(\d+)\*)?x_(\d+)$')

def load_system(path: Path):
    """Parse an equation file (the generator's syntax).  Returns (nvars, rows, implications) with
    rows = [([(coeff, var0), ...], rhs)], implications = [(a0, b0)] meaning x_a = 1 => x_b = 1; variables 0-based."""
    rows, implications, max_var = [], [], -1
    for raw in path.read_text().splitlines():
        line = raw.replace(' ', '')
        if not line:
            continue
        if '<=' in line:
            a, b = (int(s[2:]) - 1 for s in line.split('<='))
            max_var = max(max_var, a, b)
            if a != b:
                implications.append((a, b))
            continue
        lhs, rhs = line.split('=')
        coeffs: dict[int, int] = {}
        if lhs != '0':
            for term in re.findall(r'[+-]?[^+-]+', lhs):
                m = TERM.match(term.lstrip('+'))
                if not m:
                    raise ValueError(f'cannot parse {raw!r}')
                sign, c, v = m.groups()
                var = int(v) - 1
                max_var = max(max_var, var)
                coeffs[var] = coeffs.get(var, 0) + (-1 if sign else 1) * (int(c) if c else 1)
        terms = sorted((c, v) for v, c in coeffs.items() if c != 0)
        rhs = int(rhs)
        if terms or rhs != 0:
            rows.append((terms, rhs))
    return max_var + 1, rows, implications

def positive_form(terms, rhs):
    """Rewrite sum c_i x_i = rhs with positive weights over literals: negative terms use the negated variable
    (c x = -|c| x = |c| (1 - x) - |c|).  Returns ([(weight, var, negated)], rhs')."""
    lits, shift = [], 0
    for c, v in terms:
        if c > 0:
            lits.append((c, v, False))
        else:
            lits.append((-c, v, True))
            shift += -c
    return lits, rhs + shift

class CNF:
    """A CNF over x_1..x_n (DIMACS variables 1..n) with a *functional* Tseitin encoding of every row: the sum is
    computed by a ripple-carry adder network whose gate outputs are defined by equivalences, so each assignment of
    the x's extends to exactly one assignment of the auxiliary variables.  Model counts over all variables therefore
    equal the number of solutions, without projection."""

    def __init__(self, nvars):
        self.nvars = nvars
        self.next = nvars
        self.clauses = []

    def new(self):
        self.next += 1
        return self.next

    def contradiction(self):
        """Make the formula unsatisfiable (a fresh variable asserted both ways; no empty clause, which some
        parsers reject)."""
        t = self.new()
        self.clauses += [[t], [-t]]

    def xor3(self, a, b, c):
        s = self.new()
        for pa, pb, pc in itertools.product((1, -1), repeat=3):
            parity = (pa > 0) ^ (pb > 0) ^ (pc > 0)   # parity of the number of true inputs
            # if the inputs have the signs (pa, pb, pc) then s = parity
            self.clauses.append([-pa * a, -pb * b, -pc * c, s if parity else -s])
        return s

    def maj3(self, a, b, c):
        m = self.new()
        self.clauses += [[-a, -b, m], [-a, -c, m], [-b, -c, m], [a, b, -m], [a, c, -m], [b, c, -m]]
        return m

    def add_bits(self, x, y):
        """Sum of two binary numbers given as lists of literals (LSB first; 0 = constant false)."""
        out, carry = [], 0
        for i in range(max(len(x), len(y))):
            a = x[i] if i < len(x) else 0
            b = y[i] if i < len(y) else 0
            bits = [l for l in (a, b, carry) if l != 0]
            if not bits:
                out.append(0)
            elif len(bits) == 1:
                out.append(bits[0])
                carry = 0
            elif len(bits) == 2:
                p, q = bits
                s = self.new()
                self.clauses += [[-p, -q, -s], [p, q, -s], [-p, q, s], [p, -q, s]]   # s = p xor q
                c = self.new()
                self.clauses += [[-p, -q, c], [p, -c], [q, -c]]                       # c = p and q
                out.append(s)
                carry = c
            else:
                out.append(self.xor3(*bits))
                carry = self.maj3(*bits)
        if carry:
            out.append(carry)
        return out

    def add_row(self, terms, rhs):
        lits, target = positive_form(terms, rhs)
        total = sum(w for w, _, _ in lits)
        if target < 0 or target > total:
            self.contradiction()
            return
        acc = []
        for w, v, neg in lits:
            lit = -(v + 1) if neg else (v + 1)
            number, k = [], w
            while k:                        # w * lit as a binary number
                number.append(lit if k & 1 else 0)
                k >>= 1
            acc = self.add_bits(acc, number)
        for i, bit in enumerate(acc):
            want = (target >> i) & 1
            if bit == 0:
                if want:
                    self.contradiction()
            else:
                self.clauses.append([bit if want else -bit])
        if target >> len(acc):
            self.contradiction()

    def add_implication(self, a, b):
        self.clauses.append([-(a + 1), b + 1])

    def write_dimacs(self, path: Path):
        with open(path, 'w') as f:
            f.write(f'p cnf {self.next} {len(self.clauses)}\n')
            for cl in self.clauses:
                f.write(' '.join(map(str, cl)) + ' 0\n')

def build_cnf(nvars, rows, implications) -> CNF:
    cnf = CNF(nvars)
    for terms, rhs in rows:
        cnf.add_row(terms, rhs)
    for a, b in implications:
        cnf.add_implication(a, b)
    return cnf

def report(tool, family, count, seconds, threads=1, note=''):
    expected = FAMILIES[family][1]
    print(json.dumps({'tool': tool, 'family': family, 'count': count, 'expected': expected,
                      'correct': (count == expected) if isinstance(count, int) else None,
                      'seconds': round(seconds, 3), 'threads': threads, 'note': note}), flush=True)
