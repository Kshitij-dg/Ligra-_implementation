# Compressed Graph Traversal — Ligra+

Project 13 studies how storing a directed graph as variable-byte adjacency gaps affects the space and time of parallel BFS. The implementation focuses on the sparse outgoing frontier of Ligra and the byte compression and independent decoding ideas of Ligra+. [Paper and upstream comparison](references/references.md)

## Build and verify

### Native Windows PowerShell

Run from the project directory with the existing x64 MSYS2 UCRT64 GCC. The scripts use PowerShell and ordinary native Windows executables.

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File scripts/build_windows.ps1 -Verify
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File scripts/run_demo_windows.ps1 -Threads 8
.\build-win\ligraplus.exe --help
```

The Windows build uses `-std=c++17 -O2 -fopenmp -Wall -Wextra -Wpedantic`. The build script puts the selected GCC bin directory first on its process-local PATH during compilation and links the GCC/OpenMP libraries statically so the executables run from the normal PowerShell PATH. The original linker exit 116 was reproduced by putting Git for Windows’ `libintl-8.dll` ahead of UCRT64’s DLL during a minimal link. [Native diagnosis and test logs](results/windows-local/logs/)

### Linux

Use GCC 8.5 or newer with C++17 and OpenMP, GNU Make and Bash. The Linux CI run used Ubuntu 24.04 with GCC 13.3. Sharanga's GCC 8.5 also compiled the project. Python 3.10+ generates experimental graphs, and Matplotlib generates the plots.

```sh
make -j2 all test
make -j2 sanitize
./build/ligraplus --help
./scripts/run_demo.sh --quick
```

The release build uses `-std=c++17 -O3 -g -fopenmp -Wall -Wextra -Wpedantic`. The sanitizer target uses AddressSanitizer and UndefinedBehaviorSanitizer in a separate build. [Completed release, sanitizer, demo and benchmark checks](https://github.com/Kshitij-dg/Ligra-_implementation/actions/runs/45771740504)

## Graph, codec and traversal

The directed edge-list input uses `source target` and optional `v ID` declarations. Comments begin with `#`. The loader sorts outgoing neighbors, collapses duplicate arcs, and removes self-loops. All declared vertices and all vertices seen in the raw edges remain in the graph. The sorted 64-bit original ID table maps them reversibly to 32-bit ranks. Both representations are built from the same normalized graph. [Input format and datasets](data/README.md)

- **D1.** CSR stores 64-bit offsets and 32-bit neighbor ranks. Compression writes each first neighbor as a signed gap relative to its source's rank, mapped with ZigZag. Later gaps are positive. Variable-byte integers use seven payload bits and a high continuation bit, with low-order groups first. The archive stores the ID mapping, per-vertex byte offsets and degrees, optional chunk metadata, and one contiguous payload. The versioned little-endian format validates counts, bounds, offsets, integer encodings and adjacency ordering when loaded.
- **D2.** A shared level-synchronous OpenMP kernel expands the current frontier. Workers discover a vertex with compare-and-swap from −1 to the next distance. Winners append to thread-local blocks that flush into disjoint ranges, and a team barrier completes the level. CSR scans neighbors directly. The compressed kernel decodes neighbors on demand.
- **D3.** Chunk width is a runtime parameter. Each chunk has its own byte interval and starts with the same source-relative ZigZag scheme, so workers can decode arbitrary chunks independently. With chunking enabled, the BFS kernel schedules chunks through a prefix of work for the active frontier. Whole-list mode uses a task per active vertex.

```sh
mkdir -p demo-output
./build/ligraplus encode data/demo.txt demo-output/demo.lpg 2
./build/ligraplus validate data/demo.txt demo-output/demo.lpg
./build/ligraplus decode demo-output/demo.lpg demo-output/normalized.txt
./build/ligraplus bfs csr data/demo.txt 10 4 demo-output/csr.tsv
./build/ligraplus bfs compressed demo-output/demo.lpg 10 4 demo-output/compressed.tsv
diff -u demo-output/csr.tsv demo-output/compressed.tsv
```

Chunk width `0` means whole adjacency lists. BFS takes the original source ID and emits the original vertex IDs with exact distances, including −1 for unreachable vertices. `memory` accepts the same representation, input, source and thread arguments and reports the process peak RSS alongside accounted storage.

## Reproduce the experiments

