"""Measure physical pass grouping with identical work and replay saved samples."""
import csv
import gzip
import os
import subprocess
import sys
from hashlib import sha256
from itertools import product
from math import ceil
from pathlib import Path
from typing import Iterator

from paired import WARM, WORK, fields, require

FRAMES = 101
KEY = ("round", "api", "mode", "path", "scene", "version")
TOTALS = ("elapsed_ns", "process_ns", "build_ns", "builds", "schedules", "retained_B")
COUNTS = ("groups", "passes", "native_passes", "loads", "stores", *WORK)
TIMES = ("partition_ns", "compile_ns", "validation_ns", "submit_ns", "frame_ns", "gpu_ns")
SCENES = ("chain", "many", "cut", "views", "half", "quarter", "shared")
BASE = Path(__file__).resolve().parents[4] / "docs/data/vrx-821/graph"


def cases() -> Iterator[tuple[str, ...]]:
    for run in range(1, 5):
        scenes = SCENES if run <= 2 else SCENES[:2]
        order = list(product(("sdl", "vulkan"), ("0", "1"), ("fresh", "plan"),
                             scenes, ("previous", "separate", "merged")))
        for case in order if run % 2 else order[::-1]:
            yield (str(run), *case)


def collect(root: Path) -> None:
    raw = root / "frames.csv"
    with raw.open("x") as f, (root / "windows.csv").open("x") as w:
        frames, windows = csv.writer(f, lineterminator="\n"), csv.writer(w, lineterminator="\n")
        frames.writerow(["window", "frame", *TIMES, *COUNTS])
        windows.writerow([*KEY, *TOTALS, "device", "image_sha256"])
        for index, key in enumerate(cases()):
            print(*key, file=sys.stderr, flush=True)
            _, api, mode, path, scene, version = key
            env = dict(os.environ, VK_ADD_LAYER_PATH=str(root), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing",
                       SDL_VIDEO_DRIVER="x11")
            env.pop("VRX_USE_PLAN", None)
            if path == "plan":
                env["VRX_USE_PLAN"] = "1"
            cmd = [str(root / f"resident-{version}"), api, scene, mode]
            device, totals, *rows = subprocess.check_output(cmd, cwd=root, env=env, text=True).splitlines()
            n = WARM + FRAMES
            require(device.startswith("timestamp_device=") and len(rows) == 2*n, key)
            summary = fields(totals)
            windows.writerow([*key, *(summary[k] for k in TOTALS), device.split("=", 1)[1],
                              sha256((root / scene).read_bytes()).hexdigest()])
            for i in range(n):
                a = fields(rows[i]) | fields(rows[n+i])
                require(a["frame"] == a["gpu_frame"] == i+1, key)
                frames.writerow([index, i+1, *(a[k] for k in TIMES + COUNTS)])
    archive = root / "frames.csv.gz"
    archive.write_bytes(gzip.compress(raw.read_bytes(), mtime=0))
    require(raw.read_bytes() == gzip.decompress(archive.read_bytes()), archive)


def check(root: Path) -> None:
    hashes = {file: digest for digest, file in
              (line.split() for line in (BASE / "outputs.sha256").read_text().splitlines())}
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow([*KEY, "build_ns", "retained_B", "fps", "process_ns_per_frame", *COUNTS,
                     *(f"{k}_p{p}" for k in TIMES for p in (50, 95, 99))])
    devices = set()
    commands: dict[tuple[str, str, bool], int] = {}
    with (root / "windows.csv").open() as w, gzip.open(root / "frames.csv.gz", "rt") as f:
        windows, samples = csv.DictReader(w), csv.DictReader(f)
        for index, key in enumerate(cases()):
            _, api, mode, path, scene, version = key
            window = next(windows)
            devices.add(window["device"])
            require(tuple(window[k] for k in KEY) == key, key)
            small = scene in ("chain", "cut")
            image = "three" if small else "sdl-0/views"
            require(hashes.setdefault(image, window["image_sha256"]) == window["image_sha256"], key)
            elapsed, process, build, builds, schedules, capacity = (int(window[k]) for k in TOTALS)
            require(builds == schedules == int(path == "plan") == int(build > 0), key)
            chain = small or scene == "many"
            merged = version == "merged" and scene in ("chain", "many")
            groups = 3 if chain else {"quarter": 1, "half": 2}.get(scene, 4)
            passes = 1 if merged else groups
            writers = 1 if chain or scene == "shared" else 4
            inputs = 3 if small else 768 if chain else 1024
            instances = inputs if chain else 256*groups
            draws = instances if mode == "1" else groups
            transfer = 64*inputs + 32*writers + 16*instances
            times: dict[str, list[int]] = {k: [] for k in TIMES}
            counts: tuple[int, ...] = ()
            for i in range(1, WARM+FRAMES+1):
                a = {k: int(v) for k, v in next(samples).items()}
                require((a["window"], a["frame"]) == (index, i), key)
                require(a["passes"] == a["native_passes"] == a["stores"] == passes, key)
                require(a["groups"] == groups and a["loads"] == (passes-1 if chain else 0), key)
                require(a["inputs"] == inputs and a["instances"] == instances and a["draws"] == draws, key)
                require(a["dispatches"] == min(writers, groups) and a["t1_B"] == 80*inputs, key)
                require(a["regions"] == a["copies"] == (1 if mode == "0" else writers+1+draws), key)
                require(a["bytes"] == a["transfer_B"] == transfer, key)
                require(commands.setdefault((scene, mode, merged), a["t2_B"]) == a["t2_B"], key)
                require(a["frame_ns"] >= a["compile_ns"] >= a["partition_ns"] and a["gpu_ns"] > 0, key)
                require(a["submit_ns"] >= a["validation_ns"] > 0, key)
                if i == 1:
                    counts = tuple(a[k] for k in COUNTS)
                require(counts == tuple(a[k] for k in COUNTS), key)
                if i > WARM:
                    for k in TIMES:
                        times[k].append(a[k])
            require(elapsed >= sum(times["frame_ns"]) and process > 0, key)
            writer.writerow([*key, build, capacity, round(1e9*FRAMES/elapsed, 2), round(process/FRAMES),
                             *counts, *(sorted(t)[ceil(FRAMES*p/100)-1] for t in times.values() for p in (50, 95, 99))])
        require(len(devices) == 1 and next(windows, None) is None and next(samples, None) is None, "coverage")


if __name__ == "__main__":
    directory = Path(sys.argv[1]).resolve()
    if "--run" in sys.argv:
        collect(directory)
    check(directory)
