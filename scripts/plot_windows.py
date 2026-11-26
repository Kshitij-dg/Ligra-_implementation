"""Audit the Windows sweep, write median tables, and generate the figures."""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import sys

# Python's embeddable distribution omits the script directory from its import path.
sys.path.insert(0, str(Path(__file__).resolve().parent))
from plot_results import CHUNKS, COLORS, read_trials, summarize, tables


DATASETS = ("web-Google", "web-BerkStan")
THREADS = (1, 2, 4, 8)
MIB = 2**20


def rows(path):
    with path.open(newline="", encoding="utf-8-sig") as stream:
        return list(csv.DictReader(stream))


def csv_out(path, data):
    with path.open("w", newline="", encoding="utf8") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(data[0]))
        writer.writeheader()
        writer.writerows(data)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def audit(root, verify_inputs):
    raw = root / "raw"
    env = json.loads((root / "logs/environment.json").read_text(encoding="utf8"))
    trials = env["measured_trials"]
    require(trials >= 5 and env["warmups"] == 1, "undersampled measurement")
    require(env["omp"].get("OMP_DYNAMIC") == "FALSE" and env["threads"] == list(THREADS),
            "OpenMP configuration differs")
    groups = read_trials([raw])
    expected = set()
    source_rows = []
    n_rows = 0
    for name in DATASETS:
        label = name + ".txt"
        manifest = json.loads((raw / f"{name}-input.json").read_text(encoding="utf8"))
        require(manifest["gzip_verified"], f"{name}: gzip verification missing")
        for suffix, field in ((".gz", "archive_sha256"), ("", "expanded_sha256")):
            checksum = manifest[field]
            require(len(checksum) == 64 and all(c in "0123456789abcdef" for c in checksum), f"{name}: invalid hash")
            if verify_inputs:
                with (Path("data/downloads") / (label + suffix)).open("rb") as stream:
                    require(hashlib.file_digest(stream, "sha256").hexdigest() == checksum, f"{name}: hash mismatch")
        candidates = rows(raw / f"{name}-sources.csv")
        chosen = [r for r in candidates if r["selection"] in ("primary", "secondary")]
        require(bool(chosen) and chosen[0]["selection"] == "primary", f"{name}: primary source missing")
        require(len({r["source"] for r in candidates}) == len(candidates), f"{name}: duplicate candidates")
        require(int(chosen[0]["reached"]) == max(int(r["reached"]) for r in candidates), f"{name}: wrong primary")
        for source in chosen:
            n, m, raw_n, raw_m = [int(source[k]) for k in ("vertices", "edges", "raw_vertices", "raw_edges")]
            reached, levels = int(source["reached"]), int(source["levels"])
            require((raw_n, raw_m) == (manifest["published_vertices"], manifest["published_edges"]),
                    f"{name}: raw dimensions differ from SNAP")
            require(1 <= levels <= reached <= n == raw_n and 0 < m <= raw_m, f"{name}: invalid graph counts")
            require(abs(float(source["reached_pct"]) - 100 * reached / n) < 0.001, f"{name}: reachability percentage")
            source_rows.append({"dataset": name, **source})
            for threads in THREADS:
                for width in CHUNKS:
                    key = (label, int(source["source"]), threads, width)
                    expected.add(key)
                    data = groups.get(key, [])
                    whole = groups.get((label, int(source["source"]), threads, 0), [])
                    require(sorted(r["trial"] for r in data) == list(range(1, trials + 1)), f"{key}: wrong trial IDs")
                    require(bool(whole), f"{key}: missing whole-list reference")
                    for row in data:
                        for field, value in row.items():
                            number = float(value)
                            require(math.isfinite(number) and (number >= 0 or field == "restart_payload_delta_bytes"),
                                    f"{key}: invalid {field}")
                        get = lambda field: int(row[field])
                        require((get("vertices"), get("input_edges"), get("edges"), get("reached"), get("levels"))
                                == (n, raw_m, m, reached, levels), f"{key}: graph or oracle counts differ")
                        require(get("csr_bytes") == 8 * n + 8 * (n + 1) + 4 * m, f"{key}: CSR accounting")
                        require(get("mapping_bytes") == 8 * n and get("vertex_bytes") == 8 * (n + 1) + 4 * n,
                                f"{key}: vertex accounting")
                        require(get("decode_output_bytes") == 4 * m and get("payload_bytes") >= m, f"{key}: edge bytes")
                        require(get("chunk_bytes") == 0 if width == 0 else get("chunk_bytes") >= 8 * (n + 2),
                                f"{key}: chunk accounting")
                        require((get("chunk_bytes") % 8 == 0) and get("compressed_bytes") == sum(
                            get(f) for f in ("payload_bytes", "vertex_bytes", "mapping_bytes", "chunk_bytes")),
                            f"{key}: compressed accounting")
                        require(get("restart_payload_delta_bytes") == get("payload_bytes") - int(whole[0]["payload_bytes"]),
                                f"{key}: restart bytes differ from whole-list delta")
                        aux = 24 * n + 512 * threads + 8
                        require(get("csr_aux_bytes") == aux
                                and get("compressed_aux_bytes") == aux + (8 * (n + 1) if width else 0),
                                f"{key}: BFS workspace accounting")
                        resident = sum(get(f) for f in ("csr_bytes", "compressed_bytes", "verification_bytes"))
                        combined = max(get("preprocess_peak_bytes"), resident + max(
                            get(f) for f in ("decode_output_bytes", "csr_aux_bytes", "compressed_aux_bytes")))
                        require(get("combined_peak_rss_bytes") > 0 and get("combined_accounted_peak_bytes") == combined,
                                f"{key}: invalid process peak or combined accounting")
                        first = ("load_ms", "normalize_ms", "csr_build_ms")
                        for total, components in (
                            ("csr_pipeline_ms", (*first, "csr_bfs_ms")),
                            ("compressed_pipeline_ms", (*first, "encode_ms", "compressed_bfs_ms")),
                            ("compressed_decode_pipeline_ms", (*first, "encode_ms", "decode_ms")),
                        ):
                            require(abs(sum(float(row[k]) for k in components) - float(row[total])) < 0.000005,
                                    f"{key}: {total} does not sum")
                        n_rows += 1
        probes = rows(raw / f"{name}-isolated-memory.csv")
        require(sorted(int(r["chunk"]) for r in probes) == sorted((-1, *CHUNKS)), f"{name}: missing isolated peaks")
        for row in probes:
            width = int(row["chunk"])
            require(row["dataset"] == name and row["threads"] == "4" and row["source"] == chosen[0]["source"]
                    and int(row["process_peak_rss_bytes"]) > 0, f"{name}: invalid isolated probe")
            measured = groups[(label, int(row["source"]), 4, max(0, width))][0]
            field = "csr" if width == -1 else "compressed"
            require(row["representation"] == field and int(row["graph_bytes"]) == int(measured[f"{field}_bytes"])
                    and int(row["bfs_aux_bytes"]) == int(measured[f"{field}_aux_bytes"]), f"{name}: probe accounting")
    require(set(groups) == expected, "unexpected source, thread count, or width in raw trials")
    medians = list(summarize(groups).values())
    for row in medians:
        baseline, encoded = row["csr_bfs_ms"], row["compressed_bfs_ms"]
        require(baseline > 0 and encoded > 0 and math.isclose(row["bfs_speedup"], baseline / encoded), "invalid speedup")
        require(math.isclose(row["saving_pct"], (row["csr_bytes"] - row["compressed_bytes"]) * 100 / row["csr_bytes"]),
                "invalid saving percentage")
        expected_break = math.ceil(row["encode_ms"] / (baseline - encoded)) if baseline > encoded else ""
        require(row["break_even_queries"] == expected_break, "invalid break-even")
        row["bfs_comparison"] = ("compressed faster" if baseline > encoded else
                                 "compressed slower" if baseline < encoded else "equal")
    return medians, source_rows, n_rows


