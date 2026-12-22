"""Matched process medians and paired changes for the 7H.3 experiments."""
import csv
import gzip
from pathlib import Path
from statistics import median
import sys

TIMERS = ("compiler_validation", "validation", "compile", "instance", "wall", "gpu", "pack", "record")
Key = tuple[str, str, str, str]
Pair = tuple[str, str, str]
Metrics = dict[str, float]


def measurements(row: dict[str, str]) -> Metrics:
    result = {f"{t}_us": int(row[f"{t}_ns_p50"]) / 1000 for t in TIMERS}
    result["cpu_us"] = int(row["window_cpu"]) / int(row["n"]) / 1000
    result["fps"] = float(row["fps"])
    for field in ("peak_B", "t1_B", "t2_B"):
        result[field] = int(row[f"{field}_p50"])
    result["table_B"] = int(row["table_B"])
    return result


def compare(directory: Path, group: str) -> list[dict[str, str | float]]:
    groups: dict[Key, dict[str, dict[Pair, Metrics]]] = {}
    with gzip.open(directory / f"{group}.csv.gz", "rt") as source:
        for row in csv.DictReader(source):
            arm, offset = row["binary"].split("-")
            key = row["scene"], row["api"], row["arrays"], row["order"]
            pair = offset, row["phase"], row["run"]
            samples = groups.setdefault(key, {}).setdefault(arm, {})
            assert pair not in samples
            samples[pair] = measurements(row)
    bases = {"matrix": "7g", "bytes": "matrix", "next": "bytes", "owner": "bytes", "frozen": "owner"}
    result: list[dict[str, str | float]] = []
    for (scene, api, n, order), arms in groups.items():
        for arm, runs in arms.items():
            assert len(runs) == 8
            baseline = bases.get(arm, "7g")
            if baseline not in arms:
                baseline = "7g"  # Fresh 7H.1 and owner repeats in the selection sweep.
            stats: dict[str, str | float] = dict(group=group, scene=scene, api=api, arrays=n,
                                                 order=order, arm=arm, baseline=baseline)
            for name in next(iter(runs.values())):
                stats[name] = round(median(run[name] for run in runs.values()), 3)
                for label, base in (("step", baseline), ("cumulative", "7g")):
                    changes = [r[name] - arms[base][k][name] for k, r in runs.items()]
                    if name == "fps":
                        changes = [100 * (r[name] / arms[base][k][name] - 1) for k, r in runs.items()]
                        stats[f"{label}_fps_wins"] = sum(d > 0 for d in changes)
                    suffix = "fps_pct" if name == "fps" else name
                    stats[f"{label}_{suffix}"] = round(median(changes), 3)
            result.append(stats)
    return result


if __name__ == "__main__":
    data = [row for experiment in ("lookup", "selection") for row in compare(Path(sys.argv[1]), experiment)]
    writer = csv.DictWriter(sys.stdout, list(data[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(data)
