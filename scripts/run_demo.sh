#!/usr/bin/env bash
set -euo pipefail
bin=${LIGRAPLUS_BIN:-./build/ligraplus}
threads=${OMP_NUM_THREADS:-4}
mkdir -p demo-output
export OMP_DYNAMIC=FALSE

echo '1. Directed example and exact lossless round trip'
"$bin" encode data/demo.txt demo-output/demo.lpg 2
"$bin" validate data/demo.txt demo-output/demo.lpg
"$bin" decode demo-output/demo.lpg demo-output/decoded.txt
cat demo-output/decoded.txt

echo '2. CSR and compressed BFS from original ID 10'
"$bin" bfs csr data/demo.txt 10 "$threads" demo-output/csr.tsv
"$bin" bfs compressed demo-output/demo.lpg 10 "$threads" demo-output/compressed.tsv
diff -u demo-output/csr.tsv demo-output/compressed.tsv
cat demo-output/csr.tsv
echo 'PASS: complete distance arrays match'
if [[ ${1:-} == --quick ]]; then exit 0; fi

echo '3. Chunk granularity on a generated high-degree hub'
if [[ ! -f data/generated/hub-65536.txt ]]; then python3 scripts/generate_graphs.py; fi
"$bin" benchmark data/generated/hub-65536.txt 0 "$threads" 5 demo-output/hub.csv
echo 'Fresh five-trial measurements are in demo-output/hub.csv.'
echo 'Precomputed tables and plots are in results/.'
