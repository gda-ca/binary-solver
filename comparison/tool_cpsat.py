"""OR-Tools CP-SAT: enumerate all solutions through a solution callback (enumeration mode is single-worker).
The LP linearization is switched off: with the default linearization_level the 21,020-rule family took 578 s,
without it 3.4 s (tool_cpsat_params.py records the exploration)."""
import sys, time
from common import *
from ortools.sat.python import cp_model

family = sys.argv[1]
nvars, rows, implications = load_system(family_file(family))
m = cp_model.CpModel()
x = [m.NewBoolVar(f'x{i}') for i in range(nvars)]
for terms, rhs in rows:
    m.Add(sum(c * x[v] for c, v in terms) == rhs)
for a, b in implications:
    m.AddImplication(x[a], x[b])

class Count(cp_model.CpSolverSolutionCallback):
    def __init__(self):
        super().__init__(); self.n = 0
    def on_solution_callback(self):
        self.n += 1

solver = cp_model.CpSolver()
solver.parameters.enumerate_all_solutions = True
solver.parameters.num_workers = 1
solver.parameters.linearization_level = 0
cb = Count()
t0 = time.time()
status = solver.Solve(m, cb)
report('ortools-cpsat', family, cb.n, time.time() - t0, 1,
       f'status={solver.StatusName(status)}, enumerate_all_solutions, linearization_level=0, Python callback')
