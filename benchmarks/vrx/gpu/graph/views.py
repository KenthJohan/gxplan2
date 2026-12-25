"""Rerun the frozen 7F.2 orders and verify all warm and measured samples."""
import csv
import gzip
import subprocess
import sys
from itertools import product
from math import ceil
from pathlib import Path
from typing import Iterator

from check import WORK, require

KEY = ("round", "arm", "backend", "warm")
TIMES = ("frame_ns", "compile_ns", "partition_ns", "submit_ns", "queue_ns")


def cases(pilot: bool) -> Iterator[tuple[int, str, str, int]]:
    for run in range(1, 3 if pilot else 5):
        builds = ("7e", "live")
        devices = ("sdl", "vulkan")
        # Replay the original 5 + 101 cadence in both orders as a diagnostic.
        warm = (5, 32) if run <= 2 else (32,)
        yield from product([run], builds if run % 2 else builds[::-1],
                           devices if run in (1, 4) else devices[::-1],
                           warm if run % 2 else warm[::-1])


def collect(root: Path, pilot: bool, path: Path) -> None:
    raw = path.with_suffix("")
    with raw.open("x") as f:
        for index, key in enumerate(cases(pilot)):
            run, arm, backend, warm = key
            print(key, file=sys.stderr, flush=True)
            args = [str(root / arm / "views"), backend, str(warm), "32" if pilot else "101",
                    str(int(run in (2, 3)))]
            header, *rows = subprocess.check_output(args, cwd=root / arm, text=True).splitlines()
            if not index:
                print(*KEY, header, sep=",", file=f)
            for row in rows:
                print(*key, row, sep=",", file=f)
    path.write_bytes(gzip.compress(raw.read_bytes(), mtime=0))
    require(raw.read_bytes() == gzip.decompress(path.read_bytes()), path)


def verify(pilot: bool, path: Path) -> None:
    n = 32 if pilot else 101
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow([*KEY, "scene", "completed_ns", "process_ns",
                     *(f"{k}_p{p}" for k in TIMES for p in (50, 95, 99)),
                     "max_submit_frame", "max_submit_ns", "queue_at_max_ns"])
    with gzip.open(path, "rt") as f:
        rows = csv.DictReader(f)
        for key in cases(pilot):
            run, arm, backend, warm = key
            for scene in (reversed(WORK) if run in (2, 3) else iter(WORK)):
                work = WORK[scene]
                times: dict[str, list[int]] = {k: [] for k in TIMES}
                for i in range(-warm, n):
                    row = next(rows)
                    require(tuple(row.pop(k) for k in KEY) == tuple(map(str, key)), key)
                    require(row.pop("scene") == scene, key)
                    a = {k: int(v) for k, v in row.items()}
                    require(a["frame"] == i and (a["draws"], a["dispatches"]) == work[-2:], key)
                    require(a["transfer_B"] == work[6] + work[7], key)
                    require(a["frame_ns"] >= a["compile_ns"] >= a["partition_ns"], key)
                    require(a["submit_ns"] >= a["queue_ns"] > 0, key)
                    if i == -warm:
                        wall, cpu = a["window_ns"], a["cpu_ns"]
                    require(0 < wall == a["window_ns"] and 0 < cpu == a["cpu_ns"], key)
                    if i >= 0:
                        for k in TIMES:
                            times[k].append(a[k])
                require(wall >= sum(times["frame_ns"]), key)
                j = max(range(n), key=times["submit_ns"].__getitem__)
                writer.writerow([*key, scene, round(wall / n), round(cpu / n),
                                 *(sorted(t)[ceil(n*p/100)-1] for t in times.values() for p in (50, 95, 99)),
                                 j, times["submit_ns"][j], times["queue_ns"][j]])
        require(next(rows, None) is None, "extra samples")


if __name__ == "__main__":
    directory = Path(sys.argv[1]).resolve()
    short = "--pilot" in sys.argv
    archive = directory / ("pilot.csv.gz" if short else "frames.csv.gz")
    if "--run" in sys.argv:
        collect(directory, short, archive)
    verify(short, archive)
