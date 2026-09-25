"""ApproxMC (approximate model counting with (epsilon, delta) guarantees) on the functional CNF."""
import sys, time
from common import *
import pyapproxmc

family = sys.argv[1]
nvars, rows, implications = load_system(family_file(family))
cnf = build_cnf(nvars, rows, implications)
c = pyapproxmc.Counter(seed=1, epsilon=0.8, delta=0.2)
for cl in cnf.clauses:
    c.add_clause(cl)
t0 = time.time()
cells, hashes = c.count()
seconds = time.time() - t0
count = cells * 2 ** hashes
expected = FAMILIES[family][1]
report('approxmc', family, count, seconds, 1,
       f'approximate: {cells} * 2^{hashes}; ratio to exact {count / expected:.3f} (guarantee within 1.8x with probability 0.8)')
