"""Pair adjacent runs from the checked addressing summary, preserving counter settings."""
import csv
import gzip
import io
from pathlib import Path
from statistics import median
import sys
from typing import Iterator

from integrated import report
from samples import require


def paired(summary: bytes) -> Iterator[dict[str, str | int | float]]:
    rows = iter(csv.DictReader(io.StringIO(summary.decode())))
    groups: dict[tuple[str, ...], list[tuple[dict[str, str], dict[str, str]]]] = {}
    for a in rows:
        b = next(rows)
        key = ("api", "scene", "layout", "phase")
        for field in (*key, "run", "n", "device", "breakdown", "vk_vertex", "t1_B_p50", "t2_B_p50"):
            require(a[field] == b[field], f"unmatched {field}")
        pairs = groups.setdefault(tuple(a[k] for k in key), [])
        require(int(a["run"]) == len(pairs) + 1, "repeat order")
        control, trial = (a, b) if len(pairs) % 2 == 0 else (b, a)
        require(control["variant"] == "slices" and trial["variant"] == "first-index", "replay order")
        for row in (control, trial):
            row["process_ns"] = str(int(row["window_cpu"]) / int(row["n"]))
        pairs.append((control, trial))
    require(len(groups) == 20, "incomplete addressing matrix")
    for (api, scene, layout, phase), pairs in groups.items():
        require(len(pairs) == 4, "incomplete repeats")
        result: dict[str, str | int | float] = dict(
            api=api, scene=scene, layout=layout, counter="on" if phase == "time" else "off",
            slice_binds=pairs[0][0]["vk_index"], first_binds=pairs[0][1]["vk_index"])
        for metric in ("replay", "wall", "wall_minus_replay", "prepare", "validation", "pack", "compile",
                       "wait", "cpu", "gpu", "process", "latency", "fps"):
            field = {"process": "process_ns", "latency": "latency_ns_p99", "fps": "fps"}.get(
                metric, metric + "_ns_p50")
            unit = 1 if metric == "fps" else 1000
            name = {"fps": "fps", "latency": "p99_us"}.get(metric, metric + "_us")
            baseline = [float(a[field]) for a, _ in pairs]
            candidate = [float(b[field]) for _, b in pairs]
            delta = [y - x for x, y in zip(baseline, candidate)]
            for label, series in (("slice", baseline), ("first", candidate), ("delta", delta)):
                result[f"{name}_{label}"] = round(median(series) / unit, 4)
            result[f"{name}_wins"] = sum(d > 0 if metric == "fps" else d < 0 for d in delta)
        yield result


if __name__ == "__main__":
    samples = (Path(sys.argv[1]) / "samples.log.gz").read_bytes()
    rows = list(paired(report("addressing", gzip.decompress(samples))))
    writer = csv.DictWriter(sys.stdout, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
