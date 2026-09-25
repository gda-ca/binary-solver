"""Z3 (SMT): pseudo-Boolean equalities over Bool variables, enumeration with blocking clauses."""
import sys, time
from common import *
import z3

family = sys.argv[1]
nvars, rows, implications = load_system(family_file(family))
x = [z3.Bool(f'x{i}') for i in range(nvars)]
s = z3.Solver()
for terms, rhs in rows:
    lits, target = positive_form(terms, rhs)
    s.add(z3.PbEq([(z3.Not(x[v]) if neg else x[v], w) for w, v, neg in lits], target))
for a, b in implications:
    s.add(z3.Implies(x[a], x[b]))
t0 = time.time()
n = 0
while s.check() == z3.sat:
    m = s.model()
    n += 1
    s.add(z3.Or([z3.Not(xi) if z3.is_true(m.eval(xi, model_completion=True)) else xi for xi in x]))
report('z3-blocking', family, n, time.time() - t0, 1, 'PbEq constraints, one blocking clause per solution')
