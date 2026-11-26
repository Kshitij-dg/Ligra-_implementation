# Native Windows large-graph experiment

The benchmark ran on 26 November 2026 on the Intel Core i5-10300H laptop with **four physical cores**, **eight logical processors**, Windows 11 25H2, and GCC 14.2.0 with OpenMP. Eight OpenMP threads use simultaneous multithreading. The executable was built with `-std=c++17 -O2 -fopenmp -Wall -Wextra -Wpedantic` and static GCC/OpenMP runtime libraries. [Environment and executable checksum](logs/environment.json)

## Inputs and sources

| Graph | Raw vertices | Raw arcs | Normalized vertices | Normalized arcs |
| --- | ---: | ---: | ---: | ---: |
| web-Google | 875,713 | 5,105,039 | 875,713 | 5,105,039 |
| web-BerkStan | 685,230 | 7,600,595 | 685,230 | 7,600,595 |

Both official SNAP inputs passed gzip validation. The raw vertex count is the number of distinct endpoint IDs, and sorting, duplicate removal and self-loop removal left both graph sizes unchanged. The manifest files include SHA-256 for each gzip archive and its expanded text. [web-Google manifest](raw/web-Google-input.json) · [web-BerkStan manifest](raw/web-BerkStan-input.json)

The candidates were the four largest outgoing adjacency lists and 17 evenly spaced vertex ranks. Serial BFS measured each candidate before timing. The primary source maximized the reached count, breaking ties by original ID. The secondary source had the largest reach at or below 85% of the primary's reach, with a minimum of one-thousandth of the graph by integer division.

| Graph | Source | Role | Reached | Graph reached | BFS levels |
| --- | ---: | --- | ---: | ---: | ---: |
| web-Google | 860237 | Primary | 600,496 | 68.5722% | 34 |
| web-Google | 115320 | Secondary | 1,199 | 0.1369% | 10 |
| web-BerkStan | 292640 | Primary | 490,063 | 71.5180% | 577 |
| web-BerkStan | 556749 | Secondary | 12,380 | 1.8067% | 21 |

[All candidate measurements](raw/) · [Selected sources CSV](summaries/selected-sources.csv)

## Timing and memory

The sweep uses four thread counts and five widths, with one warm-up and five timed trials per source, thread count and width. It alternates CSR and compressed run order and uses a monotonic high-resolution clock. The C++ harness validates the exact decoded adjacency and every returned distance against serial BFS outside the timing windows. It fails when the actual OpenMP team differs from the requested count. Each native benchmark invocation measures loading, normalization and CSR construction once, then records encoding, full decoding and BFS for each trial. Pipeline columns sum the measured stages in the specified path.

Representation size includes backing arrays for CSR offsets and neighbors or compressed payload and metadata. Both sides include the reversible original-ID mapping. Compressed files also carry a 48-byte serialization header. Traversal workspace includes state, both frontiers, and worker buffers, plus the chunk work index where applicable. The raw rows also record preprocessing scratch, decode outputs and the combined peak process working set. Separate process probes for the primary source at four threads report the peak for CSR and each compressed layout. A peak includes the process's input setup and runtime overhead. The CSR probe starts from text, and each compressed probe starts from a prebuilt archive.

The runner performed one large experiment process at a time. It kept the 2 GiB allocation guard and recorded the available physical memory and disk before each experiment. Windows affinity was left to the OS scheduler. The laptop can experience background load, frequency changes, and thermal variation. No thermal readings were recorded, so the results do not establish whether throttling occurred. The Windows and Ubuntu CI measurements use different hardware and compiler flags. [Resource checks](logs/resource-preflight.txt) · [Independent CSV audit](logs/csv-audit.txt) · [Full median table](summaries/all-configurations.csv)

## Measured results

Whole lists saved 7.59% on web-Google and 41.71% on web-BerkStan. Chunking added roughly 12.9 MB and 10.9 MB of chunk index metadata respectively. At the tested chunk widths, web-Google grew about 29.94% over CSR, while web-BerkStan still saved about 15.3%. The original ID table is included in every size below.

| Graph | CSR | Whole list | CSR bytes per edge | Whole-list bytes per edge | Isolated 4-thread peak working set, CSR / whole |
| --- | ---: | ---: | ---: | ---: | ---: |
| web-Google | 32.84 MiB | 30.34 MiB | 6.745 | 6.233 | 194.5 / 55.4 MiB |
| web-BerkStan | 39.45 MiB | 22.99 MiB | 5.442 | 3.172 | 277.3 / 43.7 MiB |

