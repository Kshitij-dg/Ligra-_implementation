# Live demonstration · 10–15 minutes

## Before the session

From the project root, build with `make -j2 all test` and run `python3 scripts/generate_graphs.py`. Open the six plots under `results/figures/` and the raw benchmark directory locally. On an HPC login node, compile the binaries there and run demonstrations through the allocated compute-node smoke job. Have a local Linux or MSYS2 terminal ready so the session does not depend on a queue.

## 0:00–2:00 · Input and normalization

```sh
cat data/demo.txt
./build/ligraplus --help
```

Point out the competing paths to 40, the duplicate outgoing edge from 10, the self-loop, and the explicit isolated vertex 99.

## 2:00–5:00 · Lossless round trip

```sh
mkdir -p demo-output
./build/ligraplus encode data/demo.txt demo-output/demo.lpg 2
./build/ligraplus validate data/demo.txt demo-output/demo.lpg
./build/ligraplus decode demo-output/demo.lpg demo-output/decoded.txt
cat demo-output/decoded.txt
```

Explain that exact equality starts with normalized CSR, which keeps original IDs and directed arcs after duplicate and loop removal.

## 5:00–8:00 · BFS correctness

```sh
./build/ligraplus bfs csr data/demo.txt 10 4 demo-output/csr.tsv
./build/ligraplus bfs compressed demo-output/demo.lpg 10 4 demo-output/compressed.tsv
diff -u demo-output/csr.tsv demo-output/compressed.tsv
cat demo-output/compressed.tsv
./build/test_bfs
```

Read off distances 0, 1, 1, 2, and −1. Explain how atomic discovery lets exactly one predecessor enqueue vertex 40.

## 8:00–11:00 · Chunk experiment

```sh
./build/test_codec
./build/ligraplus benchmark data/generated/hub-65536.txt 0 4 5 demo-output/hub.csv
head -n 3 demo-output/hub.csv
```

Describe how each chunk restarts relative to the source and can be scheduled separately. The test decodes hub chunks in reverse order. If a fresh run would overrun the time slot, show the saved hub results.

## 11:00–14:00 · Measured trade-offs

Show the representation, chunk-runtime, and amortization plots. Point to the trial medians, the saved checksums, and the recorded hardware. Explain why the chunk index can outweigh byte savings on low-degree graphs. Use the included benchmark outputs throughout, with no dependency on Sharanga during the viva.

For the quick smoke demo, run `./scripts/run_demo.sh --quick`. To also run the hub sweep, omit `--quick`.
