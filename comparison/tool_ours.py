"""binary-solver itself, count only.  Usage: tool_ours.py FAMILY THREADS."""
import re, subprocess, sys, time
from common import *

family, threads = sys.argv[1], int(sys.argv[2])
path = family_file(family)
t0 = time.time()
p = subprocess.run([str(ROOT / 'src' / 'solve_omp_opt'), '--base-property', str(path), '--count-only', '--threads', str(threads), '--report-every', '1000000000000'], capture_output=True, text=True)
seconds = time.time() - t0
m = re.search(r'Total base-property solutions: (\d+)', p.stdout)
report('binary-solver', family, int(m.group(1)) if m else None, seconds, threads, 'count only (wall time of the whole process)')
