"""Reconcile native work and independent timing domains before exporting results."""

import csv
import gzip
import sys
from pathlib import Path
from collections import defaultdict

from vrx_gpu_samples import BACKEND, COUNTS, Row, paired_frames
from vrx_gpu_scaling import CADENCE, LATENCY, MODES, SCENES, expected
from vrx_percentiles import percentiles

MIB = 1 << 20
ARENAS = ("vertex", "index", "storage")
CONFIG = ("scene", "policy", "groups", "staging_B", *(a + "_B" for a in ARENAS))
METRICS = (*COUNTS, "native_draws", "native_instances", "direct", "failures", "occupied_B",
           "high_B", "scratch_B", "repacked_B", *(a + "_used" for a in ARENAS),
           *(a + "_budget" for a in ARENAS))
CPU = ("reserve_ns", "fill_ns", "record_ns", "select_ns", "repack_ns", "compile_ns", *BACKEND)
NESTED = ("allocate_ns", "instance_ns", "copy_ns")
TIMES = (*CPU, *NESTED, "cpu_ns", "gpu_copy_ns", "gpu_ns", *LATENCY, *CADENCE)


def check(row: Row, mode: str) -> None:
    def val(key: str) -> int:
        return int(row[key])

    n, scene, policy = val("sample"), row["scene"], row["policy"]
    ref = n == -5
    cpu, wait, latency = val("cpu_ns"), val("completion_wait_ns"), val("latency_ns")
    if (row["mode"] != mode or min(map(val, TIMES)) < 0 or sum(map(val, CPU)) > cpu
            or sum(map(val, NESTED)) > val("compile_ns") or (n >= 0 and min(map(val, BACKEND)) == 0)):
        raise ValueError(f"Invalid stages {row}")
    if mode == "latency":
        if not wait or cpu + wait > latency or val("interval_ns"):
            raise ValueError(f"Invalid latency {row}")
    elif wait or latency or (n >= 0 and (val("interval_ns") < cpu or not val("end_interval_ns"))):
        raise ValueError(f"Invalid cadence {row}")
    size, groups = val("transfer_B"), val("groups")
    if bool(size) != bool(val("gpu_copy_ns")) or val("gpu_copy_ns") > val("gpu_ns"):
        raise ValueError(f"Invalid isolated timestamps {row}")
    cap = val("staging_B")
    if not val("occupied_B") <= val("high_B") <= cap:
        raise ValueError(f"Invalid source footprint {row}")
    direct = cap >= sum(val(a + "_B") for a in ARENAS)
    failures = draws = inputs = repacked = 0
    useful = transfer = size
    if scene in SCENES or scene == "grid":
        inputs = 4096 if scene == "grid" else 100000
        draws = inputs if ref or scene == "grid" else expected(scene, inputs)[0]
        static = policy == "static"
        requests = draws + (1 if static else 3 * groups)
        useful = transfer = inputs * (80 if static else 146)
        if policy == "conditional" and groups * 3 - 3 >= 64 and not ref:
            repacked = 130 * inputs
        copies = 1 if static else 3 if direct or repacked else 3 * groups
    elif scene == "volume":
        requests = copies = int(size > 0)
    elif scene == "budget":
        phase = n % 4
        failures = int(policy == "fixed" and phase != 0)
        direct = not failures
        requests, copies = 192, 3 if direct else 192
        useful = transfer = 5 * MIB // 2 if phase else 3 * MIB
        for i, a in enumerate(ARENAS, 1):
            demand = MIB if not phase else 2 * MIB if phase == i else MIB // 4
            quota = MIB if policy == "fixed" else demand
            if policy == "adaptive" and i == 3:
                quota = min(2 * MIB, cap - val("vertex_used") - val("index_used"))
            if val(a + "_used") != demand or val(a + "_budget") != quota:
                raise ValueError(f"Wrong demand or quota {row}")
    else:
        requests = groups
        if scene != "fragments":
            useful, transfer = 40960, 65536
        if scene in ("fragments", "interleaved") and not ref and (
                policy == "pack" or (policy == "conditional" and groups - 2 >= 64)):
            repacked = transfer
        copies = {"contiguous": 1, "sparse": groups}.get(scene, 2 if direct or repacked else groups)
    counts = dict(input=inputs, instances=inputs, native_instances=inputs, draws=draws, native_draws=draws,
                  requests=requests, copies=requests if ref else copies, useful_B=useful, transfer_B=transfer,
                  direct=int(direct), failures=failures, repacked_B=repacked,
                  scratch_B=16 * (requests - draws) if repacked else 0)
    used = sum(val(a + "_used") for a in ARENAS)
    if scene != "sparse" and used != transfer:
        raise ValueError(f"Unexpected gap {row}")
    if (any(val(a + "_used") > val(a + "_B") for a in ARENAS)
            or val("occupied_B") != (used if direct else val("high_B"))
            or val("occupied_B") < transfer + repacked):
        raise ValueError(f"Inconsistent budgets {row}")
    if any(val(k) != v for k, v in counts.items()):
        raise ValueError(f"Work mismatch {row} vs {counts}")