### Windows web graphs

Use Python 3.11+ and Matplotlib 3.7+ for plotting. The benchmark script acquires the official SNAP archives using Windows `curl.exe` when needed, verifies gzip integrity, records SHA-256, and chooses source IDs by exact serial BFS before timing. It runs one native benchmark process at a time and checks current memory and disk headroom.

```powershell
$Python = 'python'
if (Test-Path .\build\plot-python\python.exe) { $Python = '.\build\plot-python\python.exe' }
& $Python scripts/benchmark_windows.py --phase all
& $Python scripts/plot_windows.py --verify-input-files
```

Use `--phase inputs`, `--phase select`, or `--phase benchmark` to run a single stage. Choose an unused `--out` directory for a new run if you want to preserve the published native measurements. The published results use an Intel Core i5-10300H, four physical cores, eight logical processors, GCC 14.2.0, and 1, 2, 4 and 8 OpenMP threads. [Native measurements, input hashes, and figures](results/windows-local/README.md)

### Linux CI experiment

```sh
python3 scripts/generate_graphs.py
mkdir -p data/downloads
curl -fL https://snap.stanford.edu/data/soc-Epinions1.txt.gz -o data/downloads/soc-Epinions1.txt.gz
gzip -dk data/downloads/soc-Epinions1.txt.gz
for threads in 1 2 4; do
  ./scripts/run_benchmarks.sh "results/reproduced-raw/t$threads" "$threads" 5
done
python3 -m pip install matplotlib
python3 scripts/plot_results.py results/reproduced-raw --out results/reproduced --anchor-threads 4
```

For a single granularity sweep, run `./build/ligraplus benchmark data/generated/hub-65536.txt 0 4 5 demo-output/hub.csv 0 4096 1024 256 128`. The raw CSV records loading, normalization, CSR build, encoding, parallel full decode, BFS, pipeline totals, memory, reached vertices and levels. One warm-up and five measured trials use the same source and optimization flags. The benchmark alternates CSR and compressed execution order and validates every decoded graph and complete BFS distance array outside the timing windows. Pipeline totals sum the measured stages needed for the specified operation, including graph load.

### Measured results

The earlier Linux measurements were collected on a four-vCPU Ubuntu 24.04 GitHub Actions runner with an Intel Xeon 6973P-C and GCC 13.3. The sweep includes four graphs, three thread counts, and five widths, giving 60 configurations and 300 measured trials. The table shows four-thread whole-list medians. [Raw measurements, memory accounting, six figures, and interpretation](results/README.md)

| Graph | Vertices | Normalized edges | CSR MiB | Compressed MiB | Saving | CSR BFS | Compressed BFS |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Hub | 65,537 | 196,605 | 1.75 | 1.55 | 11.6% | 2.35 ms | 3.00 ms |
| Random-local small | 32,768 | 511,657 | 2.45 | 1.19 | 51.5% | 1.75 ms | 1.88 ms |
| Random-local large | 131,072 | 2,047,267 | 9.81 | 4.88 | 50.3% | 8.28 ms | 8.68 ms |
| SNAP Epinions | 75,879 | 508,837 | 3.10 | 2.25 | 27.5% | 2.24 ms | 2.62 ms |

The model gives finite break-even counts only for the two whole-list random-local runs at two threads, at 9 and 20 traversals respectively. Those medians were close, so repeated runs on a dedicated machine would help establish whether the crossings persist.

## Deployment and demonstration

See the [Sharanga compile and Slurm runbook](hpc/README.md), the [10–15 minute demo](presentation/demo.md), and the [nine-slide presentation](presentation/ligraplus.pptx). In the earlier Sharanga attempt, the login node compiled both tests and the CLI. Slurm rejected the CPU partition association before assigning a job ID. The two measured environments are Windows and Linux CI.

## Limits

The loader supports directed, unweighted in-memory graphs and up to 32-bit vertex ranks. `LIGRAPLUS_MAX_BYTES` defaults to 2 GiB and guards the main vector allocations. Set a budget suitable for the machine or scheduler allocation, allowing headroom for the runtime and allocator. The build implements sparse outgoing BFS with sequential preprocessing. Full decoding and traversal use OpenMP. Windows eight-thread results use simultaneous multithreading on four physical cores. The laptop and Linux CI runner have different hardware and compiler flags, and dedicated-node scaling remains unmeasured.
