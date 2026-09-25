"""sharpSAT-td (exact #SAT, winner of recent model-counting competitions) on the functional CNF."""
import os, re, subprocess, sys, time
from common import *

family, binary = sys.argv[1], sys.argv[2]
nvars, rows, implications = load_system(family_file(family))
cnf = build_cnf(nvars, rows, implications)
path = OUT / f'ncca_{family}.cnf'
cnf.write_dimacs(path)
t0 = time.time()
env = dict(os.environ, PATH=str(Path(binary).parent) + os.pathsep + os.environ['PATH'])   # sharpSAT-td runs `timeout` and flow_cutter from PATH
p = subprocess.run([binary, '-decot', '10', '-decow', '100', '-tmpdir', str(OUT), '-cs', '3500', str(path)], capture_output=True, text=True, env=env, cwd=Path(binary).parent)
seconds = time.time() - t0
m = re.search(r'^c s exact arb int (\d+)', p.stdout, re.M) or re.search(r'# solutions\s*\n(\d+)', p.stdout)
count = int(m.group(1)) if m else None
report('sharpsat-td', family, count, seconds, 1, f'CNF {cnf.next} vars, {len(cnf.clauses)} clauses; exit {p.returncode}' + ('' if m else f'; output: {p.stdout[-300:]!r} {p.stderr[-300:]!r}'))
