# Compressed Graph Traversal — Ligra+

This university project is based on Julian Shun, Laxman Dhulipala, and Guy E. Blelloch, DCC 2015. [Smaller and Faster: Parallel Processing of Compressed Graphs with Ligra+](https://www.cs.cmu.edu/~guyb/papers/SDB15.pdf)

Use C++17 and GCC (`g++`) for the implementation, OpenMP for parallel traversal, and Python for benchmarking plots. Work module by module in deliverable order. Complete D1, D2, and D3 before pursuing optional optimizations.

## D1. Lossless adjacency-list codec

- Gap-encode adjacency lists using a simple variable-byte codec with seven payload bits per byte and one continuation bit. Implement the matching decoder.
- Preserve original vertex IDs and edge direction throughout construction, encoding, and decoding. Normalize the input once by sorting adjacency lists and removing duplicate edges and self-loops while retaining every known vertex. Store the reversible ID mapping.
- Compare every decoded adjacency list with the exact normalized CSR list, in order. Encode the first neighbor as a source-relative ZigZag gap and subsequent strictly positive gaps as unsigned variable-byte integers. Test empty lists, integer boundaries, and malformed input.

## D2. OpenMP level-synchronous BFS

- Implement BFS over two graph representations, uncompressed CSR (compressed sparse row) and gap-encoded adjacency lists. Decode the adjacency lists during traversal on the compressed graph.
- Use atomic discovery so each newly reached vertex enters the next frontier once. Finish processing the current frontier before advancing to the next distance level.
- Verify identical shortest-path distances for the same sources in both representations, including unreachable vertices. Check the full distance array against a serial BFS reference.
- Compare runs on the same directed graph and sources with matching thread counts, compiler optimization settings, and timing boundaries.

## D3. Independent chunk decoding and evaluation

- Split adjacency lists into independently decodable chunks. Store the metadata or restart values needed to decode each chunk directly. Verify that the decoded chunks reconstruct the exact original list when concatenated in order.
- Compare multiple chunk sizes under matching experimental conditions. Measure preprocessing and traversal separately, then report how many BFS runs are needed to recover the preprocessing cost when the measured traversal timings yield a break-even point.
- Account for all graph and auxiliary memory. Include CSR offsets and neighbors, compressed payload and list and chunk metadata, BFS distances and frontiers, per-thread buffers, and preprocessing scratch space. State the accounting method and distinguish stored representation size from peak working memory.

## Reproducibility

- Record actual experimental measurements and keep the raw trial data used to generate plots. Record the hardware, software and compiler versions, compiler flags, graph inputs, sources, OpenMP thread settings, chunk sizes, and run counts.
- Document how to compile with GCC and OpenMP, run correctness checks, reproduce the benchmark runs, and generate plots with Python.
