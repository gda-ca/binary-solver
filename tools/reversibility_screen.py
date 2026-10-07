#!/usr/bin/env python3
"""Reproduce the small-torus reversibility screening of the enumeration paper.

For a projection class of number-conserving Moore rules (horizontal and vertical projection prescribed), the
solver produces the class; then every rule is tested for injectivity of its global map on the tori 2x3 and 3x2,
the survivors on 3x3, the survivors on 2x4 and 4x2, and the reduction sequence is printed together with the
survivors' tables (paper convention: the 512-bit table as a hexadecimal integer, most significant digit first).
Testing both orientations of a rectangular torus is what "discarding the whole symmetry class of a failing rule"
amounts to, since a quarter turn maps the 2x3 torus to the 3x2 torus.

The test is full injectivity: every configuration of the torus is mapped, and the images are required to be
pairwise distinct.  The orbit-based test of the paper gives the same survivors.

Usage:  reversibility_screen.py [--solver src/solve_omp_opt] [--classes Id,Id Sl,Id ...]
Needs numpy and the built solver; the (Id,Id) class is 40.8M rules (2.6 GB on disk, a few minutes).
"""
from __future__ import annotations
import argparse, itertools, subprocess, sys, tempfile
from pathlib import Path
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
BASE = ROOT / 'equations' / 'dedup' / 'simplified_equations.txt'

def code(win):   # win[row][col], row 0 = north; q8 (north-west) is the most significant bit
    q = [win[0][0], win[0][1], win[0][2], win[1][0], win[1][1], win[1][2], win[2][0], win[2][1], win[2][2]]
    return sum(b << (8 - i) for i, b in enumerate(q))

TRAFFIC_RIGHT = {(1,1,1):1,(1,1,0):0,(1,0,1):1,(1,0,0):1,(0,1,1):1,(0,1,0):0,(0,0,1):0,(0,0,0):0}   # ECA 184
ECA = {'Id': lambda a, b, c: b, 'Sl': lambda a, b, c: c, 'Sr': lambda a, b, c: a,
       'Tr': lambda a, b, c: TRAFFIC_RIGHT[(a, b, c)],
       'Tl': lambda a, b, c: TRAFFIC_RIGHT[(c, b, a)]}                                              # ECA 226, its mirror

def projection_equations(axis, name):
    """f_H(a,b,c) = g(a,b,c) (rows constant) or f_V = g (columns constant), as one-variable equations x_w = value."""
    lines = []
    for a, b, c in itertools.product((0, 1), repeat=3):
        win = [[a, b, c]] * 3 if axis == 'H' else [[a] * 3, [b] * 3, [c] * 3]
        w = code(win)
        if w not in (0, 511):
            lines.append(f'x_{w} = {ECA[name](a, b, c)}')
    return '\n'.join(lines) + '\n'

def torus_windows(n, m):
    cells = [(i, j) for i in range(n) for j in range(m)]
    W = []
    for bits in itertools.product((0, 1), repeat=n * m):
        cfg = [[bits[i * m + j] for j in range(m)] for i in range(n)]
        W.append([code([[cfg[(i + di) % n][(j + dj) % m] for dj in (-1, 0, 1)] for di in (-1, 0, 1)]) for i, j in cells])
    return np.array(W)

def injective(tables, W):
    """tables: [N, 512] uint8 (column w = f(w)); W: [configs, cells] window codes.  True where the map is injective."""
    keys = np.zeros((len(tables), len(W)), dtype=np.int64)
    for c in range(W.shape[1]):
        keys += tables[:, W[:, c]].astype(np.int64) << c
    keys.sort(axis=1)
    return ~(np.diff(keys, axis=1) == 0).any(axis=1)

def load_tables(cpm1_path, rows=None):
    raw = np.fromfile(cpm1_path, dtype=np.uint8, offset=32).reshape(-1, 64)
    if rows is not None:
        raw = raw[rows]
    bits = np.unpackbits(raw, axis=1, bitorder='little')[:, :510]           # bit v = f(v+1)
    return np.concatenate([np.zeros((len(bits), 1), np.uint8), bits, np.ones((len(bits), 1), np.uint8)], axis=1)

def hex_table(table):
    return format(sum(int(b) << w for w, b in enumerate(table)), '0128X')

def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--solver', default=str(ROOT / 'src' / 'solve_omp_opt'))
    ap.add_argument('--classes', nargs='+', default=['Id,Id', 'Sl,Id'], help='horizontal,vertical projection')
    args = ap.parse_args()
    W = {t: torus_windows(*t) for t in ((2, 3), (3, 2), (3, 3), (2, 4), (4, 2))}
    with tempfile.TemporaryDirectory() as td:
        for cls in args.classes:
            h, v = cls.split(',')
            system = Path(td) / f'class_{h}_{v}.txt'
            system.write_text(BASE.read_text() + projection_equations('H', h) + projection_equations('V', v))
            out = Path(td) / f'class_{h}_{v}.bin'
            subprocess.run([args.solver, '--base-property', str(system), '--out-file', str(out), '--report-every', '1000000000000'],
                           check=True, capture_output=True)
            nrec = (out.stat().st_size - 32) // 64
            survivors = []
            for c0 in range(0, nrec, 250000):
                idx = np.arange(c0, min(c0 + 250000, nrec))
                t = load_tables(out, idx)
                ok = injective(t, W[(2, 3)]) & injective(t, W[(3, 2)])
                survivors.append(idx[ok])
            s1 = np.concatenate(survivors)
            t1 = load_tables(out, s1); s2 = s1[injective(t1, W[(3, 3)])]
            t2 = load_tables(out, s2); s3 = s2[injective(t2, W[(2, 4)]) & injective(t2, W[(4, 2)])]
            print(f'class ({h},{v}): {nrec} --2x3,3x2--> {len(s1)} --3x3--> {len(s2)} --2x4,4x2--> {len(s3)}')
            for i in s2:
                t = load_tables(out, np.array([i]))[0]
                print('   3x3 survivor', hex_table(t), '(injective on 2x4 and 4x2)' if i in set(s3.tolist()) else '')
    return 0

if __name__ == '__main__':
    sys.exit(main())