def plots(root, medians, sources):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from matplotlib.ticker import MaxNLocator

    plt.rcParams.update({"axes.spines.top": False, "axes.spines.right": False, "font.size": 10,
                         "axes.titleweight": "bold", "figure.dpi": 145})
    out = root / "figures"
    lookup = {(r["dataset"].removesuffix(".txt"), r["source"], r["threads"], r["chunk"]): r for r in medians}
    primary = {r["dataset"]: int(r["source"]) for r in sources if r["selection"] == "primary"}
    labels = ["Whole", "4096", "1024", "256", "128"]
    widths = range(len(CHUNKS))
    cases = [(s["dataset"], int(s["source"])) for s in sources]

    def pick(name, src, t, width):
        return lookup[name, src, t, width]

    def panel(title, shape=(1, 2)):
        fig, ax = plt.subplots(*shape, squeeze=False, figsize=(11.4, 3.65 * shape[0]), layout="constrained")
        fig.suptitle(title, fontsize=16, weight="bold")
        return fig, ax

    def decorate(ax, *args, **kw):
        ax.set(*args, **kw)
        ax.grid(axis="y", alpha=.2)
        ax.set_axisbelow(True)

    def save(fig, name):
        fig.savefig(out / f"{name}.png", facecolor="white")
        plt.close(fig)

    fig, ax = plt.subplots(figsize=(8.8, 4.1), layout="constrained")
    for name, color in zip(DATASETS, COLORS):
        ax.plot(widths, [pick(name, primary[name], 4, w)["compression_ratio"] for w in CHUNKS],
                color=color, marker="o", label=name)
    ax.axhline(1, color="#707070", linestyle=":", label="CSR size")
    decorate(ax, xticks=widths, xticklabels=labels, ylabel="CSR bytes / compressed bytes",
             xlabel="Edges per chunk", title="Compression ratio by dataset and chunk width")
    ax.legend(frameon=False)
    save(fig, "A-compression-ratio")

    fig, axes = panel("CSR versus whole-list compressed BFS · native Windows", (len(cases) // 2 + len(cases) % 2, 2))
    for (name, source), ax in zip(cases, axes.flat):
        configs = [pick(name, source, t, 0) for t in THREADS]
        ax.bar([i - .19 for i in range(4)], [r["csr_bfs_ms"] for r in configs], .38, label="CSR", color=COLORS[0])
        ax.bar([i + .19 for i in range(4)], [r["compressed_bfs_ms"] for r in configs], .38, label="Compressed", color=COLORS[1])
        decorate(ax, xticks=range(4), xticklabels=THREADS, title=f"{name} · source {source}",
                 ylabel="Median milliseconds", xlabel="OpenMP threads")
        ax.legend(frameon=False)
    for ax in list(axes.flat)[len(cases):]:
        ax.set_visible(False)
    save(fig, "B-csr-versus-compressed")

    fig, axes = panel("BFS speedup relative to each representation's one-thread run")
    for name, ax in zip(DATASETS, axes.flat):
        for field, width, label, color in (
            ("csr_bfs_ms", 0, "CSR", COLORS[0]), ("compressed_bfs_ms", 0, "Whole list", COLORS[1]),
            ("compressed_bfs_ms", 128, "128 edges", COLORS[2]),
        ):
            times = [pick(name, primary[name], t, width)[field] for t in THREADS]
            ax.plot(THREADS, [times[0] / q for q in times], marker="o", label=label, color=color)
        decorate(ax, title=f"{name} · source {primary[name]}", xticks=THREADS, xlabel="OpenMP threads",
                 ylabel="Speedup over one thread")
        ax.axhline(1, color="#777777", alpha=.5, linestyle=":")
        ax.legend(frameon=False)
    save(fig, "C-thread-scalability")

    fig, axes = panel("Chunk width versus traversal and full decoding · primary sources")
    for name, ax in zip(DATASETS, axes.flat):
        for t, color in zip(THREADS, COLORS):
            vals = [pick(name, primary[name], t, w) for w in CHUNKS]
            team = "1 thread" if t == 1 else f"{t} threads"
            ax.plot(widths, [r["compressed_bfs_ms"] for r in vals], marker="o", color=color, label=f"BFS · {team}")
            if t == 4:
                ax.plot(widths, [r["decode_ms"] for r in vals], marker="s", color=color, linestyle=":",
                        label="Full decode · 4 threads")
        decorate(ax, title=name, xticks=widths, xticklabels=labels, xlabel="Edges per chunk", ylabel="Median milliseconds")
    handles, caption = axes[0, 0].get_legend_handles_labels()
    fig.legend(handles, caption, loc="outside lower center", ncol=5, frameon=False, fontsize=9)
    save(fig, "D-chunk-runtime")

    fig, axes = panel("Compressed representation bytes · primary sources")
    for name, ax in zip(DATASETS, axes.flat):
        values = [pick(name, primary[name], 4, w) for w in CHUNKS]
        bottom = [0.] * len(values)
        for i, (field, label) in enumerate((("payload_bytes", "Payload"), ("vertex_bytes", "Vertex metadata"),
                                            ("mapping_bytes", "ID mapping"), ("chunk_bytes", "Chunk index"))):
            heights = [r[field] / MIB for r in values]
            ax.bar(widths, heights, bottom=bottom, color=COLORS[i], label=label)
            bottom = [base + height for base, height in zip(bottom, heights)]
        decorate(ax, title=name, xticks=widths, xticklabels=labels, xlabel="Edges per chunk", ylabel="MiB")
    handles, caption = axes[0, 0].get_legend_handles_labels()
    fig.legend(handles, caption, loc="outside lower center", ncol=4, frameon=False, fontsize=9)
    save(fig, "E-chunk-memory")

    fig, ax = plt.subplots(figsize=(9.2, 4.1), layout="constrained")
    for i, (name, color) in enumerate(zip(DATASETS, COLORS)):
        values = [pick(name, primary[name], 4, width) for width in CHUNKS]
        y = [values[0]["csr_bytes_per_edge"], *[r["compressed_bytes_per_edge"] for r in values]]
        ax.bar([j + (i - .5) * .36 for j in range(6)], y, .36, label=name, color=color)
    decorate(ax, title="Bytes per directed edge including graph metadata", xticks=range(6),
             xticklabels=["CSR", *labels], ylabel="Bytes per edge")
    ax.legend(frameon=False)
    save(fig, "F-bytes-per-edge")

    fig, axes = panel("Encoding time and preprocessing amortization", (2, 2))
    for i, name in enumerate(DATASETS):
        vals = [pick(name, primary[name], 4, w) for w in CHUNKS]
        ax = axes[0, i]
        ax.plot(widths, [r["encode_ms"] for r in vals], marker="o", color=COLORS[1])
        decorate(ax, title=f"{name} · encoding", xticks=widths, xticklabels=labels,
                 xlabel="Edges per chunk", ylabel="Median milliseconds")
        possibilities = [r for r in medians if r["dataset"] == name + ".txt" and r["break_even_queries"]]
        r = min(possibilities, key=lambda r: r["break_even_queries"]) if possibilities else max(
            (r for r in medians if r["dataset"] == name + ".txt"), key=lambda r: r["bfs_speedup"])
        cross = r["break_even_queries"]
        end = max(5, 2 * (cross or 0))
        ax = axes[1, i]
        ax.plot([0, end], [0, end * r["csr_bfs_ms"]], label="CSR", color=COLORS[0])
        ax.plot([0, end], [r["encode_ms"], r["encode_ms"] + end * r["compressed_bfs_ms"]],
                label="Compressed", color=COLORS[1])
        if cross:
            ax.axvline(cross, linestyle=":", color=COLORS[2], label=f"Break-even · {cross} queries")
        else:
            ax.text(.04, .9, "No finite break-even", transform=ax.transAxes)
        decorate(ax, title=f"{r['threads']} threads · source {r['source']} · {r['chunk'] or 'whole'}",
                 ylabel="Cumulative milliseconds", xlabel="BFS queries")
        ax.xaxis.set_major_locator(MaxNLocator(nbins=6, integer=True))
        ax.legend(frameon=False, fontsize=8)
    save(fig, "G-encoding-and-amortization")

    fig, axes = panel("Reachability and median traversal time · 4 threads")
    for name, ax in zip(DATASETS, axes.flat):
        for field, label, color in (("csr_bfs_ms", "CSR", COLORS[0]), ("compressed_bfs_ms", "Whole list", COLORS[1])):
            data = sorted((float(r["reached_pct"]), pick(name, int(r["source"]), 4, 0)[field])
                          for r in sources if r["dataset"] == name)
            x, y = zip(*data)
            ax.scatter(x, y, color=color, label=label)
        decorate(ax, title=name, xlabel="Vertices reached (%)", ylabel="Median milliseconds")
        ax.legend(frameon=False)
    save(fig, "H-reachability")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path("results/windows-local"))
    parser.add_argument("--verify-input-files", action="store_true")
    args = parser.parse_args()
    out = args.root / "summaries"
    out.mkdir(parents=True, exist_ok=True)
    (args.root / "figures").mkdir(exist_ok=True)
    medians, selected, trials = audit(args.root, args.verify_input_files)
    tables(out, medians)
    csv_out(out / "all-configurations.csv", medians)
    csv_out(out / "selected-sources.csv", selected)
    plots(args.root, medians, selected)
    finite = sum(bool(row["break_even_queries"]) for row in medians)
    text = (f"PASS: {len(medians)} configurations, {trials} measured trials and 12 isolated RSS probes.\n"
            f"Finite break-even: {finite}. No finite break-even: {len(medians) - finite}.\n"
            "Validated trial IDs, reachability, graph and memory counts, stage sums, and paired formulas.\n"
            "The C++ benchmark verified the actual team and complete BFS arrays for every successful trial.\n")
    (args.root / "logs/csv-audit.txt").write_text(text, encoding="utf8")
    print(text, end="")


if __name__ == "__main__":
    main()
