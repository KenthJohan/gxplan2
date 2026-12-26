"""Pair 8D.2 with itself, then with the union. Replay the x86-64 measurements."""
import csv
import gzip
from itertools import product
from math import ceil
from pathlib import Path
import subprocess
import sys
from typing import Iterator

from paired import require

FRAMES = 101
SCENES = ("device", "clear", "mixed", "culled")
COUNTS = (0, 1, 32, 256, 1)
WORK = ("groups", "live", "inputs", "draws", "copies", "transfer_B", "t2_B", "image_crc", "t2_crc")
TIMES = ("walk_ns", "resolve_ns", "partition_ns", "compile_ns", "latency_ns")


def trials() -> Iterator[tuple[str, int, str, str, str]]:
    for panel, rounds in (("control", 2), ("paired", 6)):
        order = list(product(("sdl", "vulkan"), ("fresh", "plan"), ("before", "after")))
        for run in range(1, rounds + 1):
            for api, path, side in order if run % 2 else order[::-1]:
                yield panel, run, api, path, side


def collect(root: Path) -> None:
    raw = root / "frames.csv"
    with raw.open("x") as out:
        for index, (panel, run, api, path, side) in enumerate(trials()):
            binary = "before" if panel == "control" else side
            print(panel, run, api, path, side, file=sys.stderr, flush=True)
            header, *samples = subprocess.check_output([root / binary, api, path], text=True).splitlines()
            if not index:
                out.write("panel,run,api,side," + header + "\n")
            for sample in samples:
                out.write(f"{panel},{run},{api},{side},{sample}\n")
    archive = root / "frames.csv.gz"
    archive.write_bytes(gzip.compress(raw.read_bytes(), mtime=0))
    require(raw.read_bytes() == gzip.decompress(archive.read_bytes()), archive)


def check(root: Path) -> None:
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["panel", "run", "api", "path", "side", "scene", "step", *WORK,
                     "joined_B", "capacity_B", "peak_B", "frame_ns", "process_ns", "fps", "walk_ns_per_group",
                     *(f"{k}_p{p}" for k in TIMES for p in (50, 95, 99))])
    work: dict[tuple[str, int], tuple[str, ...]] = {}
    storage: dict[tuple[str, str, int], tuple[int, int]] = {}
    with gzip.open(root / "frames.csv.gz", "rt") as source:
        rows = csv.DictReader(source)
        for panel, run, api, path, side in trials():
            windows = list(product(SCENES, enumerate(COUNTS)))
            if path == "plan":
                windows.append(("device", (len(COUNTS), 2048)))
            retained = 0
            for scene, (step, n) in windows:
                key = (panel, str(run), api, path, side, scene, str(step))
                groups = n + int(scene != "device")
                live = 0 if scene == "culled" else groups
                draws = 32 if scene in ("mixed", "culled") else 0
                copies = int(n > 0 and live > 0)
                saved = 8 + 88 * groups if panel == "paired" and side == "after" else 0
                times: dict[str, list[int]] = {k: [] for k in TIMES}
                for frame in range(FRAMES):
                    a = next(rows)
                    require(tuple(a[k] for k in ("panel", "run", "api", "path", "side", "scene", "step")) == key
                            and int(a["frame"]) == frame, key)
                    signature = tuple(a[k] for k in WORK)
                    require(signature == work.setdefault((scene, step), signature), key)
                    require(tuple(map(int, signature[:6])) ==
                            (groups, live, draws, draws if live else 0, copies, copies * 16384), key)
                    used, capacity, peak, walks, elapsed, cpu = (int(a[k]) for k in
                        ("joined_B", "capacity_B", "peak_B", "walks", "elapsed_ns", "process_ns"))
                    retained = max(retained, used)
                    memory = (used + saved, peak + saved)
                    require(memory == storage.setdefault((path, scene, step), memory) and capacity == retained, key)
                    require(walks == 65536 // max(1, groups) and min(elapsed, cpu) > 0, key)
                    if not frame:
                        window = elapsed, cpu
                    require(window == (elapsed, cpu), key)
                    for k in TIMES:
                        times[k].append(int(a[k]))
                per_group = sorted(times["walk_ns"])[FRAMES // 2] / (groups * walks) if groups else None
                writer.writerow([*key, *signature, used, capacity, peak, round(elapsed / FRAMES, 2),
                                 round(cpu / FRAMES, 2), round(1e9 * FRAMES / elapsed, 2) if live else "",
                                 round(per_group, 5) if per_group is not None else "",
                                 *(sorted(t)[ceil(FRAMES*p/100)-1] for t in times.values() for p in (50, 95, 99))])
        require(next(rows, None) is None, "extra payload samples")


if __name__ == "__main__":
    directory = Path(sys.argv[1]).resolve()
    if "--run" in sys.argv:
        collect(directory)
    check(directory)
