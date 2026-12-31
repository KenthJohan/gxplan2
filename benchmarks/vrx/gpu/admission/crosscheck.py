"""Recompute the four primary decisions directly from raw frames and job increments."""
from collections import defaultdict
import csv
import gzip
from pathlib import Path
from statistics import median
import sys

Row = dict[str, int]


def frames(lines: list[str], prefix: str) -> list[Row]:
    return [{k: int(v) for k, v in (word.split("=") for word in line.split())}
            for line in lines if line.startswith(prefix)]


def crosscheck(path: Path) -> None:
    with gzip.open(path/"choices.csv.gz", "rt") as source:
        choices = {(tuple(int(r[k]) for k in ("api", "height", "readers", "post", "cost")),
                    r["sample"], int(r["budget"]), r["model"]): r for r in csv.DictReader(source)
                   if r["sample"].isdigit()}
    count = 0
    with gzip.open(path/"time.log.gz", "rt") as source:
        blocks = source.read().split("trial=")[1:]
    for block in blocks:
        tag, *lines = block.splitlines()
        *identity, pair, enabled = map(int, tag.split(","))
        if not enabled:
            continue
        readers = identity[2]
        # Identify blocks by physical calls. The extra upload request
        # distinguishes a flag-only branch at fixed render work.
        by_shape: dict[tuple[int, int], list[tuple[int, int, int]]] = defaultdict(list)
        for f, g in zip(frames(lines, "frame="), frames(lines, "gpu_frame="), strict=True):
            host = sum(f[k] for k in ("prepare", "begin", "record", "compile", "hash", "submit"))
            by_shape[g["passes"], f["requests"]-1].append((host, g["gpu_ns"], g["pre_ns"]))
        totals = {}
        for shape, observations in by_shape.items():
            assert len(observations) == 33
            totals[shape] = [median(v) for v in zip(*observations[-22:], strict=True)]
        for budget in (8_330_000, 16_670_000):
            for mode in ("independent", "once"):
                row = choices.pop((tuple(identity), str(pair), budget, mode))
                admitted = 0
                paid = {0}
                amounts = [0.0, 0.0]
                for view in range(6):
                    p = view // readers
                    for axis, key in enumerate(("host", "gpu")):
                        previous = totals[view, 1+(view-1)//readers][axis] if view else 0
                        job = totals[view+1, 1+p][axis] - previous
                        if p:
                            field = 0 if axis == 0 else 2
                            prerequisite = max(0, totals[p*readers, p+1][field]
                                               - totals[p*readers, p][field])
                            if view == p*readers:
                                job -= prerequisite
                            if mode == "independent" or p not in paid:
                                job += prerequisite
                        amounts[axis] += job
                        assert float(row[f"{key}_margin{view+1}"]) == budget-amounts[axis]
                    paid.add(p)
                    if admitted == view and max(amounts) <= budget:
                        admitted += 1
                assert int(row["views"]) == max(1, admitted)
                assert int(row["overrun"]) == int(not admitted)
                count += 1
    assert not choices and count == 576
    print(count, "repeat choices and", 12*count, "per-axis margins reproduced from raw observations")


if __name__ == "__main__":
    crosscheck(Path(sys.argv[1]))
