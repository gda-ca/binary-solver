"""Sort a CPM1 catalogue into the canonical order: increasing value of the 512-bit table read as the integer
sum_w f(w) 2^w (the 'Wolfram code' convention of the paper; the hex string of tools/catalog.py has digit-wise bit
order, see README).  Usage: sort_catalogue.py IN.bin OUT.bin"""
import sys, numpy as np
src, dst = sys.argv[1], sys.argv[2]
header = open(src, 'rb').read(32)
mask_bytes = int.from_bytes(header[16:20], 'little'); sol_bytes = int.from_bytes(header[20:24], 'little')
rec = mask_bytes + sol_bytes
a = np.fromfile(src, dtype=np.uint8, offset=32).reshape(-1, rec)
print('records', len(a), flush=True)
# numeric order of the 512-bit integer = lexicographic order of the solution bytes read from the most significant end
key = np.ascontiguousarray(a[:, mask_bytes:][:, ::-1]).view(f'S{sol_bytes}').ravel()
order = np.argsort(key, kind='stable')
dup = int((key[order][1:] == key[order][:-1]).sum())
print('duplicate keys:', dup, flush=True)
assert dup == 0
with open(dst, 'wb') as f:
    f.write(header)
    for i in range(0, len(order), 1_000_000):
        f.write(a[order[i:i+1_000_000]].tobytes())
print('written', dst)
