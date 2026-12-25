"""Compare array submission with 8.1.3. Recheck saved windows without a GPU."""
import csv
import gzip
import os
import subprocess
import sys
from hashlib import sha256
from itertools import product
from math import ceil
from pathlib import Path

from paired import WARM, WORK, fields, require

FRAMES = 101
KEY = ("round", "api", "mode", "scene", "path", "version")
TOTALS = ("elapsed_ns", "process_ns", "retained_B", "builds", "schedules")
TIMES = ("allocate_ns", "compile_ns", "validation_ns", "submit_ns", "frame_ns", "gpu_ns")
BASE = Path(__file__).resolve().parents[4] / "docs/data/vrx-813/graph"
order = list(product(("sdl", "vulkan"), ("0", "1"), ("small", "reads"),
                     ("fresh", "plan"), ("control", "current")))
cases = [(str(i), *case) for i in range(1, 5) for case in (order if i % 2 else order[::-1])]


def collect(root: Path) -> None:
    raw = root / "frames.csv"
    with raw.open("x") as f, (root / "windows.csv").open("x") as w:
        frames, windows = csv.writer(f, lineterminator="\n"), csv.writer(w, lineterminator="\n")
        frames.writerow(["window", "frame", *TIMES, *WORK])
        windows.writerow([*KEY, *TOTALS, "device", "image_sha256"])
        for index, key in enumerate(cases):
            print(*key, file=sys.stderr, flush=True)
            _, api, mode, scene, path, version = key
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
                frames.writerow([index, i+1, *(a[k] for k in TIMES + WORK)])
    archive = root / "frames.csv.gz"
    archive.write_bytes(gzip.compress(raw.read_bytes(), mtime=0))
    require(raw.read_bytes() == gzip.decompress(archive.read_bytes()), archive)


def check(root: Path) -> None:
    hashes = {file: digest for digest, file in
              (line.split() for line in (BASE / "outputs.sha256").read_text().splitlines())}
    controls = {}
    for path, file in (("fresh", "audit.csv"), ("plan", "plan.csv")):
        with (BASE / file).open() as source:
            for row in csv.DictReader(source):
                controls[row["backend"], row["mode"], row["scene"], path] = row
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow([*KEY, "draws", "retained_B", "fps", "process_ns_per_frame",
                     *(f"{k}_p{p}" for k in TIMES for p in (50, 95, 99))])
    devices = set()
    retained: dict[tuple[str, str], int] = {}
    with (root / "windows.csv").open() as w, gzip.open(root / "frames.csv.gz", "rt") as f:
        windows, samples = csv.DictReader(w), csv.DictReader(f)
        for index, key in enumerate(cases):
            _, api, mode, scene, path, version = key
            window = next(windows)
            devices.add(window["device"])
            require(tuple(window[k] for k in KEY) == key, key)
            require(window["image_sha256"] == hashes[f"{api}-{mode}/{scene}"], key)
            elapsed, process, capacity, builds, schedules = (int(window[k]) for k in TOTALS)
            require(builds == schedules == int(path == "plan"), key)
            ref = controls[api, mode, scene, path]
            draws = int(ref["draws"])
            extra = 64*draws if version == "current" else 0
            require(retained.setdefault((scene, path), capacity-extra) == capacity-extra, key)
            times: dict[str, list[int]] = {k: [] for k in TIMES}
            for i in range(1, WARM+FRAMES+1):
                a = {k: int(v) for k, v in next(samples).items()}
                require((a["window"], a["frame"]) == (index, i), key)
                require(a["inputs"] == a["draws"] == a["instances"] == draws, key)
                require(a["copies"] == a["regions"] == int(ref["regions"]), key)
                require(a["bytes"] == a["transfer_B"] == int(ref["transfer_B"]), key)
                require(all(a[k] == int(ref[k]) for k in ("dispatches", "t1_B", "t2_B")), key)
                require(a["peak_B"] == int(ref["compiler_B"]) + extra, key)
                require(a["frame_ns"] >= a["compile_ns"] and a["gpu_ns"] > 0, key)
                require(a["submit_ns"] >= a["validation_ns"] > 0, key)
                if i > WARM:
                    for k in TIMES:
                        times[k].append(a[k])
            require(elapsed >= sum(times["frame_ns"]) and process > 0, key)
            writer.writerow([*key, draws, capacity, round(1e9*FRAMES/elapsed, 2), round(process/FRAMES),
                             *(sorted(times[k])[ceil(FRAMES*p/100)-1] for k in TIMES for p in (50, 95, 99))])
        require(len(devices) == 1 and next(windows, None) is None and next(samples, None) is None, "coverage")


if __name__ == "__main__":
    directory = Path(sys.argv[1]).resolve()
    if "--run" in sys.argv[2:]:
        collect(directory)
    check(directory)
