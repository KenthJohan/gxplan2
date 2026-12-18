"""Compare adjacent explicit and managed ends on the same renderer."""
import csv
import gzip
import sys
from pathlib import Path
from typing import Iterator

from samples import WARM, require, numbers

N = 1500
TOTAL = WARM + 2 * N


def summary(lines: Iterator[str]) -> Iterator[dict[str, str | int]]:
    images: list[str] = []
    device = ""
    for run, first in enumerate((0, 3, 4, 4, 3)):
        reference = run == 0
        name = "0-1-2-0" if reference else f"1-{run}-2-{first}"
        require(next(lines) == f"case={name}", name)
        adapter = next(lines)
        device = device or adapter
        require(device.startswith("timestamp_device=") and adapter == device, name)
        crc = [next(lines) for _ in range(3)]
        images = images or crc
        require(crc == images and all(c.startswith("crc=") for c in crc), name)
        setup = numbers(next(lines))
        require(setup["steady_calls"] == 0, name)
        frames = [numbers(next(lines)) for _ in range(TOTAL)]
        for k, row in enumerate(frames, 1):
            row.update(numbers(next(lines)))
            require(row["frame"] == row["gpu_frame"] == k, name)
            require(row["native_instances"] == 10000, name)
            require(row["native_draws"] == row["draws"] == (10000 if reference else 256), name)
            require(row["regions"] == (3 if reference else 1), name)
            require(row["bytes"] == (1460000 if reference else 800000), name)
            row["before_end"] = row["begin_ns"] + row["pack_ns"] + row["record_ns"]
            row["end"] = row["compile_ns"] + row["submit_ns"]
            require(row["before_end"] + row["end"] <= row["wall_ns"], name)
            require(row["gpu_ns"] > 0 and row["cpu_ns"] > 0, name)
        if reference:
            continue
        for offset in (0, 1):
            # Frame 1 uses the initial setting. Five warm frames invert it.
            managed = (first == 4) ^ bool((WARM + offset) % 2)
            result: dict[str, str | int] = dict(run=run, offset=offset,
                api="managed" if managed else "explicit", n=N // 2)
            for key in ("before_end", "end", "wall_ns", "cpu_ns", "gpu_ns", "latency_ns"):
                start = WARM + (N if key == "latency_ns" else 0)
                values = sorted(r[key] for r in frames[start+offset:start+N:2])
                for p in (50, 95, 99):
                    result[f"{key}_p{p}"] = values[(p * len(values) + 99) // 100 - 1]
            yield result
    require(next(lines, "") == "", "extra records")


if __name__ == "__main__":
    with gzip.open(Path(sys.argv[1]) / "samples.log.gz", "rt") as source:
        rows = list(summary((line.rstrip() for line in source)))
    writer = csv.DictWriter(sys.stdout, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
