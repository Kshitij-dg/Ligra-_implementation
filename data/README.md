# Graph inputs

The loader accepts plain text with one directed `source target` pair per line and optional `v ID` lines for vertices, including isolated vertices. IDs are unsigned 64-bit decimal integers. A `#` starts a comment. The decoder emits the same format with all original IDs declared. The benchmark never symmetrizes input.

## Deterministic inputs

Run `python3 scripts/generate_graphs.py` from the project root. It writes a path, a star, disconnected and edgeless examples, a high-degree hub, and two random-local graphs. Generation uses seed 13015. The generated manifest records counts, source ID and SHA-256 for each file. The random-local graphs have the same raw out-degree and a fourfold difference in vertex count. Duplicate edges arising from sampling are normalized consistently.

## Public datasets

| Dataset | SNAP format | Published vertices | Published edges |
| --- | --- | ---: | ---: |
| [soc-Epinions1](https://snap.stanford.edu/data/soc-Epinions1.html) | Directed, unweighted edge list | 75,879 | 508,837 |
| [web-Google](https://snap.stanford.edu/data/web-Google.html) | Directed, unweighted edge list | 875,713 | 5,105,039 |
| [web-BerkStan](https://snap.stanford.edu/data/web-BerkStan.html) | Directed, unweighted edge list | 685,230 | 7,600,595 |
| [Email-Enron](https://snap.stanford.edu/data/email-Enron.html) | Undirected email network, plain-text edge list | 36,692 | 183,831 |

To reproduce the public-data run, download Epinions with the commands below. Optional inputs can be downloaded from their dataset pages. Save the compressed files under `data/downloads/` as `web-Google.txt.gz` or `Email-Enron.txt.gz` and decompress them before benchmarking. For Enron, the CLI interprets each supplied pair as an arc. To study an undirected graph, explicitly emit both orientations and record that transformation.

```sh
mkdir -p data/downloads
curl -fL https://snap.stanford.edu/data/soc-Epinions1.txt.gz -o data/downloads/soc-Epinions1.txt.gz
gzip -dk data/downloads/soc-Epinions1.txt.gz
sha256sum data/downloads/soc-Epinions1.txt.gz data/downloads/soc-Epinions1.txt
```

Benchmark runs record SHA-256 and raw and normalized graph counts in their output. The loader retains every input vertex, sorts outgoing neighbors, removes self-loops, and collapses duplicate directed pairs. Original IDs without a declaration or incident edge cannot be recovered from an edge-list file.

On Windows, run `python scripts/benchmark_windows.py --phase inputs` to download or verify [web-Google](https://snap.stanford.edu/data/web-Google.txt.gz) and [web-BerkStan](https://snap.stanford.edu/data/web-BerkStan.txt.gz). It checks gzip integrity during extraction and records both archive and expanded SHA-256 hashes. Raw edge-list counts matched SNAP. Normalization retained 875,713 vertices and 5,105,039 directed edges for web-Google, and 685,230 vertices and 7,600,595 directed edges for web-BerkStan. No duplicate pair or self-loop was removed from these two downloaded releases. [Input manifests and source candidates](../results/windows-local/raw/)

## Optional sharing through Google Drive

Check the dataset's terms before redistributing it. In Google Drive, upload the compressed files and a manifest with their official source URLs and SHA-256 values. Open **Share**, set general access to **Anyone with the link** and permission to **Viewer**, then verify the link in a signed-out window. Record the verified link alongside the official source. The reproducibility instructions use the original SNAP download.
