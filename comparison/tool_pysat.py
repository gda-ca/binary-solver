"""PySAT with CaDiCaL: enumerate the solutions of the functional CNF with blocking clauses over the rule bits."""
import sys, time
from common import *
from pysat.solvers import Cadical195

family = sys.argv[1]
nvars, rows, implications = load_system(family_file(family))
cnf = build_cnf(nvars, rows, implications)
t0 = time.time()
n = 0
with Cadical195(bootstrap_with=cnf.clauses) as s:
    while s.solve():
        model = s.get_model()
        n += 1
        s.add_clause([-l for l in model[:nvars]])
report('pysat-cadical-blocking', family, n, time.time() - t0, 1,
       f'CNF {cnf.next} vars, {len(cnf.clauses)} clauses; one blocking clause per solution')
