"""Acquire SNAP inputs and run the native Windows experiment sequentially."""
import argparse
import csv
import ctypes
from datetime import datetime
import gzip
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import time
import winreg


DATASETS = {"web-Google": (875713, 5105039), "web-BerkStan": (685230, 7600595)}
CHUNKS = (0, 4096, 1024, 256, 128)
THREADS = (1, 2, 4, 8)
MIB = 1024**2
GIB = 1024 * MIB
INPUTS = Path("data/downloads")


class MemoryStatus(ctypes.Structure):
    _fields_ = [("length", ctypes.c_uint32), ("load_percent", ctypes.c_uint32)] + [
        (f"{name}_{kind}", ctypes.c_uint64)
        for name in ("physical", "page_file", "virtual") for kind in ("total", "available")
    ] + [("extended", ctypes.c_uint64)]


def memory_status():
    status = MemoryStatus()
    status.length = ctypes.sizeof(status)
    if not ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status)):
        raise ctypes.WinError()
    return status


def physical_cores():
    query = ctypes.windll.kernel32.GetLogicalProcessorInformationEx
    length = ctypes.c_uint32()
    query(0, None, ctypes.byref(length))  # RelationProcessorCore
    buffer = ctypes.create_string_buffer(length.value)
    if not query(0, buffer, ctypes.byref(length)):
        raise ctypes.WinError()
    offset = count = 0
    while offset < length.value:
        size = int.from_bytes(buffer[offset + 4:offset + 8], "little")
        if size < 8:
            raise RuntimeError("invalid Windows processor topology")
        count += 1
        offset += size
    return count


def registry(path, key):
    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, path) as root:
        return winreg.QueryValueEx(root, key)[0]


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def extract_graph(name, out):
    INPUTS.mkdir(parents=True, exist_ok=True)
    archive = INPUTS / f"{name}.txt.gz"
    text = INPUTS / f"{name}.txt"
    temporary = text.with_suffix(".txt.partial")
    url = f"https://snap.stanford.edu/data/{archive.name}"
    if not archive.exists():
        downloaded = archive.with_suffix(".gz.partial")
        subprocess.run(["curl.exe", "-fL", "--retry", "2", "-o", str(downloaded), url], check=True)
        downloaded.replace(archive)
    checksum = hashlib.sha256()
    try:
        with gzip.open(archive, "rb") as gz, temporary.open("wb") as expanded:
            while block := gz.read(4 * MIB):
                checksum.update(block)
                expanded.write(block)
        temporary.replace(text)
    finally:
        temporary.unlink(missing_ok=True)
    manifest = {
        "dataset": name, "source_page": f"https://snap.stanford.edu/data/{name}.html",
        "archive_url": url, "archive_sha256": digest(archive), "expanded_sha256": checksum.hexdigest(),
        "archive_bytes": archive.stat().st_size, "expanded_bytes": text.stat().st_size,
        "gzip_verified": True, "published_vertices": DATASETS[name][0], "published_edges": DATASETS[name][1],
    }
    (out / f"{name}-input.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf8")
    return text


def budget_check(name, logs, label):
    n, m = DATASETS[name]
    physical = memory_status().physical_available
    disk = shutil.disk_usage(Path.cwd()).free
    limit = int(os.environ.get("LIGRAPLUS_MAX_BYTES", 2 * GIB))
    # Upper bounds for the edge-list vector's growth, endpoint IDs, CSR and verification.
    estimate = (2 * 16 + 2 * 8 + 32) * m + 120 * n + 256 * MIB
    disk_need = 32 * m + 48 * n + 256 * MIB
    with logs.open("a", encoding="utf8") as stream:
        print(datetime.now().astimezone().isoformat(), name, label, f"available_ram={physical}",
              f"available_disk={disk}", f"estimated_ram={estimate}", f"estimated_disk={disk_need}",
              f"vector_guard={limit}", file=stream)
    if physical < estimate or disk < disk_need or limit < estimate - 256 * MIB:
        raise RuntimeError(f"insufficient memory/disk budget for {name} ({label}); inspect {logs}")


def native(binary, args, log, env):
    stamp = datetime.now().astimezone()
    print(stamp.strftime("%H:%M:%S"), *args, flush=True)
    start = time.monotonic()
    result = subprocess.run([str(binary), *map(str, args)], env=env, capture_output=True, text=True)
    with log.open("a", encoding="utf8") as stream:
        print(stamp.isoformat(), subprocess.list2cmdline([binary.name, *map(str, args)]), file=stream)
        print(result.stdout + result.stderr, end="", file=stream)
        print(f"exit={result.returncode} elapsed_s={time.monotonic() - start:.3f}", file=stream)
    if result.returncode:
        raise RuntimeError(f"native command exited {result.returncode}; see {log}")
    return result.stdout


