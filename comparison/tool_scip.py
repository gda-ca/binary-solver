"""SCIP's solution counting (constraint integer programming with LP relaxation; single-threaded)."""
import sys, time
from common import *
from pyscipopt import Model

family = sys.argv[1]
nvars, rows, implications = load_system(family_file(family))
m = Model('ncca')
m.hideOutput()
x = [m.addVar(f'x{i}', vtype='B') for i in range(nvars)]
for terms, rhs in rows:
    m.addCons(sum(c * x[v] for c, v in terms) == rhs)
for a, b in implications:
    m.addCons(x[a] <= x[b])
t0 = time.time()
m.count()
n = m.getNCountedSols()
report('scip-count', family, n, time.time() - t0, 1, f'SCIP {m.version()} count(), status {m.getStatus()}')
