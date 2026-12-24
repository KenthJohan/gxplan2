"""Measure and replay compact asteroid and resident recording comparisons."""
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

KEY = ("round", "api", "scene", "version")
TIMES = ("extract_ns", "record_ns", "resolve_ns", "expand_ns", "schedule_ns",
         "validate_ns", "compile_ns", "validation_ns", "frame_ns", "gpu_ns")
WORK = ("inputs", "draws", "dispatches", "instances", "copies", "transfer_B",
        "t1_B", "t2_B", "peak_B", "regions", "bytes")
WARM = 32
BASE = Path(__file__).resolve().parents[4] / "docs/data/vrx-7h4"
Case = tuple[int, str, str, str]
REPEAT = "--vulkan-repeat" in sys.argv[2:]


def cases() -> Iterator[Case]:
    order = list(product(("sdl", "vulkan"), ("96-scene", "96-overlay", "512-scene",
                         "512-overlay", "resident", "explicit"), ("before", "after")))
    if REPEAT:
        order = [item for item in order if item[0] == "vulkan" and item[1] in ("96-overlay", "512-scene")]
    for repeat in range(1, 9 if REPEAT else 5):
        for api, scene, version in order:
            yield repeat, api, scene, version
        order.reverse()


def expected(scene: str) -> tuple[int, str, list[int]]:
    if scene in ("resident", "explicit"):
        digest = next(line.split()[0] for line in (BASE / "graph/outputs.sha256").read_text().splitlines()
                      if line.endswith(f"sdl-0/{scene}"))
        return 101, digest, [10000, 1, 0, 10000, 1, 800000, 800000, 196 if scene == "resident" else 192]
    count, root = scene.split("-")
    n, overlay = int(count), int(root == "overlay")
    with (BASE / "asteroids/paused.csv").open() as f:
        digest = next(row[root + "_sha256"] for row in csv.DictReader(f)
                      if row["width"] == "1120" and row["population"] == count)
    return 3001, digest, [2, 1 + overlay, overlay, n + overlay, 2, 40*n + 8, 216, 476 if overlay else 228]


def require(ok: bool, key: object) -> None:
    if not ok:
        raise ValueError(f"Invalid recording comparison {key}")


def fields(line: str) -> dict[str, int]:
    return {k: int(v) for k, v in (word.split("=") for word in line.split())}


def collect(root: Path) -> None:
    raw = root / "frames.csv"
    with raw.open("x") as f, (root / "windows.csv").open("x") as w:
        frames, windows = csv.writer(f, lineterminator="\n"), csv.writer(w, lineterminator="\n")
        frames.writerow(["window", "frame", *TIMES, *WORK])
        windows.writerow([*KEY, "elapsed_ns", "process_ns", "retained_B", "device", "image_sha256"])
        for index, key in enumerate(cases()):
            _, api, scene, version = key
            print(*key, file=sys.stderr, flush=True)
            n, digest, _work = expected(scene)
            env = dict(os.environ, VK_ADD_LAYER_PATH=str(root), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing",
                       SDL_VIDEO_DRIVER="x11")
            if scene in ("resident", "explicit"):
                cmd = [str(root / f"resident-{version}"), api, scene]
                pixels = root / scene
            else:
                cmd = [str(root / f"asteroids-{version}"), "--frames", "1"]
                if api == "vulkan":
                    cmd.append("--vulkan")
                pixels = root / "last.bgra"
                keys = " " + "+" * ((int(scene.split("-")[0]) - 96) // 16)
                env.update(KEYS=keys + ("v" if scene.endswith("scene") else ""), CAPTURE=str(pixels), FRAMES=str(n))
            lines = subprocess.check_output(cmd, cwd=root, env=env, text=True).splitlines()
            device, totals, *rows = lines
            m = n + WARM
            require(len(rows) == 2*m and device.startswith("timestamp_device="), key)
            require(sha256(pixels.read_bytes()).hexdigest() == digest, key)
            summary = fields(totals)
            windows.writerow([*key, summary["elapsed_ns"], summary["process_ns"], summary["retained_B"],
                              device.split("=", 1)[1], digest])
            for i in range(m):
                a = fields(rows[i]) | fields(rows[m+i])
                require(a["frame"] == a["gpu_frame"] == i+1, key)
                frames.writerow([index, i+1, *(a[k] for k in TIMES + WORK)])
    data = raw.read_bytes()
    archive = root / "frames.csv.gz"
    archive.write_bytes(gzip.compress(data, mtime=0))
    require(data == gzip.decompress(archive.read_bytes()), archive)


def check(root: Path) -> None:
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow([*KEY, "fps", "process_ns_per_frame", *(f"{k}_p{p}" for k in TIMES for p in (50, 95, 99)),
                     *WORK, "retained_B"])
    seen: dict[tuple[str, str], list[int]] = {}
    devices = set()
    with (root / "windows.csv").open() as w, gzip.open(root / "frames.csv.gz", "rt") as f:
        windows, samples = csv.DictReader(w), csv.DictReader(f)
        for index, key in enumerate(cases()):
            _, api, scene, version = key
            n, digest, work = expected(scene)
            window = next(windows)
            devices.add(window["device"])
            require(tuple(window[k] for k in KEY) == tuple(map(str, key)) and window["image_sha256"] == digest, key)
            times: dict[str, list[int]] = {k: [] for k in TIMES}
            retained = int(window["retained_B"])
            for i in range(1, WARM+n+1):
                a = {k: int(v) for k, v in next(samples).items()}
                require((a["window"], a["frame"]) == (index, i), key)
                signature = [a[k] for k in WORK] + [retained]
                require(signature[:8] == work and signature == seen.setdefault((scene, version), signature), key)
                require(a["regions"] == a["copies"] and a["bytes"] == a["transfer_B"], key)
                require(a["peak_B"] > 0 and retained > 0 and a["gpu_ns"] > 0 and a["record_ns"] > 0, key)
                require(a["compile_ns"] >= sum(a[k] for k in TIMES[2:6]), key)
                require((a["expand_ns"] > 0) == (a["schedule_ns"] > 0) == (scene != "explicit"), key)
                require(a["frame_ns"] >= sum(a[k] for k in ("extract_ns", "record_ns", "compile_ns", "validation_ns")), key)
                if i > WARM:
                    for k in TIMES:
                        times[k].append(a[k])
            elapsed, process = int(window["elapsed_ns"]), int(window["process_ns"])
            require(elapsed >= sum(times["frame_ns"]) and process > 0, key)
            writer.writerow([*key, round(1e9*n/elapsed, 2), round(process/n),
                             *(sorted(times[k])[ceil(n*p/100)-1] for k in TIMES for p in (50, 95, 99)), *signature])
        require(len(devices) == 1 and next(windows, None) is None and next(samples, None) is None, "coverage")


if __name__ == "__main__":
    directory = Path(sys.argv[1]).resolve()
    if "--run" in sys.argv[2:]:
        collect(directory)
    check(directory)