def matrix() -> set[tuple[str, ...]]:
    """Check all matches, including the three adjacent legal staging sizes."""
    keys = set()

    def add(scene: str, policy: str, groups: int, staging: int, vertex: int,
            index: int, storage: int, size: int | str) -> None:
        keys.add(tuple(map(str, (scene, policy, groups, staging, vertex, index, storage, size))))

    for scene in SCENES:
        for policy, size in (("full", 14600000), ("static", 8000000)):
            add(scene, policy, 1, 15*MIB, 6*MIB, MIB, 8*MIB, size)
    for mib in (0, 1, 4, 16, 32, 64):
        add("volume", "shared", 1, 64*MIB, MIB, MIB, 64*MIB, mib*MIB)
    v, i, s = 256*1024, 64*1024, 512*1024
    threshold = v + i + s
    for scene in ("contiguous", "interleaved", "sparse", "grid"):
        for groups in ((4, 64, 1024) if scene == "grid" else (8192,)):
            size = 598016 if scene == "grid" else 65536
            for delta in (-256, 0, 256):
                add(scene, "shared" if delta < 0 else "direct", groups, threshold+delta, v, i, s, size)
            for policy in ("direct", "bulk"):
                add(scene, policy, groups, MIB, v, i, s, size)
            for policy in ("shared", "conditional"):
                add(scene, policy, groups, 2*MIB, v, 2*MIB, s, size)
    for size in (65536, MIB, 8*MIB):
        for groups in (4, 16, 64, 128, 1024):
            for policy in ("shared", "pack", "conditional"):
                add("fragments", policy, groups, 16*MIB, 8*MIB, MIB, 8*MIB, size)
    for policy in ("fixed", "adaptive"):
        add("budget", policy, 192, 3*MIB, 2*MIB, 2*MIB, 2*MIB, "")
    return keys


def setup(path: Path) -> Row:
    result: Row = {}
    for line in path.read_text().splitlines():
        if line.startswith(("setup_ns=", "initial_regions=")):
            result.update(dict(item.split("=", 1) for item in line.split()))
    if (result["bytes"] != "6600000" or result["initial_regions"] != "2"
            or min(map(int, result.values())) <= 0):
        raise ValueError(f"Invalid initialization {result}")
    return result


def summarize(directory: Path, paths: list[Path]) -> None:
    devices: set[str] = set()
    signatures: dict[tuple[str, ...], tuple[str, ...]] = {}
    tags = ("run", "mode", *CONFIG)
    with gzip.open(directory / "samples.csv.gz", "wt", newline="") as raw, \
            (directory / "percentiles.csv").open("w", newline="") as summary, \
            (directory / "setup.csv").open("w", newline="") as initial:
        samples = csv.writer(raw, lineterminator="\n")
        stats = csv.writer(summary, lineterminator="\n")
        cold = csv.writer(initial, lineterminator="\n")
        samples.writerow([*tags, "sample", "frame", *METRICS, *TIMES])
        stats.writerow([*tags, "samples", *METRICS, "failure_count", "unused_mean_B", "staging_peak_pct",
                        *(f"{t[:-3]}_{p}_ns" for t in TIMES for p in ("median", "p95", "p99")),
                        "submitted_fps", "completed_fps", "copy_GB_s", "completed_GB_s",
                        "spikes_2x", "worst_ns"])
        for index, (mode, path) in enumerate(zip(MODES, paths, strict=True)):
            run = 1 + index // 2
            device, frames = paired_frames(path)
            devices.add(device)
            if len(devices) != 1:
                raise ValueError("Device changed")
            init = setup(path)
            if not index:
                cold.writerow(["device", "run", "mode", *init])
            cold.writerow([device, run, mode, *init.values()])
            groups: dict[tuple[str, ...], list[Row]] = defaultdict(list)
            for row in frames:
                check(row, mode)
                key = (*(row[c] for c in CONFIG), row["transfer_B"] if row["scene"] != "budget" else "")
                groups[key].append(row)
            if groups.keys() != matrix():
                raise ValueError(f"Unexpected or missing groups {groups.keys() ^ matrix()}")
            for key, group in groups.items():
                if [int(r["sample"]) for r in group] != list(range(-5, 101)):
                    raise ValueError(f"Incomplete group {key}")
                measured = group[5:]
                missing = set(CADENCE if mode == "latency" else LATENCY)
                if key[-1] == "0":
                    missing.add("gpu_copy_ns")
                for row in measured:
                    signature = tuple(row[m] for m in METRICS)
                    ident = (*key, row["sample"] if key[0] == "budget" else "")
                    if signatures.setdefault(ident, signature) != signature:
                        raise ValueError(f"Work changed {ident}")
                    samples.writerow([run, mode, *key[:-1], row["sample"], row["frame"], *signature,
                                      *("NA" if t in missing else row[t] for t in TIMES)])

                def series(field: str) -> list[int]:
                    return [int(r[field]) for r in measured]

                def rate(t: str, amount: int) -> str:
                    return "NA" if t in missing else f"{amount / sum(series(t)):.4f}"

                total = sum(series("transfer_B"))
                elapsed = series("latency_ns" if mode == "latency" else "end_interval_ns")
                limit = 2 * percentiles(elapsed)[0]
                cap = int(group[0]["staging_B"])
                stats.writerow([run, mode, *key[:-1], len(measured),
                                *(max(series(m)) for m in METRICS), sum(series("failures")),
                                round(cap - sum(series("occupied_B")) / len(measured)),
                                round(100 * max(series("occupied_B")) / cap, 4),
                                *(v for t in TIMES for v in (["NA"] * 3 if t in missing else list(map(str, percentiles(series(t)))))),
                                *(rate(t, 10**9 * len(measured)) for t in CADENCE),
                                rate("gpu_copy_ns", total), rate("end_interval_ns", total),
                                sum(v > limit for v in elapsed), max(elapsed)])
            print(device, mode, run, len(groups), file=sys.stderr)


if __name__ == "__main__":
    summarize(Path(sys.argv[1]), list(map(Path, sys.argv[2:])))
