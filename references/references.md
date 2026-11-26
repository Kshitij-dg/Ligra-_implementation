# References and relationship to upstream Ligra

- Julian Shun, Laxman Dhulipala, and Guy E. Blelloch. *Smaller and Faster: Parallel Processing of Compressed Graphs with Ligra+*. DCC 2015, pp. 403–412. [Author-hosted paper](https://www.cs.cmu.edu/~guyb/papers/SDB15.pdf)
- Julian Shun and Guy E. Blelloch. *Ligra: A Lightweight Graph Processing Framework for Shared Memory*. PPoPP 2013, pp. 135–146. [Author’s project page](https://www.cs.cmu.edu/~jshun/ligra.html)
- Upstream Ligra source inspected at commit `8763202`. [Upstream repository](https://github.com/jshun/ligra/tree/8763202)

| Upstream source | Connection to this project |
| --- | --- |
| `apps/BFS.C`, `ligra/vertexSubset.h`, `ligra/ligra.h` | BFS repeatedly calls `edgeMap` on a `vertexSubset`. Upstream can use sparse or dense traversal and stores parents. The course project implements a sparse, outgoing frontier with atomic distance discovery and explicit levels. |
| `ligra/IO.h`, `ligra/graph.h`, `ligra/vertex.h` | Upstream readers build contiguous edge storage with vertex metadata, including separate incoming and outgoing traversal for asymmetric graphs. The course implementation stores outgoing CSR offsets and neighbors plus a reversible ID table. |
| `ligra/encoder.C`, `ligra/compressedVertex.h`, `ligra/byte.h`, `ligra/byte-pd.h` | Upstream includes source-relative first edges, gaps, decoder callbacks, and compile-time parallel decoding. The course codec uses ZigZag, a single canonical 7-bit byte format, and runtime chunk widths with separate offset tables. |

Graph loading, archive layout, codec, BFS, tests, and benchmarks were independently implemented. The native Windows GCC OpenMP compile probe stopped at the upstream POSIX dependency `sys/mman.h`. The controlled baseline for all measured comparisons is the independently implemented OpenMP CSR kernel. The empirical findings in the results belong to this project.
