"""End-to-end test of the built solver against brute force on random small systems (run: pytest tests/).
Requires src/solve_omp_opt (build with ./build.sh src/solve_omp_opt); the test is skipped otherwise."""
from __future__ import annotations
import itertools, json, os, random, subprocess, sys, tempfile, unittest
from pathlib import Path
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
from catalog import CPM1
SOLVER = ROOT / 'src' / 'solve_omp_opt'

def random_system(rng, nvars, nrows):
    """rows as (kind, payload); returns the text and a Python predicate"""
    lines, preds = [], []
    for _ in range(nrows):
        kind = rng.choice(['eq', 'eq', 'imp', 'xor', 'fix'])
        if kind == 'eq':
            k = rng.randint(1, min(4, nvars)); vs = rng.sample(range(1, nvars + 1), k); cs = [rng.choice([1, 1, -1, 2]) for _ in vs]
            rhs = rng.randint(-1, 2)
            lines.append(' + '.join(f'{c}*x_{v}' if c not in (1, -1) else ('x_%d' % v if c == 1 else '-x_%d' % v) for c, v in zip(cs, vs)).replace('+ -', '- ') + f' = {rhs}')
            preds.append(lambda x, vs=vs, cs=cs, rhs=rhs: sum(c * x[v - 1] for c, v in zip(cs, vs)) == rhs)
        elif kind == 'imp':
            a, b = rng.sample(range(1, nvars + 1), 2); lines.append(f'x_{a} <= x_{b}'); preds.append(lambda x, a=a, b=b: x[a - 1] <= x[b - 1])
        elif kind == 'xor':
            a, b = rng.sample(range(1, nvars + 1), 2); lines.append(f'x_{a} != x_{b}'); preds.append(lambda x, a=a, b=b: x[a - 1] != x[b - 1])
        else:
            a = rng.randint(1, nvars); v = rng.randint(0, 1); lines.append(f'x_{a} != {1 - v}'); preds.append(lambda x, a=a, v=v: x[a - 1] == v)
    lines.append(f'x_{nvars} + 0*x_{nvars} = x_{nvars}'.replace(f'= x_{nvars}', '= 0') if False else f'0*x_{nvars} = 0')   # pins nvars
    return '\n'.join(lines) + '\n', preds

def brute(nvars, preds):
    return {bits for bits in itertools.product((0, 1), repeat=nvars) if all(p(bits) for p in preds)}

@unittest.skipUnless(SOLVER.exists(), 'solver not built')
class BruteForceTests(unittest.TestCase):
    def test_random_systems_with_classifiers(self):
        rng = random.Random(12345)
        for trial in range(25):
            nvars = rng.randint(3, 10); base_txt, base_preds = random_system(rng, nvars, rng.randint(1, 5))
            props = [random_system(rng, nvars, rng.randint(1, 3)) for _ in range(rng.randint(0, 3))]
            with tempfile.TemporaryDirectory() as td:
                td = Path(td); (td / 'base.txt').write_text(base_txt)
                args = [str(SOLVER), '--base-property', str(td / 'base.txt'), '--threads', '3', '--spawn-depth', str(rng.randint(0, 3)), '--out-file', str(td / 'out.bin')]
                for i, (txt, _) in enumerate(props): (td / f'p{i}.txt').write_text(txt); args += ['--property', f'p{i}=' + str(td / f'p{i}.txt')]
                r = subprocess.run(args, capture_output=True, text=True); self.assertEqual(r.returncode, 0, r.stderr)
                expected = brute(nvars, base_preds)
                C = CPM1(str(td / 'out.bin')); got = {}
                for mask, bits in C:
                    key = tuple(int(b) for b in bits[1:1 + nvars]); self.assertNotIn(key, got); got[key] = mask
                self.assertEqual(set(got), expected, f'trial {trial}\n{base_txt}')
                for key, mask in got.items():
                    want = sum(1 << i for i, (_, preds) in enumerate(props) if all(p(key) for p in preds))
                    self.assertEqual(mask, want, f'trial {trial} mask of {key}')
                meta = json.loads((td / 'out.json').read_text())
                self.assertEqual(meta['total_base_solutions'], len(expected))
                for i, (_, preds) in enumerate(props):
                    self.assertEqual(meta['property_counts'][i]['count'], sum(1 for k in expected if all(p(k) for p in preds)))

if __name__ == '__main__': unittest.main()
