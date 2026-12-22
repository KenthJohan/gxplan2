"""Summarize each 101-sample allocation control in both process orders."""
import csv
import gzip
import sys
from collections import defaultdict
from pathlib import Path
from statistics import median
from typing import Iterator


def summarize(root: Path) -> Iterator[dict[str, str | float]]:
    tests = {
        "owners": ("reservations", "reset_ns allocate_ns sequential_ns permuted_ns", 3),
        "scenes": ("scene mode", "record_ns sync_ns compile_ns copy_ns cpu_ns", 8),
        "workers": ("bytes workers policy", "reserve_ns producer_ns serial_ns cpu_ns retries", 24),
    }
    for test, (dimensions, metrics, count) in tests.items():
        for build in ("7g", "7h2"):
            samples: dict[tuple[str, str], list[list[int]]] = defaultdict(list)
            for run in (1, 2):
                path = root / f"{test}-{build}-{run}.csv"
                with (path.open() if test == "owners" else gzip.open(f"{path}.gz", "rt")) as stream:
                    groups: dict[str, list[dict[str, str]]] = defaultdict(list)
                    for row in csv.DictReader(stream):
                        groups["/".join(row[k] for k in dimensions.split())].append(row)
                if len(groups) != count:
                    raise ValueError(f"{path} missing groups")
                for name, rows in groups.items():
                    if sorted(int(r["sample"]) for r in rows) != list(range(101)):
                        raise ValueError(f"{path} invalid samples in {name}")
                    for metric in metrics.split():
                        samples[name, metric].append(sorted(int(r[metric]) for r in rows))
            for (name, metric), runs in samples.items():
                if len(runs) != 2:
                    raise ValueError(f"unpaired {name}")
                result: dict[str, str | float] = dict(test=test, case=name, build=build, metric=metric)
                for p in (50, 95, 99):
                    result[f"p{p}"] = median(run[p] for run in runs)
                yield result


if __name__ == "__main__":
    writer = csv.DictWriter(sys.stdout, fieldnames="test case build metric p50 p95 p99".split(), lineterminator="\n")
    writer.writeheader()
    writer.writerows(summarize(Path(sys.argv[1])))
