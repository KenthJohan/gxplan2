"""Measure and replay compact, resident and graph planning comparisons."""
import csv
import gzip
import os
import subprocess
import sys
import tempfile
from hashlib import sha256
from itertools import product
from math import ceil
from pathlib import Path
from typing import Iterator

KEY = ("round", "api", "scene", "version")
PLANNING = ("resolve_ns", "expand_ns", "schedule_ns", "validate_ns")
STAGES = ("gather_ns", "partition_ns", "sort_ns", "batch_ns",
          "allocate_ns", "instance_ns", "copy_ns", "emit_ns")
TIMES: tuple[str, ...] = ("extract_ns", "record_ns", *PLANNING,
                          "compile_ns", "validation_ns", "frame_ns", "gpu_ns")
WORK = ("inputs", "draws", "dispatches", "instances", "copies", "transfer_B",
        "t1_B", "t2_B", "peak_B", "regions", "bytes")
WARM = 32
BASE = Path(__file__).resolve().parents[4] / "docs/data/vrx-7h4"
Case = tuple[int, str, str, str]
REUSE = "--reuse" in sys.argv[2:]
BUILD = ("build_ns", "build_expand_ns", "project_ns", "lifetime_ns", "builds", "schedules") if REUSE else ()
if REUSE:
    TIMES += ("bind_ns", *STAGES)
SPACE = ("allocations", "peak_requested_B", "temporary_B", "plan_B")
REPEAT = "--vulkan-repeat" in sys.argv[2:]
ISOLATE = "--binding" in sys.argv[2:]
PLANS = ("old", "pairs", "slots", "reads", "plan") if ISOLATE else ("plan",)
COMPACT = "--compact-repeat" in sys.argv[2:]


def cases() -> Iterator[Case]:
    order = list(product(("sdl", "vulkan"), ("96-scene", "96-overlay", "512-scene",
                         "512-overlay", "resident", "explicit"), ("before", "after")))
    if REUSE:
        order = [(api, scene, version)
                 for api in ("sdl", "vulkan")
                 for scene in ("96-scene", "96-overlay", "512-scene", "512-overlay",
                               "resident", "explicit", "reads", "unique")
                 for version in ("7h", "7i", "fresh", "plan")
                 if (scene, version) != ("explicit", "plan")]
    if ISOLATE:
        require(REUSE, "binding requires --reuse")
        order = [(api, scene, version)
                 for api in ("sdl", "vulkan")
                 for scene in ("96-scene", "96-overlay", "512-scene", "512-overlay",
                               "resident", "explicit", "reads", "unique")
                 for version in ("7i", "fresh", *PLANS)
                 if version not in PLANS or scene != "explicit" and
                 (version != "pairs" or scene == "unique")]
    if REPEAT:
        order = [item for item in order if item[0] == "vulkan" and item[1] in ("96-overlay", "512-scene")]
    if COMPACT:
        require(REUSE and not REPEAT, "--compact-repeat requires --reuse alone")
        order = [item for item in order if "-" in item[1] and item[2] in ("fresh", "plan")]
    for repeat in range(1, 9 if REPEAT or COMPACT else 5):
        for api, scene, version in order:
            yield repeat, api, scene, version
        order.reverse()


def expected(scene: str) -> tuple[int, str, list[int]]:
    if scene in ("resident", "explicit", "reads", "unique"):
        digest = next(line.split()[0] for line in (BASE / "graph/outputs.sha256").read_text().splitlines()
                      if line.endswith(f"sdl-0/{scene}"))
        if scene in ("reads", "unique"):
            with (BASE / "graph/audit.csv").open() as source:
                a = next(r for r in csv.DictReader(source) if r["scene"] == scene and r["mode"] == "0")
            draws = int(a["draws"])
            return 101, digest, [draws, draws, int(a["dispatches"]), draws, 1, int(a["transfer_B"]),
                                 int(a["t1_B"]), int(a["t2_B"])]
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


