"""Check persistent-worker trials and summarize each run using nearest ranks."""

import csv
import gzip
from pathlib import Path
import sys
from collections import defaultdict
from typing import IO

PHASES = ("gather", "partition", "sort", "resolve", "validate", "batch",
          "allocate", "instance", "copy", "emit")
INTERNAL = (*PHASES, "other", "compile")
STAGES = ("record", "sync", *INTERNAL, "serial", "cpu")
WORKERS = (1, 2, 4, 8)
EXTENDED = {(s, w) for s in ("identical", "phases") for w in WORKERS}
CONTROLS = (EXTENDED | {(s, w) for s in ("unique", "materials") for w in WORKERS}
            | {(s, 1) for s in ("empty", "tiny", "sorted")})
COUNTS = ("input", "draws", "batches", "instances", "pipelines", "materials",
          "buffers", "requests", "copies", "useful_B", "transfer_B", "peak_B",
          "t1_B", "t2_B")
Row = dict[str, str]
Key = tuple[str, int]


def sample_name(path: Path) -> str:
    """Keep summary labels stable when a CSV is archived."""
    return path.name.removesuffix(".gz")


def open_samples(path: Path) -> IO[str]:
    """Read both fresh CSVs and compressed snapshots without changing CSV newlines."""
    if path.suffix == ".gz":
        return gzip.open(path, "rt", newline="")
    return path.open(newline="")


def percentiles(values: list[int]) -> list[int]:
    ordered = sorted(values)
    return [ordered[(p * len(ordered) + 99) // 100 - 1] for p in (50, 95, 99)]


def check_times(row: Row, timers: str) -> None:
    record, sync, serial, cpu = (int(row[f"{s}_ns"]) for s in ("record", "sync", "serial", "cpu"))
    if min(record, sync, serial) < 0 or record + sync + serial > cpu:
        raise ValueError(f"Inconsistent outer timing in {row}")
    if timers == "off":
        if any(row[f"{s}_ns"] != "NA" for s in INTERNAL):
            raise ValueError(f"Unexpected compiler timing in {row}")
    elif timers == "on" or "other_ns" in row:
        if timers == "on" and int(row["compile_ns"]) <= 0:
            raise ValueError(f"Missing compiler clock in {row}")
        parts = [int(row[f"{s}_ns"]) for s in PHASES]
        if (min(parts) < 0 or not sum(parts) <= int(row["compile_ns"]) <= serial
                or sum(parts) + int(row["other_ns"]) != serial):
            raise ValueError(f"Inconsistent stage timing in {row}")


def summarize(path: Path, counts: dict[Key, tuple[int, ...]], expected: str | None = None) -> list[list[str | int]]:
    groups: dict[Key, list[Row]] = defaultdict(list)
    with open_samples(path) as source:
        reader = csv.DictReader(source)
        control = "timers" in (reader.fieldnames or [])
        builds = set()
        for row in reader:
            if row["mode"] != "optimized" or row["result"] != "ok":
                raise ValueError(f"{path} requires successful optimized trials")
            timers = row.get("timers", "historical")
            key = row["scene"], int(row["workers"])
            if control:
                builds.add(timers)
                signature = tuple(int(row[field]) for field in COUNTS)
                if counts.setdefault(key, signature) != signature:
                    raise ValueError(f"{path} changed counts or footprint for {key}")
            check_times(row, timers)
            groups[key].append(row)

    if control and builds not in ({"on"}, {"off"}):
        raise ValueError(f"{path} has invalid or mixed clock settings")
    if expected is not None and builds != {expected}:
        raise ValueError(f"{path} expected compiler timers {expected}")
    if set(groups) != (CONTROLS if control else EXTENDED):
        raise ValueError(f"{path} has unexpected workload groups")

    result: list[list[str | int]] = []
    for (scene, workers), rows in sorted(groups.items()):
        if sorted(int(r["sample"]) for r in rows) != list(range(101)):
            raise ValueError(f"{path} has missing or repeated samples")
        startup, = {int(r["startup_ns"]) for r in rows}
        stages: dict[str, list[int | str]] = {}
        for stage in STAGES:
            field = f"{stage}_ns"
            if field in rows[0] and rows[0][field] != "NA":
                stages[stage] = list(percentiles([int(r[field]) for r in rows]))
            else:
                stages[stage] = ["NA"] * 3
        single = percentiles([int(r["record_ns"]) for r in groups[scene, 1]])[0]
        record = int(stages["record"][0])
        speedup = f"{single / record:.3f}" if record and scene != "empty" else "NA"
        result.append([sample_name(path), scene, workers, len(rows), startup, speedup,
                       *(value for stage in STAGES for value in stages[stage])])
    return result


if __name__ == "__main__":
    files = sys.argv[1:]
    paired = files[:1] == ["--paired"]
    if paired:
        files = files[1:]
    if not files or (paired and len(files) % 2):
        sys.exit("Usage: python3 benchmarks/tools/vrx_percentiles.py [--paired] RUN.csv [...]")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["source", "scene", "workers", "samples", "startup_ns", "record_speedup",
                     *(f"{stage}_{p}_ns" for stage in STAGES for p in ("median", "p95", "p99"))])
    signatures: dict[Key, tuple[int, ...]] = {}
    for index, filename in enumerate(files):
        expected = ("on", "off")[index % 2] if paired else None
        writer.writerows(summarize(Path(filename), signatures, expected))
