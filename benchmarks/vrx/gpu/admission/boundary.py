"""Diagnostic only. Pair two and four GPU timestamps on the disputed SDL workloads."""
import argparse
import gzip
import hashlib
import os
from pathlib import Path
import shutil
from statistics import median
import subprocess

from collect import Run, runs
from metrics import DEVICE, Result, archive, check, table
from observations import LENGTH, samples, shapes, verify, window
from replay import PERIOD, numbers


def disputed() -> list[Run]:
    # The layer field now selects the full split vs the two-stamp layer.
    return [r for r in runs(False) if r.case[:2] == (0, 2160) and r.cost == 1]


def collect(path: Path, build: Path) -> None:
    plain = build.parent/"two-stamps"
    plain.mkdir()
    for name in ("probe", "vrx_timing.json"):
        shutil.copy2(build/name, plain/name)
    source = build/"benchmarks/support/gpu/vrx_gpu_time.c"
    check(source.read_bytes() == subprocess.check_output(
        ["git", "show", "cc82332:benchmarks/support/gpu/vrx_gpu_time.c"]), "layer source")
    subprocess.run(["cc", "-std=gnu11", "-O3", "-Wall", "-Wextra", "-Werror", "-pthread",
                    "-DVRX_BENCH_SCALING", "-DVRX_BENCH_EXTERNAL", "-fPIC", "-shared",
                    str(source), "-o", str(plain/"timing.so")], check=True)
    for folder in (build, plain):
        hashes = "".join(f"{hashlib.sha256((folder/f).read_bytes()).hexdigest()}  {f}\n"
                         for f in ("probe", "timing.so"))
        print(folder.name, hashes, flush=True)
        if folder == build:
            check(hashes == (path/"build.sha256").read_text(), "build changed")
    raw = path/"boundary.log"
    with raw.open("xb") as log:
        for run in disputed():
            folder = build if run.layer else plain
            print(run.tag, folder.name, flush=True)
            result = subprocess.run([str(folder/"probe"), *map(str, (*run.case, 1, 0, 0, run.reverse))],
                                    env=dict(os.environ, VK_ADD_LAYER_PATH=str(folder),
                                             VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing"),
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            log.write(f"trial={run.tag}\n".encode() + result.stdout)
            log.flush()
            result.check_returncode()
    archive(path/"boundary.log.gz", raw.read_bytes())


def original_gaps(path: Path) -> None:
    # Subtract durations on the same frame before summarizing differences.
    by_api: dict[int, list[tuple[int, int]]] = {0: [], 1: []}
    for run, rows in samples(path, False):
        if run.case[1] == 2160 and run.cost and run.layer:
            order = shapes(run)
            start = 1 + LENGTH*(len(order)+order.index((1, 1))) + PERIOD
            for g in rows[start:start+2*PERIOD]:
                by_api[run.case[0]].append((g["gpu_ns"], g["end_interval_ns"]))
    for api, frames in by_api.items():
        gaps = [interval-duration for duration, interval in frames]
        changed = sum(duration <= 8_330_000 < interval for duration, interval in frames)
        print("Original API", api, "duration fits but spacing exceeds budget", changed,
              "of", len(frames), "min and max gap in ns", min(gaps), max(gaps))


def analyze(path: Path) -> None:
    audits = verify(path)
    with gzip.open(path/"boundary.log.gz", "rt") as source:
        first, *blocks = source.read().split("trial=")
    check(not first, "unexpected preamble")
    output: list[Result] = []
    for run, block in zip(disputed(), blocks, strict=True):
        tag, device, header, *lines = block.splitlines()
        check(tag == run.tag and device == "timestamp_device="+DEVICE, tag)
        check(numbers(header) == dict(api=0, height=2160, readers=run.case[2], post=run.case[3],
                                      cost=1, audit=0, reverse=run.reverse, plans=len(shapes(run))), header)
        rows = [numbers(s) for s in lines]
        n = LENGTH*len(shapes(run))
        audit = audits[run.case, run.reverse]
        if run.layer:
            window(run, rows, audit)
        else:
            window(run._replace(layer=0), rows[:n+1], audit)
        stamps = rows[n+1:]
        check(len(stamps) == n, tag)
        for i, g in enumerate(stamps):
            f = rows[i+1]
            check(g["gpu_frame"] == i+1 and g["gpu_ns"] > 0 and g["regions"] == 1 and
                  g["bytes"] == f["bytes"] and (not i or g["end_interval_ns"] > 0)
                  and g["native_draws"] == g["indirect_calls"] == g["passes"] == f["draws"]
                  and ("pre_ns" in g) == bool(run.layer), "physical work or marker mismatch")
        start = LENGTH*shapes(run).index((1, 1))+PERIOD
        main = stamps[start:start+2*PERIOD]
        output.append(dict(readers=run.case[2], post=run.case[3], pair=run.pair,
                           stamps=4 if run.layer else 2, gpu=median(g["gpu_ns"] for g in main),
                           interval=median(g["end_interval_ns"] for g in main),
                           gap=median(g["end_interval_ns"]-g["gpu_ns"] for g in main),
                           cadence=median(rows[i+1]["start"]-rows[i]["start"]
                                          for i in range(start, start+2*PERIOD))))
    table(path/"boundary.csv", output)
    original_gaps(path)
    for count in (2, 4):
        subset = [r for r in output if r["stamps"] == count]
        print(count, "timestamps, windows above 8.33 ms",
              {k: sum(float(r[k]) > 8_330_000 for r in subset) for k in ("gpu", "interval", "cadence")})
    print(len(output), "main-view windows. Four minus two markers, ns")
    for key in ("gpu", "interval", "cadence"):
        changes = [int(a[key])-int(b[key]) if a["stamps"] == 4 else int(b[key])-int(a[key])
                   for a, b in zip(output[::2], output[1::2], strict=True)]
        print(key, min(changes), median(changes), max(changes))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    parser.add_argument("--build", type=Path)
    args = parser.parse_args()
    if args.build:
        collect(args.data, args.build.resolve())
    analyze(args.data)
