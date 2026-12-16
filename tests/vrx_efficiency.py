"""Check 100k fixed-stream and persistent recording probes. Durations are ns."""

import csv
from collections import defaultdict
from pathlib import Path
import sys

from vrx_percentiles import WORKERS, open_samples, percentiles, sample_name

ORDERS = {(g, o) for g in ("shared", "unique") for o in ("sequential", "random", "material")}
KERNELS = {(k, str(w)) for w in WORKERS for k in ("writes", "frame_handles", "static_pins", "encoder")}


def summarize(path: Path) -> list[list[str | int]]:
    groups: dict[tuple[str, str], list[dict[str, str]]] = defaultdict(list)
    with open_samples(path) as source:
        reader = csv.DictReader(source)
        traversal = "order" in (reader.fieldnames or [])
        fields = ("geometry", "order") if traversal else ("kernel", "workers")
        duration = "validate_ns" if traversal else "record_ns"
        for row in reader:
            elapsed = int(row[duration])
            if int(row["input"]) != 100000 or elapsed <= 0:
                raise ValueError(f"{path} invalid sample {row}")
            if not traversal and elapsed > int(row["dispatch_ns"]):
                raise ValueError(f"{path} worker exceeds dispatch {row}")
            groups[row[fields[0]], row[fields[1]]].append(row)
    if set(groups) != (ORDERS if traversal else KERNELS):
        raise ValueError(f"{path} unexpected groups")
    result: list[list[str | int]] = []
    for key, rows in sorted(groups.items()):
        if sorted(int(row["sample"]) for row in rows) != list(range(101)):
            raise ValueError(f"{path} missing or repeated samples in {key}")
        times = percentiles([int(row[duration]) for row in rows])
        total: list[str | int] = ["NA"] * 3
        if not traversal:
            total = list(percentiles([int(row["dispatch_ns"]) for row in rows]))
        result.append([sample_name(path), *key, len(rows), duration, f"{times[0] / 100000:.4f}", *times, *total])
    return result


if __name__ == "__main__":
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["source", "geometry_or_kernel", "order_or_workers", "samples", "interval",
                     "median_ns_per_input", "median_ns", "p95_ns", "p99_ns",
                     "dispatch_median_ns", "dispatch_p95_ns", "dispatch_p99_ns"])
    for filename in sys.argv[1:]:
        writer.writerows(summarize(Path(filename)))
