"""Check dispatch decisions, matched work, simulation progress and GPU cadence."""

import csv
import os
import gzip
import sys
from collections import defaultdict
from pathlib import Path
from vrx_gpu_samples import paired_frames
from vrx_gpu_scaling import check, SIGNATURE, STAGES, CADENCE
from vrx_parallel import check_times, Group, Row, TIMES, COUNTS
from vrx_percentiles import percentiles

INTEGRATED = "VRX_INTEGRATED" in os.environ
RUNS = ("idle-1", "busy-1", "busy-2", "idle-2")
RANKS = ("median", "p95", "p99")
CPU_KEY = ("scene", "input", "phases", "workers", "delay_ns", "strategy")
CPU_TIMES = tuple(t + "_ns" for t in (*TIMES, "workers", "estimate"))
GPU_TIMES = (*STAGES, "cpu_ns", "gpu_ns", *CADENCE)


def ranks(rows: list[Row], fields: tuple[str, ...]) -> list[int]:
    return [v for k in fields for v in percentiles([int(r[k]) for r in rows])]


def cpu(directory: Path) -> None:
    signatures: dict[Group, Group] = {}
    matrix: set[Group] = set()
    fixed = (*COUNTS, "instances", "calls", "estimate", "split")
    with (directory / "percentiles.csv").open("w") as out:
        writer = csv.writer(out, lineterminator="\n")
        writer.writerow(["run", *CPU_KEY, "samples", *fixed,
                         *(f"{t[:-3]}_{p}_ns" for t in CPU_TIMES for p in RANKS)])
        for label in RUNS:
            path = directory / f"{label}.csv.gz"
            groups: dict[Group, list[Row]] = defaultdict(list)
            with gzip.open(path, "rt") as source:
                for row in csv.DictReader(source):
                    key = tuple(row[k] for k in CPU_KEY)
                    check_times(path, key, row)
                    counts = tuple(row[k] for k in (*COUNTS, "instances"))
                    if signatures.setdefault(key[:3], counts) != counts:
                        raise ValueError(f"{path} changed work for {key}")
                    if (int(row["dispatch_ns"]) < int(row["calls"]) * int(row["delay_ns"])
                            or int(row["estimate_ns"]) > int(row["emit_ns"])):
                        raise ValueError(f"{path} invalid scheduling costs for {key}")
                    groups[key].append(row)
            if INTEGRATED:
                delays = ("20000", "0") if label.endswith("2") else ("0", "20000")
                if tuple(dict.fromkeys(k[4] for k in groups)) != delays or groups.keys() != {
                        ("random", "16384", "4", "4", d, s)
                        for d in delays for s in ("serial", "auto", "all")}:
                    raise ValueError(f"Unexpected crossover in {label}")
            if len(groups) != (6 if INTEGRATED else 316) or (matrix and matrix != groups.keys()):
                raise ValueError(f"{path} incomplete scheduling sweep")
            matrix = set(groups)
            for key, rows in groups.items():
                scene, size, phases, workers, delay, strategy = key
                trials = 501 if scene == "random" and size in ("16383", "16384") else 101
                if [int(r["sample"]) for r in rows] != list(range(trials)):
                    raise ValueError(f"{path} lost or repeated sample for {key}")
                values, = {tuple(r[k] for k in fixed) for r in rows}
                draws, calls, estimate, split = (int(rows[0][k]) for k in ("draws", "calls", "estimate", "split"))
                expected = strategy in ("forced", "all") or (
                    strategy == "auto" and int(workers) >= 4 and draws >= 16384)
                if strategy in ("complexity", "bytes"):
                    factor = (3 if scene == "fragmented" else 1) if strategy == "complexity" else (
                        60 if scene == "fragmented" else 68)
                    if estimate != draws * factor:
                        raise ValueError(f"{path} unexpected estimate for {key}")
                    expected = estimate >= (16384 if strategy == "complexity" else 524288)
                if split != expected or (strategy == "serial" and calls):
                    raise ValueError(f"{path} incorrect dispatch for {key}")
                n = int(size)
                if scene == "skew":
                    outside = 5000 if workers == "2" else 7500
                else:
                    stripes = min(int(phases), int(workers))
                    outside = n - (n + stripes - 1) // stripes
                expected_calls = 2 * split
                if strategy == "all":
                    expected_calls += 2 + 2 * (int(phases) > 1)
                elif strategy != "serial":
                    expected_calls += 2 * (n >= 16384) + (outside >= 8192) + (outside >= 49152)
                if calls != expected_calls:
                    raise ValueError(f"{path} incorrect stage count for {key}")
                writer.writerow([label, *key, trials, *values, *ranks(rows, CPU_TIMES)])


