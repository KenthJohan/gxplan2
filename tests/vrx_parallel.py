"""Check compile-only sweeps and summarize independent nearest ranks."""

import csv
import gzip
import sys
from collections import defaultdict
from pathlib import Path
from vrx_percentiles import PHASES, percentiles

KEY = ("scene", "input", "phases", "incompatible", "workers", "strategy")
COUNTS = ("draws", "t2_B", "peak_B", "scratch_B")
TIMES = ("dispatch", "join", "imbalance", "longest", *PHASES, "compile", "cpu",
         "process", "assembly", "sizing", "writing")
Row = dict[str, str]
Group = tuple[str, ...]


def check_times(path: Path, key: Group, row: Row) -> None:
    times = {k: int(row[k + "_ns"]) for k in TIMES if k + "_ns" in row}
    if "process" in times and (times["process"] <= 0 or int(row["capacity_B"]) < int(row["t2_B"])
            or times["assembly"] != times["allocate"] + times["instance"] + times["emit"]):
        raise ValueError(f"{path} invalid assembly accounting for {key}")
    if times.get("sizing", 0) + times.get("writing", 0) > times["emit"]:
        raise ValueError(f"{path} invalid emission intervals for {key}")
    stages = sum(times[k] for k in PHASES)
    jobs = sum(times[k] for k in ("validate", "sort", "batch", "instance", "emit"))
    if (min(times.values()) < 0 or not stages <= times["compile"] <= times["cpu"]
            or times["dispatch"] + times["join"] + times["longest"] > jobs
            or times["imbalance"] > times["longest"]):
        raise ValueError(f"{path} invalid timing for {row}")


def summarize(path: Path, signatures: dict[Group, Group]) -> list[list[str | int]]:
    groups: dict[Group, list[Row]] = defaultdict(list)
    with (gzip.open(path, "rt") if path.suffix == ".gz" else path.open()) as source:
        for row in csv.DictReader(source):
            key = tuple(row[k] for k in KEY)
            counts = tuple(row[k] for k in COUNTS)
            if signatures.setdefault(key[:4], counts) != counts:
                raise ValueError(f"{path} changed output or footprint for {key}")
            check_times(path, key, row)
            groups[key].append(row)

    expected = {"mix": 52, "spread": 24, "scale": 140, "sweep": 432}
    series = path.name.split(".")[0]
    if series.startswith("emission-"):
        expected[series] = 144
    if not groups or (series in expected and len(groups) != expected[series]):
        raise ValueError(f"{path} incomplete matrix")
    result: list[list[str | int]] = []
    for key, rows in sorted(groups.items()):
        if sorted(int(r["sample"]) for r in rows) != list(range(101)):
            raise ValueError(f"{path} missing or repeated trials for {key}")
        if (*key[:-1], "serial") not in groups:
            raise ValueError(f"{path} missing serial match for {key}")
        calls, = {int(r["calls"]) for r in rows}
        if calls and (key[-1] == "serial" or key[-2:] == ("1", "auto")):
            raise ValueError(f"{path} unexpected dispatch for {key}")
        if series.startswith("emission-") and key[-1] in ("forced", "auto"):
            front = groups[(*key[:-1], "front")]
            draws = int(rows[0]["draws"])
            split = (draws >= 2 if key[-1] == "forced"
                     else draws >= 16384 and int(key[-2]) >= 4)
            if calls != int(front[0]["calls"]) + 2 * split:
                raise ValueError(f"{path} unexpected emission dispatch count for {key}")
        startup, = {r["startup_ns"] for r in rows}
        values: list[str | int] = []
        enabled, = {int(r["compile_ns"]) > 0 for r in rows}
        if series.startswith("emission-") and enabled != (series == "emission-on"):
            raise ValueError(f"{path} unexpected timer setting")
        for k in TIMES:
            if k + "_ns" not in rows[0] or (not enabled and k not in ("cpu", "process")):
                values.extend(["NA"] * 3)
            else:
                values.extend(percentiles([int(r[k + "_ns"]) for r in rows]))
        result.append([path.name, *key, len(rows), *signatures[key[:4]], calls, startup, *values])
    return result


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("Usage: python3 tests/vrx_parallel.py FILE.csv [...]")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["source", *KEY, "samples", *COUNTS, "calls", "startup_ns",
                     *(f"{k}_{p}_ns" for k in TIMES for p in ("median", "p95", "p99"))])
    signatures: dict[Group, Group] = {}
    for name in sys.argv[1:]:
        writer.writerows(summarize(Path(name), signatures))
