"""Recalculate the archived delivery decisions without importing either reader."""
import csv
import gzip
from itertools import combinations
from pathlib import Path
from statistics import mean
import sys
from typing import Iterator

Row = dict[str, str]
Key = tuple[str, ...]


def read(path: Path) -> list[Row]:
    if path.exists():
        with path.open() as source:
            return list(csv.DictReader(source))
    with gzip.open(path.with_suffix(".csv.gz"), "rt") as source:
        return list(csv.DictReader(source))


def measures(path: Path, scan: str) -> Iterator[tuple[Key, tuple[float, float]]]:
    # Compute lengths from the timestamp stream. For matched controls
    # skip the SDL device setup and the gap after the warm drain.
    prefix = "trial=" if scan else "case="
    with gzip.open(path/scan/"time.log.gz", "rt") as stream:
        line = stream.readline()
        while line:
            assert line.startswith(prefix)
            code = tuple(line.strip().removeprefix(prefix).split(","))
            times: list[int] = []
            elapsed = 0
            for line in stream:
                if line.startswith(prefix):
                    break
                if line.startswith("gpu_frame="):
                    times.append(int(line.split("end_interval_ns=")[1].split()[0]))
                if line.startswith("elapsed=" if scan else "drained=0 "):
                    assert not elapsed
                    elapsed = int(line.split("elapsed=")[1].split()[0])
            else:
                line = ""
            if scan:
                key = (*code[:-1], scan, code[-1])
                times = times[22:]
                n = len(times)
            else:
                key = code
                times = times[8 if code[1] == "0" else 6:]
                n, remainder = divmod(len(times), 2)
                assert not remainder
                times = times[1:n]
            assert elapsed > 0 and min(times) > 0
            yield key, (elapsed/n, mean(times))


def agree(saved: str, actual: float) -> None:
    assert abs(float(saved)-actual) < 0.00051, (saved, actual)


def check(path: Path, dynamic: bool) -> None:
    scans = ("preceding", "hierarchy") if dynamic else ("",)
    values = {key: pair for scan in scans for key, pair in measures(path, scan)}
    by = ("api", "height", "readers", "post", "cost") if dynamic else ("workload", "api")
    windows = read(path/"windows.csv")
    assert len(values) == len(windows)
    for row in windows:
        host, period = values[tuple(row[k] for k in (*by, "scan" if dynamic else "arm", "pair"))]
        agree(row["fps"], 1e9/host)
        agree(row["completed_fps"], 1e9/period)
    decisions = read(path/"comparisons.csv")
    for row in decisions:
        key = tuple(row[k] for k in by)
        arms = scans if dynamic else (row["a"], row["b"])
        directions = []
        for i, field in enumerate(("host", "interval_mean")):
            a, b = ([values[(*key, arm, str(j))][i] for j in range(1, 5)] for arm in arms)
            band = max(abs(x-y) for arm in (a, b) for x, y in combinations(arm, 2))
            gains = [x-y for x, y in zip(a, b, strict=True)]
            agree(row[field+"_range"], band)
            agree(row[field+"_min"], min(gains))
            agree(row[field+"_max"], max(gains))
            directions.append(1 if all(z > band for z in gains) else -1 if all(z < -band for z in gains) else 0)
        assert int(row["delivery"]) == (directions[0] if directions[0] == directions[1] else 0)
    print(path.name, len(values), "windows and", len(decisions), "comparison decisions verified from raw logs")


if __name__ == "__main__":
    root = Path(sys.argv[1])
    check(root/"dynamic", True)
    check(root/"matched", False)
