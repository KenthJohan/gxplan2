"""Time paused offscreen frames. Recheck saved samples without a GPU."""
import csv
import gzip
from hashlib import sha256
from itertools import product
from math import ceil
import os
from pathlib import Path
import subprocess
import sys
from typing import Iterator

WARM = 32
LONG = "--long" in sys.argv[2:]
FRAMES = 3001 if LONG else 501
PREFIX = "long-" if LONG else ""
TIMES = ("extract_ns", "compile_ns", "validation_ns", "frame_ns", "gpu_ns")
WORK = ("draws", "dispatches", "instances", "copies", "transfer_B", "t1_B", "t2_B", "peak_B")
KEYS = ("round", "backend", "count", "overlay", "layout")
Case = tuple[int, str, int, int, str]


def cases() -> Iterator[Case]:
    order = list(product(("sdl", "vulkan"), (96, 512), (0, 1), ("matrix", "compact")))
    for repeat in range(1, 5 if LONG else 7):
        for api, n, overlay, layout in order:
            yield repeat, api, n, overlay, layout
        order.reverse()


def require(ok: bool, key: object) -> None:
    if not ok:
        raise ValueError(f"Invalid asteroid sample: {key}")


def parse(line: str) -> dict[str, int]:
    return {k: int(v) for k, v in (pair.split("=") for pair in line.split())}


def collect(root: Path) -> None:
    env = dict(os.environ, VK_ADD_LAYER_PATH=str(root), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing",
               SDL_VIDEO_DRIVER="x11", FRAMES=str(FRAMES))
    pixels = root / "last.bgra"
    raw = root / f"{PREFIX}frames.csv"
    with raw.open("x") as samples, (root / f"{PREFIX}windows.csv").open("x") as results:
        frames = csv.writer(samples, lineterminator="\n")
        windows = csv.writer(results, lineterminator="\n")
        frames.writerow(["window", "frame", *TIMES, *WORK, "regions", "bytes"])
        windows.writerow([*KEYS, "elapsed_ns", "process_ns", "device", "image_sha256", "recorder"])
        for index, key in enumerate(cases()):
            repeat, api, n, overlay, layout = key
            keys = " " + "+" * ((n - 96) // 16) + ("" if overlay else "v")
            cmd = [str(root / f"time-{layout}"), "--frames", "1"]
            if api == "vulkan":
                cmd.append("--vulkan")
            print(*key, file=sys.stderr, flush=True)
            log = subprocess.check_output(cmd, env=dict(env, KEYS=keys, CAPTURE=str(pixels)), text=True)
            device, totals, *rows = log.splitlines()
            require(device.startswith("timestamp_device=") and len(rows) == 2 * (WARM + FRAMES), key)
            header = parse(totals)
            require((header["count"], header["overlay"], header["stride"], header["warm"], header["frames"])
                    == (n, overlay, 64 if layout == "matrix" else 16, WARM, FRAMES), key)
            image = pixels.read_bytes()
            # Compare the complete timed output to the paused X11 matrix reference.
            step = (1 - overlay) if n == 96 else 9 + overlay
            require(image == (root / f"matrix-sdl-0-{step:02d}.bgra").read_bytes(), key)
            windows.writerow([*key, header["elapsed_ns"], header["process_ns"],
                              device.split("=", 1)[1], sha256(image).hexdigest(),
                              "declarations" if layout == "matrix" else "recorded"])
            for i in range(WARM + FRAMES):
                row = parse(rows[i]) | parse(rows[WARM + FRAMES + i])
                require(row["frame"] == row["gpu_frame"] == i + 1, (key, i))
                frames.writerow([index, i + 1, *(row[k] for k in TIMES + WORK + ("regions", "bytes"))])
    data = raw.read_bytes()
    archive = root / f"{PREFIX}frames.csv.gz"
    archive.write_bytes(gzip.compress(data, mtime=0))
    require(gzip.decompress(archive.read_bytes()) == data, archive)


def check(root: Path) -> None:
    with (root / "paused.csv").open() as f:
        images = {int(row["population"]): row for row in csv.DictReader(f) if row["width"] == "1120"}
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow([*KEYS, "fps", "process_ns_per_frame", *(f"{t}_p{p}" for t in TIMES for p in (50, 95, 99)), *WORK])
    devices = set()
    signatures: dict[tuple[int, int, str], list[int]] = {}
    with (root / f"{PREFIX}windows.csv").open() as results, gzip.open(root / f"{PREFIX}frames.csv.gz", "rt") as samples:
        windows, frames = csv.DictReader(results), csv.DictReader(samples)
        recorded = "recorder" in (windows.fieldnames or [])
        for index, key in enumerate(cases()):
            window = next(windows)
            require(tuple(window[k] for k in KEYS) == tuple(map(str, key)), key)
            _, _, n, overlay, layout = key
            if recorded:
                require(window["recorder"] == ("declarations" if layout == "matrix" else "recorded"), key)
            devices.add(window["device"])
            require(window["image_sha256"] == images[n]["overlay_sha256" if overlay else "scene_sha256"], key)
            transfer = n * ((64 if layout == "matrix" else 16) + 8 + 16) + 8
            times: dict[str, list[int]] = {k: [] for k in TIMES}
            for i in range(1, WARM + FRAMES + 1):
                a = {k: int(v) for k, v in next(frames).items()}
                require((a["window"], a["frame"]) == (index, i), (key, i))
                work = [a[k] for k in WORK]
                require(work[:5] == [1 + overlay, overlay, n + overlay, 2, transfer], (key, i))
                require(a["bytes"] == transfer and a["regions"] == 2, (key, i))
                require(work == signatures.setdefault((n, overlay, layout), work), (key, i))
                require(all(a[k] > 0 for k in TIMES) and a["frame_ns"] >= sum(a[k] for k in TIMES[:3]), (key, i))
                if i > WARM:
                    for k in TIMES:
                        times[k].append(a[k])
            elapsed, cpu = int(window["elapsed_ns"]), int(window["process_ns"])
            require(elapsed >= sum(times["frame_ns"]) and cpu > 0, key)
            quantiles = [sorted(times[k])[ceil(FRAMES * p / 100) - 1] for k in TIMES for p in (50, 95, 99)]
            writer.writerow([*key, round(1e9 * FRAMES / elapsed, 2), round(cpu / FRAMES), *quantiles, *work])
        require(len(devices) == 1 and next(windows, None) is None and next(frames, None) is None, "coverage")
        # 7H.4 used the same recorder in both builds. A fresh comparison
        # uses the frozen recorder only on the matrix side.
        overhead = None
        for count, root_id in product((96, 512), (0, 1)):
            matrix, compact = (signatures[count, root_id, layout] for layout in ("matrix", "compact"))
            extra = compact[7] - matrix[7] + count * 48
            if overhead is None:
                overhead = extra
            require(matrix[5:7] == compact[5:7] and extra == overhead, (count, root_id))
        require(overhead == (5280 if recorded else 0), "graph metadata")


if __name__ == "__main__":
    directory = Path(sys.argv[1]).resolve()
    if "--run" in sys.argv[2:]:
        collect(directory)
    check(directory)
