"""Validation of the functional CNF encoding: on random small systems the number of CNF models (over all variables)
and the number of distinct rule-bit assignments both equal the brute-force count.  Run: python test_encoding.py"""
import itertools, random
from common import *
from pysat.solvers import Cadical195

rng = random.Random(5)
for trial in range(300):
    n = rng.randint(3, 10)
    rows = []
    for _ in range(rng.randint(1, 4)):
        k = rng.randint(1, min(5, n)); vs = rng.sample(range(n), k)
        rows.append((sorted((rng.choice([1, -1, 2, -2, 3, 5]), v) for v in vs), rng.randint(-3, 4)))
    imps = [tuple(rng.sample(range(n), 2)) for _ in range(rng.randint(0, 2))]
    brute = sum(1 for x in itertools.product((0, 1), repeat=n)
                if all(sum(c * x[v] for c, v in t) == r for t, r in rows) and all(not (x[a] and not x[b]) for a, b in imps))
    cnf = build_cnf(n, rows, imps)
    # a SAT solver enumerates the free variables below its highest variable index, but knows nothing about
    # variables above it (in the real systems every variable occurs; here we divide them out)
    known = max(abs(l) for cl in cnf.clauses for l in cl)
    expected = brute // 2 ** sum(1 for v in range(n) if v + 1 > known)
    proj = full = 0
    with Cadical195(bootstrap_with=cnf.clauses) as s:
        while s.solve():
            m = s.get_model(); proj += 1; s.add_clause([-l for l in m[:n]])
    with Cadical195(bootstrap_with=cnf.clauses) as s:
        while s.solve():
            m = s.get_model(); full += 1; s.add_clause([-l for l in m])
    assert expected == proj == full, (trial, brute, expected, proj, full, rows, imps)
print('functional CNF encoding OK on 300 random systems')
