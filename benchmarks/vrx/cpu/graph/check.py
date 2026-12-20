"""Validate the complete graph matrix before reporting nearest-rank percentiles."""
import csv
import gzip
import sys
from pathlib import Path
from typing import TypeAlias

ARMS = ("7b", "7e", "pair", "arrays", "arena", "csr", "bits", "split", "exact")
ORDERS = ("forward", "reverse")
READS = {"read1": 1, "read1k": 1000, "read10k": 10000, "read100k": 100000,
         "cold100k": 100000, "after100k": 1, "after_dense": 1}
CASES = (*READS, "groups1", "groups16", "groups256", "match", "fan_in", "fan_out",
         "separate", "share8", "share64", "chain", "bridge", "dense", "cold_dense")
STAGES = ("expand_ns", "dependencies_ns", "cull_ns", "schedule_ns", "publish_ns", "cleanup_ns")
WORK = ("seed", "accesses", "live", "published")
COUNTS = ("allocs", "frees", "total_used", "total_reserved", "retained_B")
Key: TypeAlias = tuple[str, str, str]
Row: TypeAlias = dict[str, int]


def require(valid: bool, key: Key, reason: str) -> None:
    if not valid:
        raise ValueError(f"{key} {reason}")


def load(root: Path, name: str) -> dict[Key, list[Row]]:
    path = root / (name + ".csv")
    result: dict[Key, list[Row]] = {}
    count = 1 if name == "audit" else 101
    stream = path.open() if path.exists() else gzip.open(str(path) + ".gz", "rt")
    with stream:
        for record in csv.DictReader(stream):
            key = record.pop("arm"), record.pop("order"), record.pop("case")
            rows = result.setdefault(key, [])
            row = {field: int(value) for field, value in record.items()}
            require(row["trial"] == len(rows) < count, key, "trial sequence")
            require(min(row.values()) >= 0, key, "negative sample")
            if name != "audit":
                require(row["wall_ns"] > 0, key, "empty interval")
            if name == "stages":
                require(row["wall_ns"] == sum(row[s] for s in STAGES), key, "stage coverage")
            rows.append(row)
    arms = ("7e", "exact") if name in ("faults", "fixed") else ARMS
    expected = [(arm, order) for order in ORDERS
                for arm in (arms if order == "forward" else arms[::-1])]
    if list(dict.fromkeys((a, o) for a, o, _ in result)) != expected:
        raise ValueError(f"{name} incomplete or reordered comparison")
    if len(result) != len(expected) * len(CASES):
        raise ValueError(f"{name} unexpected case count")
    for arm, order in expected:
        for case in CASES:
            key = arm, order, case
            require(len(result.get(key, [])) == count, key, "missing samples")
    return result


def check_trace(key: Key, row: Row, base: Row) -> None:
    arm, _, case = key
    combined = arm not in ("7b", "7e", "exact")
    require(row["arcs"] >= row["pairs"] == base["pairs"] >= row["published"], key, "pair counts")
    require(row["result_B"] == 12 * row["published"] <= row["dep_B"], key, "publication")
    require(row["access_B"] >= 72 * row["accesses"], key, "declaration capacity")
    require(row["allocs"] > 0 and row["retained_B"] <= row["total_reserved"], key, "heap")
    require((row["retained_B"] > 0) == (arm in ("arrays", "arena")), key, "retention")
    if combined:
        require(row["probes"] >= base["arcs"] and row["lookup_B"] > 0, key, "lookup cost")
        require(row["arcs"] == row["pairs"] and row["result_B"] == row["dep_B"], key, "fold")
    else:
        require(row["arcs"] == base["arcs"] and row["probes"] == row["lookup_B"] == 0,
                key, "control")
    for group in ("decl", "index", "edge", "other", "pub", "total"):
        require(row[group + "_used"] <= row[group + "_reserved"] <= row["total_reserved"],
                key, group + " capacity")
    if case in READS:
        draws = READS[case]
        require((row["accesses"], row["live"], row["pairs"], row["published"])
                == (draws + 1, 2, 1, 1), key, "read shape")
        require(base["arcs"] == draws and base["dep_B"] == draws * 12, key, "read arcs")
        slots = 1 if arm == "exact" else 3
        require(row["access_B"] == (draws * slots + 1) * 72, key, "access expansion")
        require(base["arc_B"] == 32 * max(16, 1 << (draws - 1).bit_length()), key, "growth")


def percentiles(values: list[int]) -> list[int]:
    values.sort()
    return [values[(len(values) * p - 1) // 100] for p in (50, 95, 99)]


def main(root: Path) -> None:
    wall, stages, audit = (load(root, mode) for mode in ("wall", "stages", "audit"))
    faults = {mode: load(root, mode) for mode in ("faults", "fixed")}
    output = csv.writer(sys.stdout, lineterminator="\n")
    output.writerow(["arm", "order", "case", "n", *COUNTS,
                     *(f"{name}_p{p}" for name in ("wall_ns", "profile_ns", *STAGES)
                       for p in (50, 95, 99)),
                     *(f"{mode}_{column}_p50" for mode in faults
                       for column in ("wall_ns", "minor", "major"))])
    for key, samples in wall.items():
        arm, order, case = key
        reference = ("7e", "forward", case)
        trace = audit[key][0]
        check_trace(key, trace, audit[reference][0])
        require(trace == audit[arm, "forward", case][0], key, "trace changed with order")
        for group in (samples, stages[key], audit[key]):
            for i, row in enumerate(group):
                require(all(row[k] == wall[reference][i][k] for k in WORK), key, "input or work")
        times = percentiles([r["wall_ns"] for r in samples])
        for column in ("wall_ns", *STAGES):
            times.extend(percentiles([r[column] for r in stages[key]]))
        diagnostics: list[int | str] = []
        for series in faults.values():
            if key not in series:
                diagnostics.extend(["NA"] * 3)
                continue
            for i, row in enumerate(series[key]):
                require(all(row[k] == samples[i][k] for k in WORK), key, "fault probe work")
            for column in ("wall_ns", "minor", "major"):
                diagnostics.append(percentiles([r[column] for r in series[key]])[0])
        output.writerow([*key, len(samples), *(trace[k] for k in COUNTS), *times, *diagnostics])


if __name__ == "__main__":
    main(Path(sys.argv[1]))
