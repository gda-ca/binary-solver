"""The pure-Python reference solver (tools/reference_solver.py) against brute force on random small systems, and
against the C++ solver on the 21,020-rule family when it is built."""
from __future__ import annotations
import itertools, random, subprocess, sys, tempfile, unittest
from pathlib import Path
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
from reference_solver import Solver, parse_system, satisfies, to_hex
from catalog import CPM1, bits_to_hex

def random_system_text(rng, nvars):
    lines = []
    for _ in range(rng.randint(1, 5)):
        if rng.random() < 0.25:
            a, b = rng.sample(range(1, nvars + 1), 2); lines.append(f'x_{a} <= x_{b}')
        else:
            k = rng.randint(1, min(4, nvars)); vs = rng.sample(range(1, nvars + 1), k)
            terms = ' + '.join(f'{rng.choice([1, 1, -1, 2, -2, 3])}*x_{v}' for v in vs)
            lines.append(terms.replace('+ -', '- ').replace('1*', '') + f' = {rng.randint(-2, 3)}')
    lines.append(f'0*x_{nvars} = 0')
    return '\n'.join(lines) + '\n'

class ReferenceSolverTests(unittest.TestCase):
    def test_random_systems_against_brute_force(self):
        rng = random.Random(7)
        for _ in range(200):
            nvars = rng.randint(2, 9)
            system = parse_system(random_system_text(rng, nvars))
            brute = sorted(list(x) for x in itertools.product((0, 1), repeat=nvars) if satisfies(system, list(x)))
            found = sorted(list(x) for x in Solver(system).solutions())
            self.assertEqual(found, brute)

    @unittest.skipUnless((ROOT / 'src' / 'solve_omp_opt').exists(), 'C++ solver not built')
    def test_against_cpp_solver_on_21020_family(self):
        base = (ROOT / 'equations' / 'dedup' / 'simplified_equations.txt').read_text() + \
               (ROOT / 'equations' / 'dedup' / 'independent_a_equations.txt').read_text()
        prop = ROOT / 'equations' / 'dedup' / 'rotation_180_equations.txt'
        with tempfile.TemporaryDirectory() as td:
            path = Path(td) / 'base.txt'; path.write_text(base)
            subprocess.run([str(ROOT / 'src' / 'solve_omp_opt'), '--base-property', str(path), '--property', f'rot180={prop}',
                            '--out-file', str(Path(td) / 'out.bin'), '--report-every', '1000000000000'], check=True, capture_output=True)
            cpp = sorted(f'{mask:x} {bits_to_hex(bits)}' for mask, bits in CPM1(str(Path(td) / 'out.bin')))
        system, rot = parse_system(base), parse_system(prop.read_text())
        py = sorted(f'{int(satisfies(rot, x)):x} {to_hex(x)}' for x in Solver(system).solutions())
        self.assertEqual(len(py), 21020)
        self.assertEqual(py, cpp)

if __name__ == '__main__':
    unittest.main()
