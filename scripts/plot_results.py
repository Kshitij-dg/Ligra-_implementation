"""Summarize benchmark trials and make six Matplotlib figures."""
import argparse
from collections import defaultdict
import csv
import math
from pathlib import Path
from statistics import median


CHUNKS = (0, 4096, 1024, 256, 128)
COLORS = ("#18354a", "#006d77", "#be542d", "#755389", "#568039", "#b18122")


def read_trials(paths):
    groups = defaultdict(list)
    files = set()
    for path in paths:
        files.update(path.rglob("*.csv") if path.is_dir() else (path,))
    for path in sorted(files):
        with path.open(newline="", encoding="utf-8") as stream:
            reader = csv.DictReader(stream)
            if "compressed_bfs_ms" not in (reader.fieldnames or ()):
                continue
            for row in reader:
                key = (row.pop("dataset"), int(row.pop("source")), int(row.pop("threads")), int(row.pop("chunk")))
                row["trial"] = int(row["trial"])
                groups[key].append(row)
    if not groups:
        raise ValueError("No benchmark trials found")
    return groups


def summarize(groups):
    summary = {}
    for key, raw in sorted(groups.items()):
        if len({r["trial"] for r in raw}) != len(raw):
            raise ValueError(f"Duplicate trials for {key}. Supply a single run for each configuration.")
        values = {}
        for name in raw[0]:
            if name != "trial":
                convert = float if name.endswith("_ms") else int
                values[name] = median(convert(row[name]) for row in raw)
        csr, compressed = values["csr_bytes"], values["compressed_bytes"]
        difference = values["csr_bfs_ms"] - values["compressed_bfs_ms"]
        values.update(
            trials=len(raw),
            csr_bytes_per_edge=csr / values["edges"] if values["edges"] else "",
            compressed_bytes_per_edge=compressed / values["edges"] if values["edges"] else "",
            compression_ratio=csr / compressed,
            saving_pct=100 * (1 - compressed / csr),
            bfs_speedup=values["csr_bfs_ms"] / values["compressed_bfs_ms"] if values["compressed_bfs_ms"] else "",
            break_even_queries=math.ceil(values["encode_ms"] / difference) if difference > 0 else "",
            break_even_status="finite" if difference > 0 else "no positive break-even",
        )
        summary[key] = dict(zip(("dataset", "source", "threads", "chunk"), key), **values)
    return summary


def tables(out, rows):
    base = "dataset source threads chunk trials vertices input_edges edges reached levels "
    fields = {
        "compression": "csr_bytes payload_bytes vertex_bytes chunk_bytes mapping_bytes compressed_bytes restart_payload_delta_bytes "
                       "csr_bytes_per_edge compressed_bytes_per_edge compression_ratio saving_pct",
        "decoding": "decode_ms decode_output_bytes",
        "bfs": "csr_bfs_ms compressed_bfs_ms bfs_speedup csr_aux_bytes compressed_aux_bytes",
        "granularity": "load_ms normalize_ms csr_build_ms encode_ms decode_ms csr_bfs_ms compressed_bfs_ms "
                       "csr_pipeline_ms compressed_pipeline_ms compressed_decode_pipeline_ms "
                       "csr_bytes payload_bytes vertex_bytes chunk_bytes mapping_bytes compressed_bytes "
                       "restart_payload_delta_bytes csr_aux_bytes compressed_aux_bytes decode_output_bytes "
                       "preprocess_scratch_bytes preprocess_peak_bytes verification_bytes combined_accounted_peak_bytes "
                       "combined_peak_rss_bytes saving_pct bfs_speedup break_even_queries break_even_status",
    }
    for name, columns in fields.items():
        with (out / f"{name}.csv").open("w", encoding="utf-8", newline="") as file:
            writer = csv.DictWriter(file, fieldnames=(base + columns).split(), extrasaction="ignore")
            writer.writeheader()
            writer.writerows(rows)