The table below gives CSR / compressed medians in milliseconds for whole lists. Each cell uses the paired CSR measurements from that specific configuration.

| Graph and original source | 1 thread | 2 threads | 4 threads | 8 threads |
| --- | ---: | ---: | ---: | ---: |
| web-Google 860237 | 173.97 / 220.10 | 168.82 / 179.09 | 265.62 / 250.81 | 275.53 / 274.35 |
| web-Google 115320 | 5.43 / 5.66 | 5.69 / 5.72 | 6.59 / 6.99 | 7.80 / 7.46 |
| web-BerkStan 292640 | 78.76 / 114.17 | 103.98 / 119.81 | 161.76 / 157.71 | 267.46 / 270.45 |
| web-BerkStan 556749 | 4.93 / 5.23 | 6.56 / 6.86 | 7.07 / 7.61 | 9.20 / 9.98 |

At four threads, the Google primary source's fastest compressed median was 200.81 ms with 256-edge chunks, versus 228.54 ms for the paired CSR. BerkStan's primary source favored whole-list compression over every chunked layout. Its whole-list BFS took 157.71 ms, and chunked BFS took 204.07–207.42 ms. Full decoding at four threads took 26.98 ms whole-list and 29.72–29.97 ms chunked for Google, and 27.37 ms whole-list and 28.60–29.91 ms chunked for BerkStan. The whole-list BFS workspace was 20.05 MiB for Google and 15.69 MiB for BerkStan at four threads. Each chunked layout added the frontier work prefix, increasing those amounts to 26.73 MiB and 20.91 MiB.

The compressed median was faster in **11 of 80** comparisons. The model computes `ceil(encode_ms / (csr_bfs_ms - compressed_bfs_ms))` from each configuration's paired medians. The smallest estimate was **2 traversals** for Google source 860237, at four threads with 4096-edge chunks and at eight threads with 256-edge chunks. BerkStan's sole positive estimate was **13 traversals** for source 292640 at four threads with whole lists. The other 69 comparisons have no finite positive break-even under this model. Encoding, full decode, and pipeline medians for every configuration are in the [audited CSV](summaries/all-configurations.csv).

### Timing sensitivity

The original whole-list four-thread trials for the primary sources included isolated high values. Google CSR ranged from 232.82 to 626.49 ms, and BerkStan compressed BFS ranged from 152.85 to 528.37 ms. Separate five-trial repeats at the same sources and thread count gave CSR / compressed medians of **219.13 / 220.39 ms** for Google and **132.83 / 153.10 ms** for BerkStan. Both repeats reversed the small compressed advantages in the original whole-list medians and yielded no finite break-even for those cases. All original trials remain in the sweep. [Google repeat](logs/web-Google-4t-whole-repeat.csv) · [BerkStan repeat](logs/web-BerkStan-4t-whole-repeat.csv)

## Figures

| Figure | Interpretation |
| --- | --- |
| [A. Compression ratio](figures/A-compression-ratio.png) | Whole lists gave ratios of 1.08× and 1.72× for Google and BerkStan. All four Google chunk formats used more storage than CSR. |
| [B. BFS time](figures/B-csr-versus-compressed.png) | The CSR and whole-list compressed bars are paired by graph, source, and thread count. Small compressed advantages at four threads need to be read alongside trial variability. |
| [C. Thread scaling](figures/C-thread-scalability.png) | Google primary CSR and whole-list compressed BFS had their lowest measured medians at two threads. Both BerkStan primary whole-list paths had their lowest medians at one thread. Eight threads share four physical cores. |
| [D. Chunk runtime](figures/D-chunk-runtime.png) | The Google primary source benefited from chunking at four threads. BerkStan's four-thread chunked medians were all slower than its whole-list median. Full decode was slower with finite chunks on both inputs at four threads. |
| [E. Chunk memory](figures/E-chunk-memory.png) | The extra chunk index accounts for most of the added bytes. The finest width increased restart payload by 81 bytes on Google and 982 bytes on BerkStan. |
| [F. Bytes per edge](figures/F-bytes-per-edge.png) | BerkStan's smaller payload reduced the total from 5.442 to 3.172 bytes per edge in whole-list mode. The total includes vertex metadata and original IDs. |
| [G. Encoding and amortization](figures/G-encoding-and-amortization.png) | The first row shows encoding medians at four threads for the primary sources. The second row illustrates the smallest finite break-even for each dataset under the paired timing model. |
| [H. Reachability](figures/H-reachability.png) | The low-reachability sources finished much sooner. BFS still pays to initialize and return a distance for every vertex, including the unreachable ones. |