def ticks(directory: Path, label: str) -> list[tuple[int, int]]:
    result = []
    end = 0
    with gzip.open(directory / f"ticks-{label}.csv.gz", "rt") as source:
        for i, row in enumerate(csv.DictReader(source)):
            start, duration = int(row["start_ns"]), int(row["tick_ns"])
            if int(row["sample"]) != i or start < end or duration <= 0:
                raise ValueError(f"Invalid Flecs sample {row}")
            end = start + duration
            result.append((start, duration))
    if len(result) < 101:
        raise ValueError(f"Insufficient ticks during {label}")
    return result


def gpu(directory: Path) -> None:
    devices = set()
    signatures: dict[str, Group] = {}
    with gzip.open(directory / "frames.csv.gz", "wt") as raw, (directory / "percentiles.csv").open("w") as out:
        samples = csv.writer(raw, lineterminator="\n")
        writer = csv.writer(out, lineterminator="\n")
        samples.writerow(["run", "scene", "strategy", "sample", "frame", "submitted_ns", *SIGNATURE, *GPU_TIMES])
        writer.writerow(["run", "scene", "strategy", "samples", *SIGNATURE,
                         *(f"{t[:-3]}_{p}_ns" for t in GPU_TIMES for p in RANKS),
                         "completed_fps", "ticks", "ticks_per_second", *(f"tick_{p}_ns" for p in RANKS)])
        for label in RUNS:
            device, _, frames = paired_frames(directory / f"{label}.log")
            devices.add(device)
            print(label, device, file=sys.stderr)
            steps = ticks(directory, label) if label.startswith("busy") else []
            groups: dict[Group, list[Row]] = defaultdict(list)
            for row in frames:
                check(row, "throughput")
                groups[row["scene"], row["strategy"]].append(row)
            policies = ("serial", "two", "four", "eight") if INTEGRATED else ("serial", "auto", "front", "restricted")
            if tuple(dict.fromkeys(k[1] for k in groups)) != policies[::(-1 if label.endswith("2") else 1)]:
                raise ValueError(f"Unexpected policy order in {label}")
            if len(devices) != 1 or groups.keys() != {
                    (s, p) for s in ("phases", "mixed", "unique") for p in policies}:
                raise ValueError(f"Unexpected GPU series in {label}")
            for (scene, strategy), group in groups.items():
                if [int(r["sample"]) for r in group] != list(range(-5, 101)):
                    raise ValueError(f"Lost frames in {label}")
                rows = group[5:]
                for r in rows:
                    counts = tuple(r[k] for k in SIGNATURE)
                    if signatures.setdefault(scene, counts) != counts or int(r["input"]) != 100000:
                        raise ValueError(f"GPU work changed for {scene}")
                    samples.writerow([label, scene, strategy, r["sample"], r["frame"], r["submitted_ns"],
                                      *counts, *(r[t] for t in GPU_TIMES)])
                start, end = int(group[4]["submitted_ns"]), int(rows[-1]["submitted_ns"])
                durations = [dt for t, dt in steps if start <= t and t + dt <= end]
                if end <= start or (steps and len(durations) < 101):
                    raise ValueError(f"Invalid overlap with {scene} in {label}")
                fps = len(rows) * 1e9 / sum(int(r["end_interval_ns"]) for r in rows)
                writer.writerow([label, scene, strategy, len(rows), *signatures[scene], *ranks(rows, GPU_TIMES),
                                 f"{fps:.2f}", len(durations), f"{len(durations)*1e9/(end-start):.1f}" if steps else "NA",
                                 *(percentiles(durations) if steps else ("NA",) * 3)])


def summarize(directory: Path, frames: bool) -> None:
    (gpu if frames else cpu)(directory)
    with (directory / "simulation.csv").open("w") as out:
        writer = csv.writer(out, lineterminator="\n")
        writer.writerow(["run", "ticks", "ticks_per_second", *(f"tick_{p}_ns" for p in RANKS)])
        for label in ("alone-1", "busy-1", "busy-2", "alone-2"):
            steps = ticks(directory, label)
            span = sum(steps[-1]) - steps[0][0]
            writer.writerow([label, len(steps), f"{len(steps)*1e9/span:.1f}", *percentiles([v for _, v in steps])])


if __name__ == "__main__":
    summarize(Path(sys.argv[1]), sys.argv[2:] == ["--gpu"])
