"""Check both replay orders, including transitions and post-idle snapshots."""
import csv
import os
import gzip
import io
import sys
from pathlib import Path

from vrx_gpu_replay import KEY, STATES, matrix, verify
from vrx_gpu_samples import Row, paired_frames


def records(path: Path, tag: str) -> list[Row]:
    return [dict(field.split("=", 1) for field in line.split())
            for line in path.read_text().splitlines() if line.startswith(tag + "=")]


def collect(directory: Path) -> None:
    devices = set()
    rows: list[Row] = []
    controls: list[Row] = []
    teardown: list[Row] = []
    with (directory / "churn.csv").open() as source:
        submitted = 0
        for j, trial in zip(range(60), csv.DictReader(source), strict=True):
            n = 64 if j % 3 == 2 else 16384
            if (int(trial["generation"]) != j or int(trial["slot"]) != submitted % 3
                    or int(trial["submitted"]) != (j % 5 != 3) or int(trial["draws"]) != n
                    or int(trial["staging_B"]) != 80 * n or int(trial["t1_B"]) != 80 * n
                    or int(trial["capacity_B"]) < int(trial["t2_B"])):
                raise ValueError(trial)
            submitted += int(trial["submitted"])
    for reverse, order in enumerate(("ascending", "descending")):
        path = directory / (order + ".log")
        device, _, frames = paired_frames(path)
        devices.add(device)
        for stage, record in zip(("vrx", "resources", "device"), records(path, "teardown"), strict=True):
            if record["teardown"] != stage or int(record["rss_B"]) <= 0:
                raise ValueError(record)
            teardown.append(dict(order=order, **record))
        cycles = records(path, "cycle")
        for i, control in zip(range(2), cycles, strict=True):
            if (int(control["cycle"]) != (i ^ reverse) or int(control["addresses"]) < 1
                    or control["submissions"] != "48" or control["bytes"] != "1048576"):
                raise ValueError(control)
            controls.append(dict(order=order, **control))
        snapshots = iter(records(path, "memory"))
        initial = next(snapshots)
        if initial["memory"] != "0" or initial["idle"] != "1":
            raise ValueError(initial)
        rows.append(dict(order=order, **initial))
        slots = [0, 0, 0]
        groups = [key for key in matrix(bool(reverse), True) if key[0] in STATES]
        if "VRX_INTEGRATED" in os.environ:
            groups = [key for key in groups if key[2] == "100000"] * 8
        expected = ((key, k) for key in groups for k in range(-5, 11))
        for (group, sample), frame in zip(expected, frames, strict=True):
            verify(frame, "throughput", False)
            n = int(frame["input"])
            if (tuple(frame[k] for k in KEY) != group or int(frame["sample"]) != sample
                    or int(frame["high_B"]) != 7 * 2**20 + 80 * n
                    or int(frame["occupied_B"]) != 146 * n):
                raise ValueError(frame)
            slot = (int(frame["frame"]) - 1) % len(slots)
            slots[slot] = 146 * n
            for idle in range(1 + (sample == 10)):
                snap = next(snapshots)
                if (snap["memory"] != frame["frame"] or int(snap["slot"]) != slot
                        or int(snap["idle"]) != idle or int(snap["capacity_B"]) < int(frame["t2_B"])
                        or not 0 < int(snap["render_handles"]) <= int(snap["allocated"])
                        or not 0 < int(snap["live"]) <= int(snap["peak"]) <= int(snap["allocated"])):
                    raise ValueError(snap)
                rows.append(dict(order=order, **snap, **frame, all_occupied_B=str(sum(slots)),
                                 all_capacity_B=str(len(slots) * int(frame["staging_B"]))))
        if list(snapshots) or len(devices) != 1:
            raise ValueError(path)
    with gzip.GzipFile(directory / "samples.csv.gz", "wb", mtime=0) as raw:
        with io.TextIOWrapper(raw, newline="") as stream:
            writer = csv.DictWriter(stream, list(rows[1]), lineterminator="\n")
            writer.writeheader()
            writer.writerows(rows)
    for name, table in (("cycling", controls), ("teardown", teardown)):
        with (directory / f"{name}.csv").open("w", newline="") as out:
            writer = csv.DictWriter(out, list(table[0]), lineterminator="\n")
            writer.writeheader()
            writer.writerows(table)


if __name__ == "__main__":
    collect(Path(sys.argv[1]))