def execute(root: Path, key: Case, space: bool) -> tuple[str, list[str]]:
    _, api, scene, version = key
    n, digest, _work = expected(scene)
    env = dict(os.environ, VK_ADD_LAYER_PATH=str(root), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing",
               SDL_VIDEO_DRIVER="x11")
    env.pop("VRX_USE_PLAN", None)
    if version in PLANS:
        env["VRX_USE_PLAN"] = "1"
    suffix = "-space" if space else ""
    if "-" not in scene:
        binary = "current" if version in ("fresh", "plan") else version
        cmd = [str(root / f"resident-{binary}{suffix}"), api, scene]
        pixels = scene
    else:
        binary = "current" if version == "plan" else version
        cmd = [str(root / f"asteroids-{binary}{suffix}"), "--frames", "1"]
        if api == "vulkan":
            cmd.append("--vulkan")
        pixels = "last.bgra"
        keys = " " + "+" * ((int(scene.split("-")[0]) - 96) // 16)
        env.update(KEYS=keys + ("v" if scene.endswith("scene") else ""), CAPTURE=pixels,
                   FRAMES=str(1 if space else n))
    # A scene and a build variant can have the same name. Require a new
    # capture for each process, separate from the compiler source trees.
    with tempfile.TemporaryDirectory() as work:
        lines = subprocess.check_output(cmd, cwd=work, env=env, text=True).splitlines()
        require(sha256((Path(work) / pixels).read_bytes()).hexdigest() == digest, key)
    require(lines[0].startswith("timestamp_device="), key)
    return lines[0].split("=", 1)[1], lines[1:]


def memory(root: Path) -> None:
    with (root / "memory.csv").open("x") as f:
        writer = csv.writer(f, lineterminator="\n")
        writer.writerow(["api", "scene", "version", "stage", *SPACE])
        for key in cases():
            repeat, api, scene, version = key
            if repeat != 1:
                break
            _, lines = execute(root, key, True)
            for stage in (("setup", "frame") if version in PLANS else ("frame",)):
                sizes = fields(lines.pop(0))
                writer.writerow([api, scene, version, stage, *(sizes[k] for k in SPACE)])
            require(len(lines) == 3, key)


def collect(root: Path) -> None:
    raw = root / "frames.csv"
    with raw.open("x") as f, (root / "windows.csv").open("x") as w:
        frames, windows = csv.writer(f, lineterminator="\n"), csv.writer(w, lineterminator="\n")
        frames.writerow(["window", "frame", *TIMES, *WORK])
        windows.writerow([*KEY, "elapsed_ns", "process_ns", "retained_B", "device", "image_sha256", *BUILD])
        for index, key in enumerate(cases()):
            print(*key, file=sys.stderr, flush=True)
            n, digest, _work = expected(key[2])
            device, lines = execute(root, key, False)
            totals, *rows = lines
            m = n + WARM
            require(len(rows) == 2*m, key)
            summary = fields(totals)
            windows.writerow([*key, summary["elapsed_ns"], summary["process_ns"], summary["retained_B"],
                              device, digest, *(0 if key[3] in ("7h", "7i") else summary[k] for k in BUILD)])
            for i in range(m):
                a = fields(rows[i]) | fields(rows[m+i])
                require(a["frame"] == a["gpu_frame"] == i+1, key)
                frames.writerow([index, i+1, *(a[k] for k in TIMES + WORK)])
    data = raw.read_bytes()
    archive = root / "frames.csv.gz"
    archive.write_bytes(gzip.compress(data, mtime=0))
    require(data == gzip.decompress(archive.read_bytes()), archive)


def check_memory(root: Path) -> None:
    seen: dict[tuple[str, str, str], list[int]] = {}
    with (root / "memory.csv").open() as f:
        rows = csv.DictReader(f)
        for key in cases():
            repeat, api, scene, version = key
            if repeat != 1:
                break
            for stage in (("setup", "frame") if version in PLANS else ("frame",)):
                r = next(rows)
                require([r[k] for k in ("api", "scene", "version", "stage")] == [api, scene, version, stage], key)
                sizes = [int(r[k]) for k in SPACE]
                require(seen.setdefault((scene, version, stage), sizes) == sizes, key)
                count, peak, temp, plan = sizes
                if stage == "setup":
                    require(count > 0 and min(temp, plan) > 0 and max(temp, plan) <= peak <= temp + plan, key)
                elif scene == "explicit" or version in PLANS:
                    require(sizes == [0]*4, key)
                else:
                    require(count > 0 and peak == temp > 0 and plan == 0, key)
        require(next(rows, None) is None, "memory coverage")


def check(root: Path) -> None:
    if REUSE:
        check_memory(root)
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
            if REUSE:
                build, expand, project, lifetime, count, schedules = (int(window[k]) for k in BUILD)
                if version in PLANS:
                    require(build >= expand + project and expand > 0 and project >= lifetime > 0 and
                            count == 1 and schedules == (2 if "-" in scene else 1), key)
                else:
                    require((build, expand, project, lifetime, count, schedules) == (0,)*6, key)
            for i in range(1, WARM+n+1):
                a = {k: int(v) for k, v in next(samples).items()}
                require((a["window"], a["frame"]) == (index, i), key)
                signature = [a[k] for k in WORK] + [retained]
                require(signature[:8] == work and signature == seen.setdefault((scene, version), signature), key)
                require(a["regions"] == a["copies"] and a["bytes"] == a["transfer_B"], key)
                require(a["peak_B"] > 0 and retained > 0 and a["gpu_ns"] > 0 and a["record_ns"] > 0, key)
                require(all(a[k] >= 0 for k in TIMES), key)
                require(a["compile_ns"] >= sum(a[k] for k in PLANNING), key)
                require((a["expand_ns"] > 0) == (a["schedule_ns"] > 0) == (scene != "explicit" and version not in PLANS), key)
                if REUSE:
                    require((a["bind_ns"] > 0) == (version in PLANS), key)
                    require(a["partition_ns"] >= a["bind_ns"] + a["schedule_ns"] + a["expand_ns"], key)
                    require(a["compile_ns"] >= a["resolve_ns"] + a["validate_ns"] + sum(a[k] for k in STAGES), key)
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
    if "--memory" in sys.argv[2:]:
        require(REUSE and "--run" not in sys.argv[2:], "collect memory separately using --reuse --memory")
        memory(directory)
        check_memory(directory)
        sys.exit(0)
    if "--run" in sys.argv[2:]:
        collect(directory)
    check(directory)
