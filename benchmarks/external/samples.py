"""Verify every render and regenerate the 6I summary from the raw log."""
import csv
import gzip
import sys
from pathlib import Path
from typing import Iterator

SCENES = ("repeated", "unique", "materials", "asteroids", "ui")
APIS = ("vrx", "sdl", "bgfx", "explicit", "managed", "vulkan")
MODES = ("matched", "resident", "automatic", "binned")
GEOMETRY = (660000, 660000, 660000, 66000, 68)
WARM, N = 5, 101
TOTAL = WARM + 2 * N


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ValueError(message)


def numbers(line: str) -> dict[str, int]:
    fields = line.split()
    row = {k: int(v) for k, v in (field.split("=") for field in fields)}
    require(len(fields) == len(row), "duplicate sample field")
    return row


def cases(binned: bool) -> Iterator[tuple[int, int, int, int]]:
    for mode in ((0, 2, 1, 3) if binned else (0, 2, 1)):
        for run in (1, 2):
            for scene in ((2, 3) if mode == 3 else range(5)):
                order = (0, 1, 2) if run == 1 else (2, 1, 0)
                for api in ((0,) if mode >= 2 else order):
                    yield mode, run, scene, api


def ownership_cases(rotated: bool = False) -> Iterator[tuple[int, int, int, int]]:
    orders = [(0, 3, 4), (4, 3, 0)]
    if rotated:
        orders += [(3, 4, 0), (0, 4, 3), (3, 0, 4), (4, 0, 3)]
    else:
        orders *= 2
    for mode in (0, 1):
        for run, order in enumerate(orders, 1):
            for scene in ((1, 2) if rotated else range(5)):
                for api in order:
                    yield mode, run, scene, api


def pair_frames(lines: Iterator[str], name: str, total: int, n: int = N) -> list[dict[str, int]]:
    frames = [numbers(next(lines, "")) for _ in range(total)]
    for k, row in enumerate(frames, 1):
        gpu = numbers(next(lines, ""))
        label = f"{name} frame {k}"
        require(row.get("frame") == gpu.get("gpu_frame") == k and
                row.keys().isdisjoint(gpu), label)
        row.update(gpu)
        stages = ("begin", "pack", "record", "compile", "submit")
        require(sum(row[key + "_ns"] for key in stages) <= row["wall_ns"], label)
        require(min(row[key + "_ns"] for key in ("cpu", "gpu", "wall", "end_interval")) > 0, label)
        if k == 1 or k > WARM + n:
            require(row["latency_ns"] >= row["wall_ns"], label)
        else:
            require(row["latency_ns"] == 0, label)
    return frames


def check_frames(lines: Iterator[str], name: str, mode: int, scene: int, api: int,
                 total: int = TOTAL) -> list[dict[str, int]]:
    frames = pair_frames(lines, name, total)
    count = 50000 if scene == 3 else 10000
    geometry = GEOMETRY[scene]
    size = count * 80 + (0 if mode in (1, 3) else geometry)
    for k, row in enumerate(frames, 1):
        label = f"{name} frame {k}"
        require(row["native_instances"] == count, label)
        draws = count
        if mode:
            # The last mesh wraps to zero after half of each update cycle.
            extra = int(api in (0, 3, 4) and mode != 3 and k % 100 >= 50)
            draws = (1, 10000, 256, 1000 + extra, 10000)[scene]
        require(row["draws"] == row["native_draws"] == draws, label)
        require(row["regions"] == (1 if mode in (1, 3) else 3), label)
        require(row["bytes"] == size, label)
    return frames


def statistics(frames: list[dict[str, int]], setup: dict[str, int], mode: int,
               run: int, scene: int, api: int) -> dict[str, str | int]:
    count = frames[0]["native_instances"]
    size = frames[0]["bytes"]
    geometry = GEOMETRY[scene]
    continuous = frames[WARM:WARM + N]
    serial = frames[WARM + N:]
    result: dict[str, str | int] = dict(
        scene=SCENES[scene], mode=MODES[mode], api=APIS[api], run=run,
        n=N, cold_latency_ns=frames[0]["latency_ns"], **setup,
        instances=count, regions=continuous[0]["regions"], bytes=size,
        resident_geometry_B=geometry if mode in (1, 3) else 0,
        fps=round(N * 1e9 / sum(r["end_interval_ns"] for r in continuous)),
    )
    for field in ("draws", "prepare_ns", "prepare_cpu_ns", "begin_ns", "pack_ns",
                  "record_ns", "compile_ns", "submit_ns", "wall_ns", "cpu_ns",
                  "gpu_ns", "end_interval_ns", "latency_ns", "t1_B", "t2_B", "peak_B"):
        values = sorted(r[field] for r in (serial if field == "latency_ns" else continuous))
        for p in (50, 95, 99):
            result[f"{field}_p{p}"] = values[(p * N + 99) // 100 - 1] or "NA"
    return result


def summary(lines: Iterator[str], binned: bool = True, ownership: bool = False, rotated: bool = False) -> Iterator[dict[str, str | int]]:
    device = ""
    images: dict[int, list[str]] = {}
    plans: dict[tuple[int, int, int], tuple[int, ...]] = {}
    for mode, run, scene, api in (ownership_cases(rotated) if ownership else cases(binned)):
        name = f"{mode}-{run}-{scene}-{api}"
        require(next(lines) == f"case={name}", f"missing or out of order {name}")
        adapter = next(lines)
        require(adapter.startswith("timestamp_device="), name)
        device = device or adapter
        require(device == adapter, f"device changed at {name}")
        crc = [next(lines) for _ in range(3)]
        require(all(c.startswith("crc=") and len(c) == 12 for c in crc), name)
        require(images.setdefault(scene, crc) == crc, f"image mismatch at {name}")
        setup = numbers(next(lines))
        require(min(setup[k] for k in ("rss_B", "vk_B", "setup_ns")) > 0, name)
        if ownership:
            require(setup["setup_calls"] > 0 and setup["warm_calls"] > 0, name)
            require(setup["steady_calls"] == 0, f"warmed heap allocation at {name}")
        frames = check_frames(lines, name, mode, scene, api)
        if ownership:
            for k, row in enumerate(frames, 1):
                sizes = (row["t1_B"], row["t2_B"], row["peak_B"])
                require(min(sizes) > 0 and plans.setdefault((mode, scene, k), sizes) == sizes,
                        f"plan size mismatch at {name} frame {k}")
        yield statistics(frames, setup, mode, run, scene, api)
    require(next(lines, "") == "", "extra records")


if __name__ == "__main__":
    with gzip.open(Path(sys.argv[1]) / "samples.log.gz", "rt") as source:
        rows = list(summary((line.rstrip() for line in source), "--initial" not in sys.argv, "--ownership" in sys.argv, "--rotate" in sys.argv))
    writer = csv.DictWriter(sys.stdout, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