def write_environment(out, binary, env, trials):
    status = memory_status()
    metadata = {
        "recorded_at": datetime.now().astimezone().isoformat(), "windows": platform.platform(),
        "cpu": registry(r"HARDWARE\DESCRIPTION\System\CentralProcessor\0", "ProcessorNameString").strip(),
        "physical_cores": physical_cores(), "logical_processors": os.cpu_count(),
        "physical_ram_bytes": status.physical_total, "available_ram_bytes": status.physical_available,
        "gcc": subprocess.check_output(["g++", "--version"], text=True).splitlines()[0],
        "flags": "-std=c++17 -O2 -fopenmp -Wall -Wextra -Wpedantic; link: -static -fopenmp",
        "python": platform.python_version(), "benchmark_executable_sha256": digest(binary),
        "omp": {k: v for k, v in env.items() if k.startswith("OMP_")},
        "threads": THREADS, "chunk_edges": CHUNKS, "warmups": 1, "measured_trials": trials,
        "source_commit": subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip(),
    }
    (out / "environment.json").write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf8")


def read_csv(path):
    with path.open(newline="", encoding="utf8") as stream:
        return list(csv.DictReader(stream))


def experiment(binary, name, graph, sources, root, trials, env):
    raw = root / "raw"
    log = root / "logs" / f"{name}-commands.txt"
    budget = root / "logs" / "resource-preflight.txt"
    for source in sources:
        for threads in THREADS:
            output = raw / f"{name}-s{source}-t{threads}.csv"
            budget_check(name, budget, f"source={source} threads={threads}")
            temporary = output.with_suffix(".partial")
            native(binary, ["benchmark", graph, source, threads, trials, temporary, *CHUNKS], log, env)
            temporary.replace(output)

    # Fresh processes at the primary source and four threads for separate RSS peaks.
    budget_check(name, budget, "isolated memory probes")
    source = sources[0]
    probe = raw / f"{name}-isolated-memory.csv"
    archive = Path("build-win") / f"probe-{name}.lpg"
    with probe.open("w", newline="", encoding="utf8") as stream:
        columns = ("dataset", "chunk", "representation", "source", "threads", "reached", "levels",
                   "bfs_ms", "graph_bytes", "bfs_aux_bytes", "process_peak_rss_bytes")
        writer = csv.DictWriter(stream, fieldnames=columns)
        writer.writeheader()
        try:
            for chunk in (-1, *CHUNKS):
                rep = "csr" if chunk == -1 else "compressed"
                if chunk >= 0:
                    native(binary, ["encode", graph, archive, chunk], log, env)
                line = native(binary, ["memory", rep, graph if chunk == -1 else archive, source, 4], log, env)
                values = dict(item.split("=", 1) for item in line.split())
                writer.writerow({"dataset": name, "chunk": chunk, **values})
        finally:
            archive.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, default=Path("build-win/ligraplus.exe"))
    parser.add_argument("--out", type=Path, default=Path("results/windows-local"))
    parser.add_argument("--phase", choices=("inputs", "select", "benchmark", "all"), default="all")
    parser.add_argument("--datasets", nargs="+", choices=DATASETS, default=list(DATASETS))
    parser.add_argument("--trials", type=int, default=5)
    args = parser.parse_args()
    if args.trials < 5:
        parser.error("at least five measured repetitions are required")
    os.chdir(Path(__file__).resolve().parents[1])
    root = args.out
    for folder in ("raw", "logs", "figures", "summaries"):
        (root / folder).mkdir(parents=True, exist_ok=True)
    binary = args.binary.resolve()
    env = {k: v for k, v in os.environ.items() if not k.startswith(("OMP_", "GOMP_"))}
    env["OMP_DYNAMIC"] = "FALSE"
    test_all = args.phase == "all"
    if args.phase in ("benchmark", "all"):
        write_environment(root / "logs", binary, env, args.trials)
    for name in args.datasets:
        graph = INPUTS / f"{name}.txt"
        if args.phase == "inputs" or test_all:
            budget_check(name, root / "logs" / "resource-preflight.txt", "gzip extraction")
            graph = extract_graph(name, root / "raw")
        if args.phase == "inputs":
            continue
        candidates = root / "raw" / f"{name}-sources.csv"
        if args.phase == "select" or test_all:
            budget_check(name, root / "logs" / "resource-preflight.txt", "source selection")
            native(binary, ["sources", graph, candidates], root / "logs" / f"{name}-commands.txt", env)
        selected = [row for row in read_csv(candidates) if row["selection"] in ("primary", "secondary")]
        if not selected or (int(selected[0]["raw_vertices"]), int(selected[0]["raw_edges"])) != DATASETS[name]:
            raise RuntimeError(f"source selection or raw dimensions for {name} do not match SNAP")
        if args.phase == "benchmark" or test_all:
            experiment(binary, name, graph, [int(row["source"]) for row in selected], root, args.trials, env)


if __name__ == "__main__":
    main()
