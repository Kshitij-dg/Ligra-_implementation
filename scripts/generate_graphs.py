"""Generate deterministic directed graphs and an input manifest."""
import argparse
import csv
import hashlib
from pathlib import Path
import random

SEED = 13015


def random_local(n, degree):
    rng = random.Random(SEED)
    for src in range(n):
        yield src, (src + 1) % n
        for _ in range(degree - 1):
            radius = n - 1 if rng.randrange(10) == 0 else 256
            yield src, (src + rng.randint(1, radius)) % n


def hub(n):
    for dst in range(1, n):
        yield 0, dst
        yield dst, n
        yield dst, (dst + 1) % n


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", default="data/generated", type=Path)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    cases = [
        ("path", 32, ((i, i + 1) for i in range(31))),
        ("star", 65, ((0, i) for i in range(1, 65))),
        ("disconnected", 13, [(0, 2), (0, 2), (2, 2), (2, 5), (7, 4), (4, 7)]),
        ("empty-adjacency", 5, []),
        ("hub-65536", 65537, hub(65536)),
        ("local-32768", 32768, random_local(32768, 16)),
        ("local-131072", 131072, random_local(131072, 16)),
    ]
    with (args.out / "manifest.csv").open("w", newline="", encoding="utf8") as manifest:
        writer = csv.writer(manifest)
        writer.writerow(["dataset", "vertices", "raw_edges", "source", "sha256", "seed"])
        for name, vertices, edges in cases:
            path = args.out / f"{name}.txt"
            checksum = hashlib.sha256()
            raw_edges = 0
            with path.open("wb") as graph:
                for vertex in range(vertices):
                    record = f"v {vertex}\n".encode("ascii")
                    graph.write(record)
                    checksum.update(record)
                for source, target in edges:
                    record = f"{source} {target}\n".encode("ascii")
                    graph.write(record)
                    checksum.update(record)
                    raw_edges += 1
            writer.writerow([path.name, vertices, raw_edges, 0, checksum.hexdigest(), SEED])


if __name__ == "__main__":
    main()
