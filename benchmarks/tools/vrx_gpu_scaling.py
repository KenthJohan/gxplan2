"""Reconcile logical scenes, T2, Vulkan counters and independent frame clocks."""

import csv
from collections import defaultdict
from functools import cache
from pathlib import Path
import sys

from vrx_gpu_samples import BACKEND, COUNTS, Row, paired_frames
from vrx_percentiles import percentiles

SCENES = ("identical", "unique", "materials", "mixed", "phases")
SIZES = (1000, 10000, 50000, 100000)
MODES = ("latency", "throughput", "throughput", "latency")
SIGNATURE = (*COUNTS, "materials", "samplers", "native_draws", "native_instances")
STAGES = ("prepare_ns", "record_ns", "compile_ns", *BACKEND)
LATENCY = ("completion_wait_ns", "latency_ns")
CADENCE = ("interval_ns", "end_interval_ns")
TIMES = (*STAGES, "cpu_ns", "gpu_ns", *LATENCY, *CADENCE)
Key = tuple[str, int]


@cache
def expected(scene: str, inputs: int) -> tuple[int, int]:
    if scene in ("materials", "mixed"):
        # Independent stable material order, then count adjacent mesh runs.
        runs = [0] * 256
        last = [-1] * 256
        for j in range(inputs):
            material = (j * 2654435761 >> 24) % 256
            mesh = j if scene == "mixed" and j % 10 == 9 else 0
            runs[material] += last[material] != mesh
            last[material] = mesh
        return sum(runs), sum(bool(r) for r in runs)
    return {"unique": inputs, "identical": 1, "phases": 4}[scene], 1


def check(row: Row, mode: str) -> None:
    inputs, n = int(row["input"]), int(row["sample"])
    draws, states = expected(row["scene"], inputs)
    if n == -5:
        draws = inputs
    counts = dict(draws=draws, native_draws=draws, instances=inputs, native_instances=inputs,
                  requests=draws + 3, copies=inputs + 3 if n == -5 else 3,
                  useful_B=146 * inputs, transfer_B=146 * inputs, t1_B=80 * inputs,
                  materials=states, samplers=states)
    if row["mode"] != mode or any(int(row[k]) != v for k, v in counts.items()):
        raise ValueError(f"Unexpected work for {mode} frame {row}")
    cpu = int(row["cpu_ns"])
    stages = [int(row[t]) for t in STAGES]
    if min(stages) < 0 or sum(stages) > cpu or (n >= 0 and min(stages) == 0):
        raise ValueError(f"Missing or overlapping CPU timings in {row}")
    wait, latency = (int(row[t]) for t in LATENCY)
    if mode == "latency":
        if wait <= 0 or cpu + wait > latency or int(row["interval_ns"]):
            raise ValueError(f"Invalid fence latency in {row}")
    elif wait or latency or (n >= 0 and (int(row["interval_ns"]) < cpu or int(row["end_interval_ns"]) <= 0)):
        raise ValueError(f"Invalid steady-state interval in {row}")


def summarize(directory: Path, paths: list[Path]) -> None:
    signatures: dict[Key, tuple[str, ...]] = {}
    devices = set()
    with (directory / "samples.csv").open("w", newline="") as raw, \
            (directory / "percentiles.csv").open("w", newline="") as summary:
        samples = csv.writer(raw, lineterminator="\n")
        stats = csv.writer(summary, lineterminator="\n")
        samples.writerow(["run", "mode", "scene", "sample", "frame", *SIGNATURE, *TIMES])
        stats.writerow(["run", "mode", "scene", "samples", *SIGNATURE,
                        *(f"{t[:-3]}_{p}_ns" for t in TIMES for p in ("median", "p95", "p99")),
                        "submitted_fps", "completed_fps"])
        for index, (mode, path) in enumerate(zip(MODES, paths, strict=True)):
            run = 1 + index // 2
            device, _, frames = paired_frames(path)
            devices.add(device)
            if len(devices) != 1:
                raise ValueError(f"Device changed across runs: {devices}")
            print(f"GPU scaling {mode} run {run} on {device}", file=sys.stderr)
            groups: dict[Key, list[Row]] = defaultdict(list)
            for row in frames:
                key = row["scene"], int(row["input"])
                check(row, mode)
                groups[key].append(row)
            if set(groups) != {(s, n) for s in SCENES for n in SIZES}:
                raise ValueError(f"Unexpected scaling groups in {path}")
            missing = CADENCE if mode == "latency" else LATENCY
            for key, group in groups.items():
                if [int(r["sample"]) for r in group] != list(range(-5, 101)):
                    raise ValueError(f"Missing or repeated frames for {key}")
                measured = group[5:]
                for row in measured:
                    counts = tuple(row[c] for c in SIGNATURE)
                    if signatures.setdefault(key, counts) != counts:
                        raise ValueError(f"Work or footprint changed for {key}")
                    samples.writerow([run, mode, key[0], row["sample"], row["frame"], *counts,
                                      *("NA" if t in missing else row[t] for t in TIMES)])
                rates = ["NA" if t in missing else f"{1e9 * len(measured) / sum(int(r[t]) for r in measured):.3f}"
                         for t in CADENCE]
                stats.writerow([run, mode, key[0], len(measured), *signatures[key],
                                *(v for t in TIMES for v in
                                  (("NA",) * 3 if t in missing else percentiles([int(r[t]) for r in measured]))),
                                *rates])


if __name__ == "__main__":
    if len(sys.argv) != 6:
        sys.exit("Usage: python3 benchmarks/tools/vrx_gpu_scaling.py DIR LATENCY1 THROUGHPUT1 THROUGHPUT2 LATENCY2")
    summarize(Path(sys.argv[1]), list(map(Path, sys.argv[2:])))
