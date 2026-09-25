"""CP-SAT parameter exploration for enumeration (fairness check).  Usage: tool_cpsat_params.py FAMILY MODE"""
import sys, time
from common import *
from ortools.sat.python import cp_model

family, mode = sys.argv[1], sys.argv[2]
nvars, rows, implications = load_system(family_file(family))
m = cp_model.CpModel()
x = [m.NewBoolVar(f'x{i}') for i in range(nvars)]
for terms, rhs in rows:
    m.Add(sum(c * x[v] for c, v in terms) == rhs)
for a, b in implications:
    m.AddImplication(x[a], x[b])
solver = cp_model.CpSolver()
p = solver.parameters
p.enumerate_all_solutions = True
p.num_workers = 1
if mode == 'nolin':
    p.linearization_level = 0
elif mode == 'fixed':
    m.AddDecisionStrategy(x, cp_model.CHOOSE_FIRST, cp_model.SELECT_MIN_VALUE)
    p.search_branching = cp_model.FIXED_SEARCH
elif mode == 'fixed_nolin':
    m.AddDecisionStrategy(x, cp_model.CHOOSE_FIRST, cp_model.SELECT_MIN_VALUE)
    p.search_branching = cp_model.FIXED_SEARCH
    p.linearization_level = 0
elif mode == 'nopresolve':
    p.cp_model_presolve = False
class Count(cp_model.CpSolverSolutionCallback):
    def __init__(self):
        super().__init__(); self.n = 0
    def on_solution_callback(self):
        self.n += 1
cb = Count()
t0 = time.time()
status = solver.Solve(m, cb)
report(f'ortools-cpsat[{mode}]', family, cb.n, time.time() - t0, 1, f'status={solver.StatusName(status)}')
