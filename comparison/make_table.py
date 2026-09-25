"""Render results/results.jsonl (and any extra JSONL files given) as a Markdown table: one row per tool
configuration, one column per family; cells give the time and mark wrong or approximate counts."""
import json, sys
from pathlib import Path
from common import FAMILIES

files = [Path(a) for a in sys.argv[1:]] or [Path(__file__).resolve().parent / 'results' / 'results.jsonl']
records = [json.loads(l) for f in files for l in f.read_text().splitlines() if l.strip()]
order = ['binary-solver-12', 'binary-solver-1', 'minizinc-gecode-12', 'minizinc-gecode-1', 'minizinc-chuffed',
         'ortools-cpsat', 'scip-count', 'sharpsat-td', 'approxmc', 'pysat-cadical', 'z3']
labels = {'binary-solver-12': 'binary-solver, 12 threads', 'binary-solver-1': 'binary-solver, 1 thread',
          'minizinc-gecode-12': 'MiniZinc + Gecode, 12 threads', 'minizinc-gecode-1': 'MiniZinc + Gecode, 1 thread',
          'minizinc-chuffed': 'MiniZinc + Chuffed', 'ortools-cpsat': 'OR-Tools CP-SAT (enumeration)',
          'scip-count': 'SCIP `count`', 'sharpsat-td': 'sharpSAT-td (exact #SAT)', 'approxmc': 'ApproxMC (approximate #SAT)',
          'pysat-cadical': 'CaDiCaL via PySAT, blocking clauses', 'z3': 'Z3, blocking clauses'}
by = {}
for r in records:
    by[(r['runner'], r['family'])] = r

def fmt(s):
    return f'{s:.2f} s' if s < 10 else (f'{s:.1f} s' if s < 100 else f'{s / 60:.1f} min')

def cell(r):
    if r is None:
        return '—'
    if r.get('count') is None:
        return 'timed out' if 'timed out' in r.get('note', '') else 'failed'
    if r.get('correct'):
        return fmt(r['seconds'])
    if r['runner'] == 'approxmc':
        return f"{fmt(r['seconds'])} (≈ {r['count']:,}, {r['count'] / r['expected']:.2f}×)"
    return f"**wrong count {r['count']:,}** ({fmt(r['seconds'])})"

fams = list(FAMILIES)
print('| tool | ' + ' | '.join(f"{f} ({FAMILIES[f][1]:,})" for f in fams) + ' |')
print('|---|' + '---|' * len(fams))
for t in order:
    if any((t, f) in by for f in fams):
        print(f'| {labels[t]} | ' + ' | '.join(cell(by.get((t, f))) for f in fams) + ' |')
