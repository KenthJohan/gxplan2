"""Verify the allocation series and report nearest-rank tails per run."""

from collections import defaultdict
import csv
from pathlib import Path
import sys

from vrx_percentiles import open_samples, percentiles, sample_name

POLICIES = {"single": 8192, "local": 64, "bulk": 1}
METRICS = ("retries", "reserve_ns", "producer_ns", "serial_ns", "cpu_ns")


def summarize(path: Path, origin: int = 512) -> list[list[str | int]]:
    groups: dict[tuple[str, int, int], list[dict[str, int]]] = defaultdict(list)
    with open_samples(path) as source:
        for record in csv.DictReader(source):
            policy = record.pop("policy")
            row = {key: int(value) for key, value in record.items()}
            key = policy, row["workers"], row["bytes"]
            if (row["locks"] != POLICIES[policy] or row["padding_B"] != (8 - row["bytes"]) * 8192
                    or row["unused_staging_B"] != origin or row["unused_storage_B"] != 0
                    or row["results_B"] % row["locks"] or row["request_B"] != 16
                    or not 0 < row["reserve_ns"] <= row["producer_ns"]
                    or row["producer_ns"] + row["serial_ns"] != row["cpu_ns"]
                    or ((policy == "bulk" or row["workers"] == 1) and row["retries"])):
                raise ValueError(f"{path} inconsistent measurements for {key} in {row}")
            groups[key].append(row)

    if set(groups) != {(s, w, b) for s in POLICIES for w in (1, 2, 4, 8) for b in (5, 8)}:
        raise ValueError(f"{path} missing allocation groups")
    result: list[list[str | int]] = []
    for group, rows in groups.items():
        if [r["sample"] for r in rows] != list(range(101)):
            raise ValueError(f"{path} incomplete trials for {group}")
        result.append([sample_name(path), *group, len(rows), *(v for metric in METRICS
                       for v in percentiles([r[metric] for r in rows]))])
    return result


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("Usage: python3 benchmarks/tools/vrx_upload_samples.py RUN.csv [...]")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["source", "policy", "workers", "bytes", "samples",
                     *(f"{m}_{p}" for m in METRICS for p in ("median", "p95", "p99"))])
    for filename in sys.argv[1:]:
        writer.writerows(summarize(Path(filename)))
