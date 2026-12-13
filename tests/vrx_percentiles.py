"""Summarize each persistent-worker run independently using nearest ranks."""

import csv
from pathlib import Path
import sys
from collections import defaultdict

PHASES = ("gather", "partition", "sort", "resolve", "validate", "batch",
          "allocate", "instance", "copy", "emit")
STAGES = ("record", "sync", *PHASES, "other", "compile", "serial", "cpu")
WORKERS = (1, 2, 4, 8)


def percentiles(values: list[int]) -> list[int]:
    ordered = sorted(values)
    return [ordered[(p * len(ordered) + 99) // 100 - 1] for p in (50, 95, 99)]


def summarize(path: Path) -> list[list[str | int]]:
    groups: dict[tuple[str, int], list[dict[str, str]]] = defaultdict(list)
    with path.open(newline="") as source:
        for row in csv.DictReader(source):
            if row["mode"] != "optimized" or row["result"] != "ok":
                raise ValueError(f"{path} requires successful optimized trials")
            if "other_ns" in row:
                parts = [int(row[f"{s}_ns"]) for s in PHASES]
                serial = int(row["serial_ns"])
                if (min(parts) < 0 or not sum(parts) <= int(row["compile_ns"]) <= serial
                        or sum(parts) + int(row["other_ns"]) != serial
                        or serial + int(row["record_ns"]) + int(row["sync_ns"]) > int(row["cpu_ns"])):
                    raise ValueError(f"{path} has inconsistent timing in {row}")
            groups[row["scene"], int(row["workers"])].append(row)

    if set(groups) != {(s, w) for s in ("identical", "phases") for w in WORKERS}:
        raise ValueError(f"{path} has unexpected workload groups")

    result: list[list[str | int]] = []
    for (scene, workers), rows in sorted(groups.items()):
        if sorted(int(r["sample"]) for r in rows) != list(range(101)):
            raise ValueError(f"{path} has missing or repeated samples")
        startup, = {int(r["startup_ns"]) for r in rows}
        stages: dict[str, list[int | str]] = {}
        for stage in STAGES:
            field = f"{stage}_ns"
            if field in rows[0]:
                stages[stage] = list(percentiles([int(r[field]) for r in rows]))
            else:
                stages[stage] = ["NA"] * 3
        single = percentiles([int(r["record_ns"]) for r in groups[scene, 1]])[0]
        record = int(stages["record"][0])
        speedup = f"{single / record:.3f}" if record else "NA"
        result.append([path.name, scene, workers, len(rows), startup, speedup,
                       *(value for stage in STAGES for value in stages[stage])])
    return result


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("Usage: python3 tests/vrx_percentiles.py EXTENDED.csv [...]")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["source", "scene", "workers", "samples", "startup_ns", "record_speedup",
                     *(f"{stage}_{p}_ns" for stage in STAGES for p in ("median", "p95", "p99"))])
    for filename in sys.argv[1:]:
        writer.writerows(summarize(Path(filename)))
