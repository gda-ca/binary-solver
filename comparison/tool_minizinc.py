"""MiniZinc model, flattened once (Chuffed is registered with MiniZinc through MZN_SOLVER_PATH, see run_all.py), solved by a FlatZinc solver in all-solutions mode; the solver's separators are
counted so that no solution text is generated.  Usage: tool_minizinc.py FAMILY SOLVER THREADS [SEARCH]."""
import os, subprocess, sys, time, shutil
from common import *

family, solver_name, threads = sys.argv[1], sys.argv[2], int(sys.argv[3])
search = sys.argv[4] if len(sys.argv) > 4 else 'input_order'
nvars, rows, implications = load_system(family_file(family))
mzn = OUT / f'ncca_{family}.mzn'
lines = [f'array[1..{nvars}] of var 0..1: x;']
for terms, rhs in rows:
    lines.append('constraint ' + ' + '.join(f'({c})*x[{v + 1}]' for c, v in terms) + f' = {rhs};')
for a, b in implications:
    lines.append(f'constraint x[{a + 1}] <= x[{b + 1}];')
lines.append(f'solve :: int_search(x, {search}, indomain_min, complete) satisfy;')
# Chuffed distinguishes solutions by their output variables (with none it stops after one), so it must print x
lines.append('output [show(x)];' if solver_name == 'chuffed' else 'output [];')
mzn.write_text('\n'.join(lines) + '\n')
fzn = OUT / f'ncca_{family}_{solver_name}.fzn'
t0 = time.time()
subprocess.run(['minizinc', '-c', '--solver', solver_name, str(mzn), '--fzn', str(fzn), '--ozn', str(OUT / f'ncca_{family}_{solver_name}.ozn')], check=True)
flatten = time.time() - t0
HERE = Path(__file__).resolve().parent
exe = {'gecode': ['fzn-gecode', '-p', str(threads)], 'chuffed': [str(HERE / 'bin' / 'fzn-chuffed')]}[solver_name]
t0 = time.time()
p1 = subprocess.Popen(exe + ['-a', str(fzn)], stdout=subprocess.PIPE)
p2 = subprocess.run(['grep', '-c', '^----------'], stdin=p1.stdout, capture_output=True, text=True)
p1.wait()
seconds = time.time() - t0
count = int(p2.stdout.strip() or 0)
report(f'minizinc-{solver_name}', family, count, seconds, threads if solver_name == 'gecode' else 1,
       f'flattening {flatten:.1f} s not included; search {search}; fzn solver exit {p1.returncode}')
