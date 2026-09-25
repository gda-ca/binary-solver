"""Run every tool on the ladder of families with a time cap per run; append JSON lines to results/results.jsonl.
Usage: run_all.py [--cap-minutes M1,M2,M3,M4] [--only tool,...] [--stop-at 'YYYY-MM-DD HH:MM']
A tool that times out on a family is not run on the larger families."""
import argparse, datetime, json, os, subprocess, sys, time
from pathlib import Path
from common import FAMILIES, ROOT

HERE = Path(__file__).resolve().parent
PY = sys.executable
TOOLS = {   # name -> command (family is appended as the first argument after the script)
    'binary-solver-1':   [PY, 'tool_ours.py', '{family}', '1'],
    'binary-solver-12':  [PY, 'tool_ours.py', '{family}', '12'],
    'ortools-cpsat':     [PY, 'tool_cpsat.py', '{family}'],
    'minizinc-gecode-1': [PY, 'tool_minizinc.py', '{family}', 'gecode', '1'],
    'minizinc-gecode-12':[PY, 'tool_minizinc.py', '{family}', 'gecode', '12'],
    'minizinc-chuffed':  [PY, 'tool_minizinc.py', '{family}', 'chuffed', '1'],
    'scip-count':        [PY, 'tool_scip.py', '{family}'],
    'sharpsat-td':       [PY, 'tool_sharpsat.py', '{family}', str(HERE / 'bin' / 'sharpSAT')],
    'approxmc':          [PY, 'tool_approxmc.py', '{family}'],
    'pysat-cadical':     [PY, 'tool_pysat.py', '{family}'],
    'z3':                [PY, 'tool_z3.py', '{family}'],
}

ap = argparse.ArgumentParser()
ap.add_argument('--cap-minutes', default='10,30,60,120')
ap.add_argument('--only', default='')
ap.add_argument('--families', default=','.join(FAMILIES))
ap.add_argument('--stop-at', default='')
args = ap.parse_args()
caps = [float(c) * 60 for c in args.cap_minutes.split(',')]
tools = [t for t in args.only.split(',') if t] or list(TOOLS)
families = args.families.split(',')
stop_at = datetime.datetime.fromisoformat(args.stop_at) if args.stop_at else None
results = HERE / 'results' / 'results.jsonl'
results.parent.mkdir(exist_ok=True)

for tool in tools:
    for family, cap in zip(families, caps):
        if stop_at and datetime.datetime.now() + datetime.timedelta(seconds=cap) > stop_at:
            print(f'[{tool} {family}] skipped: would pass the stop time', flush=True); break
        cmd = [c.format(family=family) for c in TOOLS[tool]]
        print(f'[{datetime.datetime.now():%H:%M:%S}] {tool} on {family} (cap {cap / 60:.0f} min)', flush=True)
        t0 = time.time()
        try:
            env = dict(os.environ, MZN_SOLVER_PATH=str(HERE / 'bin'))   # chuffed.msc lives next to the fzn-chuffed binary
            p = subprocess.run(cmd, cwd=HERE, capture_output=True, text=True, timeout=cap, env=env)
            line = [l for l in p.stdout.splitlines() if l.startswith('{')]
            rec = json.loads(line[-1]) if line else {'tool': tool, 'family': family, 'count': None, 'seconds': time.time() - t0, 'note': f'no result; exit {p.returncode}; {p.stderr[-500:]!r}'}
        except subprocess.TimeoutExpired:
            rec = {'tool': tool, 'family': family, 'count': None, 'expected': FAMILIES[family][1], 'correct': None, 'seconds': cap, 'note': f'timed out after {cap / 60:.0f} min'}
        rec['runner'] = tool
        rec['when'] = datetime.datetime.now().isoformat(timespec='seconds')
        with open(results, 'a') as f:
            f.write(json.dumps(rec) + '\n')
        print('   ', json.dumps(rec), flush=True)
        if rec.get('count') is None:
            break
