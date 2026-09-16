#!/usr/bin/env python3
"""Readers for the solver outputs (standalone, numpy only).

Two binary layouts exist:

* CPM1 (solve_omp_opt --out-file): header ``CPM1`` + 28 bytes (version, nvars, nprops, mask_bytes, solution_bytes,
  total_records; little-endian <IIIIIQ>), then one record per solution: ``mask_bytes`` bytes of property mask
  (little-endian, bit i = property i holds) followed by ``solution_bytes`` bytes holding the variables x_1..x_nvars as a
  little-endian bit string (bit w-1 = x_w).  A JSON side file (same stem) describes the properties and the counts.
* legacy plain shards (an earlier solver version; the layout of the published catalogue): files worker_<t>.bin, one thread
  each, no header, 64 bytes per solution (the 510 variables x_1..x_510 packed the same way).  The catalogue index of a rule is its position in the concatenation of the
  shards in glob (alphabetical) order.

For the number-conserving family the variables are the truth-table entries x_w = f(window w), w = 1..510, with the two
eliminated boundary entries f(0) = 0 and f(511) = 1 (window index 256 NW + 128 N + 64 NE + 32 W + 16 C + 8 E + 4 SW + 2 S + SE).
"""
from __future__ import annotations
import glob, json, os, struct, hashlib
from typing import Iterator
import numpy as np

def bits_to_hex(bits) -> str:
    """512 truth-table bits -> 128 hex digits, f(4j+k) = bit k of digit j (the convention of the NCCA papers)"""
    seq = [int(v) for v in bits]; assert len(seq) == 512
    return ''.join(format(seq[i] | seq[i + 1] << 1 | seq[i + 2] << 2 | seq[i + 3] << 3, 'x') for i in range(0, 512, 4))

def hex_to_bits(h: str) -> list[int]:
    assert len(h) == 128
    return [(int(c, 16) >> k) & 1 for c in h.lower() for k in range(4)]

def stable_id(lut_hex: str) -> str:
    """content hash of a rule (sha256 of the lower-case hex table)"""
    return hashlib.sha256(lut_hex.lower().encode('ascii')).hexdigest()

def record_to_bits(rec: bytes, nvars: int = 510) -> np.ndarray:
    """solution record -> full 512-entry truth table (f(0)=0 and f(511)=1 restored)"""
    b = np.unpackbits(np.frombuffer(rec, dtype=np.uint8), bitorder='little')[:nvars].astype(np.uint8)
    return np.concatenate(([0], b, [1])).astype(np.uint8)

def bits_to_record(bits, nvars: int = 510) -> bytes:
    """inverse of record_to_bits"""
    b = np.asarray(bits, dtype=np.uint8)[1:1 + nvars]
    return np.packbits(b, bitorder='little').tobytes()

class CPM1:
    """one CPM1 file: iterate (mask, truth table) or index by position"""
    def __init__(self, path: str):
        self.path = path
        with open(path, 'rb') as fh:
            magic = fh.read(4); assert magic == b'CPM1', magic
            self.version, self.nvars, self.nprops, self.mask_bytes, self.solution_bytes, self.total = struct.unpack('<IIIIIQ', fh.read(28))
        self.record_bytes = self.mask_bytes + self.solution_bytes
        meta = os.path.splitext(path)[0] + '.json'
        self.meta = json.load(open(meta)) if os.path.exists(meta) else None
        self.properties = [(p['bit'], p['name']) for p in (self.meta or {}).get('additional_properties', [])]
    def __len__(self): return self.total
    def __getitem__(self, i: int) -> tuple[int, np.ndarray]:
        with open(self.path, 'rb') as fh:
            fh.seek(32 + i * self.record_bytes); rec = fh.read(self.record_bytes)
        mask = int.from_bytes(rec[:self.mask_bytes], 'little') if self.mask_bytes else 0
        return mask, record_to_bits(rec[self.mask_bytes:], self.nvars)
    def __iter__(self) -> Iterator[tuple[int, np.ndarray]]:
        with open(self.path, 'rb') as fh:
            fh.seek(32)
            while True:
                rec = fh.read(self.record_bytes)
                if len(rec) < self.record_bytes: return
                mask = int.from_bytes(rec[:self.mask_bytes], 'little') if self.mask_bytes else 0
                yield mask, record_to_bits(rec[self.mask_bytes:], self.nvars)
    def names(self, mask: int) -> list[str]: return [n for b, n in self.properties if mask >> b & 1]

class Shards:
    """legacy plain shards worker_*.bin (64 bytes per rule); catalogue index = position in glob order"""
    def __init__(self, directory: str, nvars: int = 510):
        self.files = sorted(glob.glob(os.path.join(directory, 'worker_*.bin'))); assert self.files, directory
        self.nvars = nvars; self.rec = ((nvars + 63) // 64) * 8
        self.sizes = [os.path.getsize(f) // self.rec for f in self.files]; self.cum = np.cumsum([0] + self.sizes)
    def __len__(self): return int(self.cum[-1])
    def __getitem__(self, i: int) -> np.ndarray:
        k = int(np.searchsorted(self.cum, i, side='right') - 1); off = (i - int(self.cum[k])) * self.rec
        with open(self.files[k], 'rb') as fh: fh.seek(off); return record_to_bits(fh.read(self.rec), self.nvars)
    def __iter__(self):
        for f in self.files:
            with open(f, 'rb') as fh:
                while True:
                    rec = fh.read(self.rec)
                    if len(rec) < self.rec: break
                    yield record_to_bits(rec, self.nvars)
    def find(self, lut_hex: str) -> int:
        """catalogue index of a rule given its hex table (linear scan)"""
        target = bits_to_record(hex_to_bits(lut_hex), self.nvars); base = 0
        for f in self.files:
            data = open(f, 'rb').read(); pos = data.find(target)
            while pos != -1 and pos % self.rec: pos = data.find(target, pos + 1)
            if pos != -1: return base + pos // self.rec
            base += len(data) // self.rec
        return -1

if __name__ == '__main__':
    import sys
    p = sys.argv[1]
    if os.path.isdir(p):
        S = Shards(p); print(f'{len(S)} rules in {len(S.files)} shards'); print('rule 0:', bits_to_hex(S[0]))
    else:
        C = CPM1(p); print(f'{len(C)} rules, {C.nprops} properties: {[n for _, n in C.properties]}')
        for i, (m, bits) in zip(range(3), C): print(i, f'mask 0x{m:x}', C.names(m), bits_to_hex(bits))
