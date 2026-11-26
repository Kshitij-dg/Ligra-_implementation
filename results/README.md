# Measurements and interpretation

The [separate native Windows results](windows-local/README.md) cover web-Google and web-BerkStan with 1, 2, 4 and 8 threads on the Intel Core i5-10300H laptop. The remainder of this page describes the historical Ubuntu CI experiment.

The source of record is [GitHub Actions run 45771740504](https://github.com/Kshitij-dg/Ligra-_implementation/actions/runs/45771740504), at source commit `0fb498889b902ab576ccd103d93b5fd697c9b037`. It passed release and AddressSanitizer/UndefinedBehaviorSanitizer tests, the quick CLI demo, and the benchmark. The same Ubuntu 24.04 runner, with four visible Xeon 6973P-C vCPUs and GCC 13.3, ran all 1-, 2- and 4-thread comparisons. These are CI measurements. Sharanga assigned zero job IDs after rejecting the CPU association.

## Files and units

- [Raw five-trial records](ci-raw/) include timings, source and reachability checks, hardware and compiler metadata, exact input hashes, synthetic generator metadata, and isolated process memory measurements.
- [Compression](compression.csv) reports vector-capacity bytes, bytes per edge, CSR/compressed ratio and percentage saving. The compressed total includes payload, vertex offsets and degrees, the original ID map and optional chunk indexes.
- [Full decode](decoding.csv) records the time to materialize all normalized neighbor ranks and output buffer bytes. [BFS](bfs.csv) records measured time, auxiliary bytes, reached vertices, and levels.
- [Granularity](granularity.csv) includes all stages, summed pipeline timings, restart overhead, memory, speedup and break-even status for every configuration.

Sizes in bytes count backing-vector capacity, and include the original ID table on both sides. The compressed archive has a fixed 48-byte header in addition to serialized arrays. The restart payload delta is the difference in byte payload from whole-list mode. The BFS auxiliary count includes both frontiers, atomic distances, returned distances, per-worker buffer storage and the optional work prefix. Combined accounting also includes both resident representations, the serial oracle distance array, the largest temporary output, and a separate preprocessing peak for edge and ID scratch arrays. Small stack objects, allocator and OpenMP runtime overhead appear only in process RSS.

Isolated memory probes run CSR and each prebuilt compressed layout in different processes. Process RSS is a lifetime high-water mark, so CSR's probe also includes text ingest, sorting, and CSR construction. Compressed's probe includes archive load and validation. For equal-scope structural memory compare the graph and BFS auxiliary byte columns. For example, four-thread random-local large uses 10,286,228 CSR bytes or 5,112,530 whole-list compressed bytes, plus 3,147,784 BFS auxiliary bytes on either path. Its isolated process peaks are 82,714,624 and 12,517,376 bytes respectively.

## Figures

| Figure | Interpretation |
| --- | --- |
| [A. Representation size](figures/A-representation-size.png) | Whole-list savings were 11.6–51.5%. The random-local graphs benefit most because each vertex has many nearby targets, so payload savings dominate per-vertex metadata. |
| [B. End-to-end BFS computation](figures/B-bfs-time.png) | Whole-list compressed BFS was slower than paired CSR for all four four-thread configurations. BFS timing includes state initialization and returning the distance array, and excludes input and preprocessing. |
| [C. Thread scaling](figures/C-thread-scalability.png) | Scaling was non-monotonic on this VM. For example, whole-list random-local large took 10.83, 13.28 and 8.68 ms at 1, 2 and 4 threads. Scheduling, contention and runner variability are plausible contributors. |
| [D. Chunk runtime](figures/D-chunk-runtime.png) | On the hub, four-thread compressed BFS dropped from 3.00 ms whole-list to 2.83 ms at 4096 and 1024 edges, while full decoding became slower. The two random-local inputs have no lists over 128 edges, so those widths introduce indexing with limited additional parallel work. |
| [E. Chunk overhead](figures/E-chunk-overhead.png) | The large random-local graph pays 2,097,168 bytes in index storage at every tested finite width. On the hub the 128-edge layout uses 1,052,688 index bytes plus 959 additional payload bytes relative to the whole-list format. |
| [F. Amortization](figures/F-amortization.png) | The plots show the smallest finite break-even for each graph where one exists, and the fastest compressed width at four threads otherwise. The two random-local whole-list runs at two threads cross after 9 and 20 queries. Hub and Epinions have no positive break-even in the measured configurations. |

The simple model compares `q × CSR_BFS` with `encode + q × compressed_BFS`. When the paired CSR median is greater than the compressed median, the break-even query count is the ceiling of encoding time divided by their difference. For the other 58 configurations, the paired medians give no positive break-even. The model excludes common preprocessing, archive I/O, and reuse effects outside the measured traversal.
