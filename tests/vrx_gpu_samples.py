"""Pair Vulkan command-buffer timestamps with offscreen control frames."""

import csv
from collections import defaultdict
from pathlib import Path
import sys

from vrx_percentiles import percentiles

SCENES = {"unique", "batched", "phases", "uploads", "fragmented", "interleaved",
          "no_copy", "1MiB", "4MiB", "16MiB", "32MiB", "64MiB"}
TIMES = ("compile_ns", "cpu_ns", "gpu_ns")
COUNTS = ("input", "draws", "instances", "requests", "copies", "useful_B",
          "transfer_B", "peak_B", "t1_B", "t2_B")
Row = dict[str, str]


def parse(path: Path) -> tuple[str, dict[str, list[Row]]]:
    devices: list[str] = []
    frames: dict[int, Row] = {}
    timestamps: dict[int, Row] = {}
    for line in path.read_text().splitlines():
        if line.startswith("timestamp_device="):
            devices.append(line.split("=", 1)[1])
        elif line.startswith(("frame=", "gpu_frame=")):
            fields = dict(item.split("=", 1) for item in line.split())
            key = "frame" if "frame" in fields else "gpu_frame"
            target = frames if key == "frame" else timestamps
            number = int(fields[key])
            if number in target:
                raise ValueError(f"{path} repeated {key} {number}")
            target[number] = fields
    device, = devices
    if frames.keys() != timestamps.keys() or set(frames) != set(range(1, len(frames) + 1)):
        raise ValueError(f"{path} has unpaired timestamps")
    groups: dict[str, list[Row]] = defaultdict(list)
    for number, row in frames.items():
        row["gpu_ns"] = timestamps[number]["gpu_ns"]
        if min(int(row[t]) for t in TIMES) <= 0 or int(row["compile_ns"]) > int(row["cpu_ns"]):
            raise ValueError(f"{path} invalid timing for frame {number}")
        groups[row["scene"]].append(row)
    if set(groups) != SCENES:
        raise ValueError(f"{path} has unexpected scenes")
    for scene, rows in groups.items():
        if [int(r["sample"]) for r in rows] != list(range(-5, 101)):
            raise ValueError(f"{path} missing or repeated frames for {scene}")
    return device, groups


def summarize(directory: Path, paths: list[Path]) -> None:
    signatures: dict[str, tuple[str, ...]] = {}
    with (directory / "samples.csv").open("w", newline="") as raw, \
            (directory / "percentiles.csv").open("w", newline="") as summary:
        samples = csv.writer(raw, lineterminator="\n")
        stats = csv.writer(summary, lineterminator="\n")
        samples.writerow(["run", "scene", "sample", "frame", *COUNTS, *TIMES])
        stats.writerow(["run", "scene", "samples", *COUNTS,
                        *(f"{t[:-3]}_{p}_ns" for t in TIMES for p in ("median", "p95", "p99"))])
        for run, path in enumerate(paths, 1):
            device, groups = parse(path)
            print(f"GPU control run {run} on {device}", file=sys.stderr)
            for scene, rows in groups.items():
                measured = rows[5:]  # Omit two verification frames and three warm-ups.
                for row in measured:
                    counts = tuple(row[c] for c in COUNTS)
                    if signatures.setdefault(scene, (device, *counts)) != (device, *counts):
                        raise ValueError(f"{path} device or workload changed for {scene}")
                    samples.writerow([run, scene, row["sample"], row["frame"], *counts,
                                      *(row[t] for t in TIMES)])
                stats.writerow([run, scene, len(measured), *signatures[scene][1:],
                                *(v for t in TIMES for v in percentiles([int(r[t]) for r in measured]))])


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit("Usage: python3 tests/vrx_gpu_samples.py OUTPUT_DIR RUN1.log RUN2.log")
    summarize(Path(sys.argv[1]), list(map(Path, sys.argv[2:])))
