"""Check the ordering matrix and compare compiler trials, including archived probes."""

import csv
from collections import defaultdict
from itertools import product
from pathlib import Path
import sys

from vrx_percentiles import PHASES, open_samples, percentiles, sample_name

DIMENSIONS = ("phases", "state", "ids", "spans")
MATRIX = set(product(("1", "4"), ("constant", "random"), ("dense", "sparse"),
                     ("ordered", "striped", "shuffled")))
MATRIX.add(("1", "churn", "sparse", "shuffled"))
COUNTS = ("draws", "t2_B", "peak_B")
TIMES = (*PHASES, "sequence", "metadata", "compile", "serial")
Row = dict[str, str]
Key = tuple[str, ...]


def summarize(paths: list[Path]) -> None:
    signatures: dict[Key, tuple[int, ...]] = {}
    out = csv.writer(sys.stdout, lineterminator="\n")
    out.writerow(["source", *DIMENSIONS, "samples", *COUNTS, "extra_B",
                  *(f"{stage}_{p}_ns" for stage in TIMES for p in ("median", "p95", "p99"))])
    for path in paths:
        groups: dict[Key, list[Row]] = defaultdict(list)
        with open_samples(path) as stream:
            reader = csv.DictReader(stream)
            probe = "sequence_ns" in (reader.fieldnames or [])
            for row in reader:
                key = tuple(row[k] for k in DIMENSIONS)
                counts = tuple(int(row[c]) for c in COUNTS)
                if counts != signatures.setdefault(key, counts):
                    raise ValueError(f"{path} changed commands or footprint for {key}")
                stages = [int(row[f"{stage}_ns"]) for stage in PHASES]
                nested = int(row.get("sequence_ns", 0)) + int(row.get("metadata_ns", 0))
                if (min(stages) < 0 or nested > int(row["sort_ns"])
                        or not sum(stages) <= int(row["compile_ns"]) <= int(row["serial_ns"])):
                    raise ValueError(f"{path} inconsistent timing in {row}")
                groups[key].append(row)
        if not groups or not groups.keys() <= MATRIX or (not probe and groups.keys() != MATRIX):
            raise ValueError(f"{path} unexpected matrix")
        for key, rows in groups.items():
            if [int(r["sample"]) for r in rows] != list(range(101)):
                raise ValueError(f"{path} incomplete trials for {key}")
            extra, = {int(r.get("extra_B", 0)) for r in rows}
            out.writerow([sample_name(path).removesuffix(".csv"), *key, len(rows), *signatures[key], extra,
                          *(v for stage in TIMES for v in
                            (percentiles([int(r[f"{stage}_ns"]) for r in rows])
                             if f"{stage}_ns" in rows[0] else ["NA"] * 3))])


if __name__ == "__main__":
    if not sys.argv[1:]:
        sys.exit("Usage: python3 benchmarks/tools/vrx_ordering.py MATRIX.csv [...]")
    summarize(list(map(Path, sys.argv[1:])))
