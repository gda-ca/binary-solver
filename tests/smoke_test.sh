#!/bin/sh
# End-to-end smoke test (a few seconds): build the solver, enumerate the number-conserving rules that do not depend on the
# north-west cell (21,020 rules), classify them against two properties, decode the output.
set -e
cd "$(dirname "$0")/.."
./build.sh src/solve_omp_opt > /dev/null
mkdir -p out
cat equations/dedup/simplified_equations.txt equations/dedup/independent_a_equations.txt > out/ncca_independent_a.txt
src/solve_omp_opt --base-property out/ncca_independent_a.txt \
    --property rot180=equations/dedup/rotation_180_equations.txt \
    --property bw=equations/dedup/black_white_symmetric_equations.txt \
    --out-file out/ncca_independent_a.bin | tail -3
python3 - <<'PY'
import json, sys; sys.path.insert(0, 'tools'); from catalog import CPM1
C = CPM1('out/ncca_independent_a.bin'); m = json.load(open('out/ncca_independent_a.json'))
assert len(C) == 21020, len(C)
counts = {n: 0 for _, n in C.properties}
for mask, bits in C:
    for n in C.names(mask): counts[n] += 1
print('records', len(C), 'property counts', counts)
assert counts == {p['name']: p['count'] for p in m['property_counts']}
print('smoke test OK')
PY