def figures(summary, out, anchor=None):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from matplotlib.ticker import MaxNLocator

    plt.rcParams.update({"axes.spines.top": False, "axes.spines.right": False, "font.size": 10,
                         "axes.titleweight": "bold", "figure.dpi": 155})
    graphs = sorted({key[:2] for key in summary})
    threads = sorted({key[2] for key in summary})
    anchor = threads[-1] if anchor is None else anchor
    if anchor not in threads:
        raise ValueError(f"No benchmark trials with {anchor} threads")
    figures_dir = out / "figures"
    figures_dir.mkdir(exist_ok=True)
    labels = [g[0].removesuffix(".txt") for g in graphs]

    def get(graph, thread, chunk):
        return summary.get((*graph, thread, chunk))

    def save(fig, name):
        fig.savefig(figures_dir / f"{name}.png", bbox_inches="tight", facecolor="white")
        plt.close(fig)

    def bars(filename, title, ylabel, first, second, unit=1):
        pairs = [(label, get(graph, anchor, 0)) for label, graph in zip(labels, graphs)]
        pairs = [(label, row) for label, row in pairs if row]
        fig, ax = plt.subplots(figsize=(9.0, 4.2), layout="constrained")
        xx = range(len(pairs))
        ax.bar([x - 0.18 for x in xx], [r[first] / unit for _, r in pairs], .36, label="CSR", color=COLORS[0])
        ax.bar([x + 0.18 for x in xx], [r[second] / unit for _, r in pairs], .36,
               label="Compressed · whole list", color=COLORS[1])
        ax.set(xticks=list(xx), xticklabels=[label for label, _ in pairs], ylabel=ylabel, title=title)
        ax.legend(frameon=False)
        ax.grid(axis="y", alpha=.22)
        ax.set_axisbelow(True)
        save(fig, filename)

    bars("A-representation-size", "Graph representation size", "MiB", "csr_bytes", "compressed_bytes", 1024**2)
    bars("B-bfs-time", f"Median BFS time at {anchor} threads", "Milliseconds", "csr_bfs_ms", "compressed_bfs_ms")

    def panel(title, y_label):
        columns = 2 if len(graphs) == 4 else min(len(graphs), 3)
        rows = math.ceil(len(graphs) / columns)
        fig, axes = plt.subplots(rows, columns, figsize=(4.25 * columns, 3.35 * rows),
                                 squeeze=False, layout="constrained")
        fig.suptitle(title, size=15, weight="bold")
        for i, ax in enumerate(axes.flat):
            if i < len(graphs):
                ax.set_title(labels[i])
                if i % columns == 0:
                    ax.set_ylabel(y_label)
                ax.grid(axis="y", alpha=.22)
            else:
                ax.set_visible(False)
        return fig, axes.flat

    fig, axes = panel("BFS scalability by graph", "Median milliseconds")
    for graph, ax in zip(graphs, axes):
        for field, name, color, chunk in (("csr_bfs_ms", "CSR", COLORS[0], 0),
                                           ("compressed_bfs_ms", "Whole", COLORS[1], 0),
                                           ("compressed_bfs_ms", "128 edges", COLORS[2], 128)):
            series = [(thread, get(graph, thread, chunk)) for thread in threads]
            series = [(thread, row[field]) for thread, row in series if row]
            if series:
                x, y = zip(*series)
                ax.plot(x, y, marker="o", label=name, color=color)
        ax.set(xticks=threads, xlabel="OpenMP threads")
    fig.axes[0].legend(frameon=False, fontsize=8)
    save(fig, "C-thread-scalability")

    def granularity(title, ylabel, filename, field_list, scale=1):
        fig, axes = panel(title, ylabel)
        for graph, ax in zip(graphs, axes):
            for field, name, color in field_list:
                series = [(i, get(graph, anchor, chunk)) for i, chunk in enumerate(CHUNKS)]
                series = [(i, row[field] / scale) for i, row in series if row]
                if series:
                    x, y = zip(*series)
                    ax.plot(x, y, marker="o", color=color, label=name)
            ax.set(xticks=range(len(CHUNKS)), xticklabels=["Whole", *map(str, CHUNKS[1:])],
                   xlabel="Edges per chunk")
        fig.axes[0].legend(frameon=False, fontsize=8)
        save(fig, filename)

    granularity(f"Chunk granularity and runtime · {anchor} threads", "Median milliseconds", "D-chunk-runtime",
                [("compressed_bfs_ms", "Compressed BFS", COLORS[1]), ("decode_ms", "Full decode", COLORS[2])])
    granularity("Chunk metadata and restart overhead", "KiB", "E-chunk-overhead",
                [("chunk_bytes", "Chunk index", COLORS[1]), ("restart_payload_delta_bytes", "Restart byte delta", COLORS[2])],
                1024)

    fig, axes = panel("Encoding-cost amortization by graph", "Cumulative milliseconds")
    for graph, ax in zip(graphs, axes):
        rows = [get(graph, anchor, chunk) for chunk in CHUNKS]
        rows = [row for row in rows if row]
        if not rows:
            continue
        finite = [row for key, row in summary.items() if key[:2] == graph and row["break_even_queries"]]
        best = min(finite, key=lambda row: row["break_even_queries"]) if finite else min(
            rows, key=lambda row: row["compressed_bfs_ms"])
        ax.set_title(f"{graph[0].removesuffix('.txt')} · {best['threads']} threads")
        csr = best["csr_bfs_ms"]
        comp, enc = best["compressed_bfs_ms"], best["encode_ms"]
        end = max(10, int(best["break_even_queries"] or 0) * 2)
        ax.plot([0, end], [0, end * csr], label="CSR", color=COLORS[0])
        width = best["chunk"] or "whole"
        ax.plot([0, end], [enc, enc + end * comp], label=f"Compressed · {width}", color=COLORS[1])
        ax.set_xlabel("BFS queries")
        ax.xaxis.set_major_locator(MaxNLocator(nbins=7, integer=True))
        crossing = best["break_even_queries"]
        if crossing:
            ax.axvline(crossing, color=COLORS[2], linestyle=":", label=f"{crossing} queries")
        else:
            ax.text(.04, .92, "No positive break-even", transform=ax.transAxes, va="top", fontsize=8)
        ax.legend(frameon=False, fontsize=8, loc="lower right")
    save(fig, "F-amortization")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inputs", type=Path, nargs="+")
    parser.add_argument("--out", type=Path, default=Path("results"))
    parser.add_argument("--anchor-threads", type=int, help="thread count for single-count figures")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    summary = summarize(read_trials(args.inputs))
    tables(args.out, list(summary.values()))
    figures(summary, args.out, args.anchor_threads)
    print(f"Wrote four summary CSVs and six figures for {len(summary)} configurations")


if __name__ == "__main__":
    main()
