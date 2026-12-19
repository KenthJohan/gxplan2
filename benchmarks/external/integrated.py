"""Collect or verify one permanent five-path comparison in a fresh directory."""
import argparse
import csv
import gzip
import io
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from typing import Iterator, NamedTuple

from native import (AUTOMATIC, BGFX, BINNED, MATCHED, RESIDENT, ROCKS, RTX, SDL, UNIQUE,
                    VRX, VULKAN, Breakdown, breakdown, placement_status, readbacks, rtx_source)
from samples import N, TOTAL, WARM, numbers, pair_frames, require

NATIVE, MIXED = 6, 5
PATHS = (VRX, SDL, NATIVE, VULKAN, BGFX)
VRX_PATHS = (VRX, NATIVE)
APIS = ("vrx-sdl", "sdl", "bgfx", "", "", "vulkan", "vrx-vulkan")
SCENES = ("repeated", "unique", "materials", "asteroids", "ui", "mixed")
MODES = ("matched", "resident", "automatic", "binned")


class Trial(NamedTuple):
    scene: int
    inputs: int
    api: int
    mode: int = RESIDENT
    binary: str = "compare"
    variant: str = "slices"
    workers: int = 0
    threaded: int = 0
    busy: int = 0

    def name(self) -> str:
        return "-".join(map(str, self))

    def draws(self, k: int) -> int:
        if self.mode == MATCHED:
            return self.inputs
        extra = int(self.api in VRX_PATHS and self.mode != BINNED and k % 100 >= 50)
        return (1, self.inputs, 256, 1000 + extra, self.inputs, self.inputs // 5 + 1)[self.scene]

    def geometry(self) -> int:
        meshes = {ROCKS: 1000, 4: 1, MIXED: self.inputs // 5 + 1}.get(self.scene, self.inputs)
        return (66 * meshes + 3) & ~3


def workload(group: str) -> Iterator[Trial]:
    if group == "scale":
        for count in (1000, 10000, 100000, 1000000):
            for scene in (0, MIXED, UNIQUE):
                for api in PATHS:
                    yield Trial(scene, count, api)
    elif group == "core":
        for scene in range(5):
            n = 50000 if scene == ROCKS else 10000
            for mode in (MATCHED, RESIDENT):
                for api in PATHS:
                    yield Trial(scene, n, api, mode)
            for api in VRX_PATHS:
                yield Trial(scene, n, api, AUTOMATIC)
                if scene in (2, ROCKS):
                    yield Trial(scene, n, api, BINNED)
        for api in (SDL, VULKAN, BGFX):
            yield Trial(ROCKS, 50000, api, variant="ordered-slices")
        for variant in ("default", "uncached-upload", "local-upload", "local-copy"):
            yield Trial(ROCKS, 50000, VULKAN, variant=variant)
    elif group == "variants":
        for scene, n in ((UNIQUE, 10000), (ROCKS, 50000)):
            for api, direct in ((VRX, SDL), (NATIVE, VULKAN)):
                for binary in ("compare", "first", "fused", "original"):
                    yield Trial(scene, n, api, binary=binary,
                                variant="first-index" if binary == "first" else "slices")
                for variant in ("slices", "first-index"):
                    yield Trial(scene, n, direct, variant=variant)
    elif group == "bins":
        for api, direct in ((VRX, SDL), (NATIVE, VULKAN)):
            yield Trial(ROCKS, 50000, direct, variant="ordered-slices")
            for binary in ("first", "compare", "fused"):
                yield Trial(ROCKS, 50000, api, BINNED, binary,
                            "first-index" if binary == "first" else "slices")
    elif group == "threads":
        for busy in (0, 1):
            for scene in (UNIQUE, ROCKS):
                for budget in (1, 2, 5):
                    for api in (*VRX_PATHS, BGFX):
                        yield Trial(scene, 50000, api, MATCHED, workers=budget - 1, busy=busy)
                    if budget > 1:
                        yield Trial(scene, 50000, BGFX, MATCHED, workers=budget - 2,
                                    threaded=1, busy=busy)
    else:
        raise ValueError(group)


def matrix(group: str) -> Iterator[tuple[str, int, Trial]]:
    if group == "modes":
        for scene in range(5):
            n = 50000 if scene == ROCKS else 10000
            for api in (VRX, NATIVE, SDL, VULKAN):
                yield "validate", 0, Trial(scene, n, api, MATCHED)
        for scene, n in ((UNIQUE, 10000), (ROCKS, 50000)):
            yield "probe", 0, Trial(scene, n, VRX, MATCHED)
            for api in VRX_PATHS:
                for binary in ("compare", "first", "fused"):
                    for variant in ("reference", "multipass"):
                        yield "probe", 0, Trial(scene, n, api, BINNED if scene == ROCKS else RESIDENT,
                                                binary, variant)
        return
    cases = list(workload(group))
    scenes = list(dict.fromkeys((c.scene, c.inputs) for c in cases))
    if group == "variants":
        for scene, n in scenes:
            yield "validate", 0, Trial(scene, n, VRX, MATCHED)
        for c in cases:
            yield "validate", 0, c
        for scene, n in scenes:
            yield "audit", 0, Trial(scene, n, VRX, MATCHED)
        for api in VRX_PATHS:
            yield "audit", 0, Trial(UNIQUE, 10000, api, variant="multipass")
        for c in cases:
            yield "audit", 0, c
    else:
        for scene, n in scenes:
            ref = Trial(scene, n, VRX, MATCHED)
            yield "probe", 0, ref
            for c in cases:
                if (c.scene, c.inputs) == (scene, n) and c != ref and not c.busy:
                    yield "probe", 0, c
    paired = group in ("variants", "bins")
    for phase in (("time", "light") if paired else ("time",)):
        for run in range(1, 5 if paired else 3):
            for c in cases if run % 2 else cases[::-1]:
                yield phase, run, c


def collect(build: Path, tmp: Path, phase: str, c: Trial) -> bytes:
    audit = phase in ("audit", "probe")
    layer = build / "audit" if audit else build / "light" if phase == "light" else build
    env = dict(os.environ, VK_ADD_LAYER_PATH=str(layer), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
    for key in ("VRX_AUDIT_DIRECT", "VRX_AUDIT_UNIQUE", "VRX_ASYNC_SUBMIT"):
        env.pop(key, None)
    if c.threaded:
        env["VRX_ASYNC_SUBMIT"] = "1"
    if layer != build:
        env["LD_LIBRARY_PATH"] = os.pathsep.join(filter(None, (str(layer), env.get("LD_LIBRARY_PATH"))))
    if audit and c.scene == UNIQUE and c.mode == RESIDENT and c.api != BGFX and c.variant != "multipass":
        env["VRX_AUDIT_UNIQUE"] = "first-index" if c.binary == "first" else (
            "slices" if c.variant == "reference" else c.variant)
    if phase == "validate":
        env.update(VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing:VK_LAYER_KHRONOS_validation",
                   VK_LAYER_VALIDATE_SYNC="1", VK_LOADER_DEBUG="layer")
    ref = c == Trial(c.scene, c.inputs, VRX, MATCHED)
    args = [str(build / c.binary), str(c.api), str(c.scene), str(c.mode),
            str(tmp / f"ref-{c.scene}-{c.inputs}"), str(int(ref)), c.variant,
            "time" if phase == "light" else phase, str(c.inputs), str(c.workers), str(c.threaded)]
    ticks = tmp / "ticks.csv"
    sim = None
    if c.busy:
        sim = subprocess.Popen([build / "simulation", ticks], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        assert sim.stdout
        require(sim.stdout.readline() == b"ready\n", "simulation startup")
    try:
        result = subprocess.run(args, env=env, capture_output=True)
    finally:
        if sim:
            sim.communicate()
            require(sim.returncode == 0, "simulation failed")
    if result.returncode == 77 and c.api == BGFX:
        return result.stdout + result.stderr
    if result.returncode or re.search(rb"Validation Error|VUID-|SYNC-HAZARD", result.stdout + result.stderr):
        sys.stderr.buffer.write(result.stderr[-4000:] + result.stdout[:1000])
        raise RuntimeError(c.name())
    if phase == "validate":
        require(b'device layer "VK_LAYER_KHRONOS_validation"' in result.stderr, "missing validation")
    return result.stdout + (ticks.read_bytes() if sim else b"")


def save(path: Path, data: bytes) -> None:
    with path.open("xb") as stream:
        stream.write(gzip.compress(data, mtime=0))
    require(gzip.decompress(path.read_bytes()) == data, "archive mismatch")


def run(group: str, out: Path, build: Path) -> None:
    out.mkdir()
    checks = Checks()
    log = io.BytesIO()
    with tempfile.TemporaryDirectory() as work:
        for phase, repeat, c in matrix(group):
            name = f"{phase}-{repeat}-{c.name()}"
            print(name, flush=True)
            data = collect(build, Path(work), phase, c)
            checks.check(phase, repeat, c, data)
            log.write(f"case={name}\n".encode())
            log.write(data)
    save(out / "samples.log.gz", log.getvalue())


def placement(device: str, trial: Trial, observed: Breakdown) -> str:
    """Selected 5080 controls. Other devices need their own measured baseline."""
    if trial.api == NATIVE:
        source = 6 if trial.binary == "original" else 14
    else:
        source = rtx_source(trial.api, trial.variant)
    expected = {(source, 1): uploads(trial)} if device == RTX else None
    return placement_status(expected, observed)


def uploads(c: Trial) -> tuple[int, int]:
    if c.variant == "reference":
        return c.draws(1) + 1, 80 * c.inputs
    dynamic = c.mode in (MATCHED, AUTOMATIC)
    return (3 if dynamic else 1, 80 * c.inputs + (c.geometry() if dynamic else 0))


def percentiles(row: dict[str, int | str], key: str, values: list[int]) -> None:
    values.sort()
    for p in (50, 95, 99):
        row[f"{key}_p{p}"] = values[(p * len(values) + 99) // 100 - 1] if values else "NA"


def check_draws(c: Trial, frame: dict[str, int], light: bool) -> None:
    k = frame["frame"]
    n = c.draws(k)
    label = f"{c.name()} frame {k}"
    require(frame["passes"] == (2 if c.variant in ("multipass", "reference") else 1), f"pass count {label}")
    require((frame["regions"], frame["bytes"]) == uploads(c), f"uploads {label}")
    require(frame["draws"] == n, f"CPU draw count {label}")
    if light:
        require("native_draws" not in frame and "native_instances" not in frame, "draw probe active")
    else:
        require(frame["native_draws"] == n and frame["native_instances"] == c.inputs, label)
    if c.api in VRX_PATHS:
        require(0 < frame["emit_ns"] <= frame["compile_ns"] and
                0 < frame["validation_ns"] + frame["replay_ns"] <= frame["submit_ns"] and
                min(frame["validation_ns"], frame["replay_ns"], frame["t1_B"], frame["t2_B"]) > 0, label)


def check_bindings(c: Trial, frame: dict[str, int]) -> None:
    n = frame["draws"]
    geometry = {UNIQUE: n, MIXED: c.inputs // 5 + 1, ROCKS: n}.get(c.scene, 1)
    materials = n if c.scene in (2, 4) else 1
    if c.scene == ROCKS:
        # Two spans per mesh until the cyclic update aligns with the
        # mesh boundaries. The last mesh crosses zero at frame 99.
        materials = 10
        if c.mode == MATCHED:
            geometry = materials = {49: 1000, 99: 1001, 0: 1000}.get(frame["frame"] % 100, 2000)
    packed = c.variant in ("default", "uncached-upload", "local-upload", "local-copy")
    first = packed or c.binary == "first" or c.variant == "first-index" or c.api == BGFX
    sets = n if c.api == BGFX else n + materials + 1 if c.api == NATIVE else 4 * n
    require(frame["vk_pipeline"] == 1 and frame["vk_sets"] == sets, "pipeline or descriptors")
    require(frame["vk_index"] == (1 if first else geometry), "index bindings")
    # Concurrent encoders interleave opaque asteroid spans in bgfx.
    if c.api == BGFX and c.workers > 1 and c.scene == ROCKS:
        require(0 < frame["vk_vertex"] <= n, "encoder vertex bindings")
    else:
        require(frame["vk_vertex"] == (1 if packed else geometry), "vertex bindings")
    if c.scene == UNIQUE and c.api != BGFX and c.mode == RESIDENT and c.variant != "multipass":
        require(frame["addresses"] == c.inputs, "effective address audit")


def ticks(lines: Iterator[str], setup: dict[str, int]) -> list[int]:
    require(next(lines) == "sample,start_ns,tick_ns", "simulation header")
    durations = []
    previous = 0
    for i, line in enumerate(lines):
        sample, start, duration = map(int, line.split(","))
        require(sample == i and start >= previous and duration > 0, "simulation continuity")
        previous = start + duration
        if start >= setup["window_start"] and previous <= setup["window_end"]:
            durations.append(duration)
    require(bool(durations), "no overlapping ticks")
    return durations


Result = dict[str, int | str]


class Checks:
    def __init__(self) -> None:
        self.device = ""
        self.images: dict[tuple[int, int, int], str] = {}
        self.plans: dict[tuple[int, int, int, str, int], tuple[int, int]] = {}
        self.streams: dict[tuple[int, int, int, str, int, bool], int] = {}
        self.bindings: dict[Trial, Result] = {}
        self.unsupported: dict[Trial, str] = {}

    def check(self, phase: str, repeat: int, c: Trial, data: bytes) -> Result | None:
        lines = iter(data.decode().splitlines())
        device = next(lines)
        self.device = self.device or device
        require(device.startswith("timestamp_device=") and device == self.device, "device mismatch")
        key = c._replace(busy=0)
        audit = phase in ("probe", "audit")
        timing = phase in ("time", "light")
        if c.api == BGFX and b"unsupported draws=" in data:
            notice = next(lines)
            capacity = re.fullmatch(r"unsupported draws=(\d+) limit=(\d+)", notice)
            require(capacity is not None and c.draws(1) == int(capacity[1]) >= int(capacity[2]) and
                    next(lines, "") == "", "invalid draw limit")
            if audit:
                self.unsupported[key] = notice
            require(self.unsupported.get(key) == notice, "inconsistent capacity")
            return None
        require(key not in self.unsupported, "capacity changed")
        if not timing:
            for k in readbacks("validate" if phase == "probe" else phase, c.scene):
                image = next(lines)
                identity = c.scene, c.inputs, k
                require(re.fullmatch(rf"image={k} crc=[0-9a-f]{{8}}", image) is not None and
                        self.images.setdefault(identity, image) == image, "image mismatch")
        setup = numbers(next(lines))
        require(min(setup[k] for k in ("rss_B", "vk_B", "setup_ns")) > 0, "setup")
        frames = pair_frames(lines, c.name(), 4 if phase in ("probe", "validate") else TOTAL)
        observed: set[tuple[tuple[int, int, int, int], ...]] = set()
        statuses = set()
        for frame in frames:
            check_draws(c, frame, phase == "light")
            require(("pairs" in frame) == audit, "wrong audit layer")
            if audit:
                check_bindings(c, frame)
                buckets = breakdown(frame)
                observed.add(tuple(sorted((*k, *v) for k, v in buckets.items())))
                statuses.add(placement(device, c, buckets))
            if c.api in VRX_PATHS:
                plan = (c.scene, c.inputs, c.mode, c.variant if c.variant in ("multipass", "reference") else "single", frame["frame"])
                fused = c.binary == "fused"
                sizes = frame["t1_B"], frame["t2_B"] + (4 * frame["draws"] if fused else 0)
                require(self.plans.setdefault(plan, sizes) == sizes, f"plan changed {plan}")
                if audit:
                    digest = frame["digest"]
                    require(self.streams.setdefault((*plan, fused), digest) == digest,
                            f"T2 mismatch {plan}")
        durations = ticks(lines, setup) if c.busy else []
        require(next(lines, "") == "", "extra records")
        if audit:
            stats: Result = dict(placement="unknown" if "unknown" in statuses else
                                 "changed" if "changed" in statuses else "matched",
                                 breakdown="|".join("+".join("/".join(map(str, pair)) for pair in series)
                                                    for series in sorted(observed)))
            for field in ("vk_pipeline", "vk_sets", "vk_vertex", "vk_index", "addresses"):
                values = [f[field] for f in frames]
                stats[field] = min(values) if min(values) == max(values) else f"{min(values)}-{max(values)}"
            self.bindings[key] = stats
        if not timing:
            return None
        require(0 < setup["window_start"] < setup["window_end"] and setup["window_cpu"] > 0,
                "missing CPU interval")
        continuous = frames[WARM:WARM + N]
        result: Result = dict(scene=SCENES[c.scene], inputs=c.inputs, api=APIS[c.api],
                              mode=MODES[c.mode], binary=c.binary, variant=c.variant,
                              workers=c.workers, render_thread=c.threaded,
                              budget=1 + c.workers + c.threaded, busy=c.busy, phase=phase, run=repeat,
                              n=N, cold_latency_ns=frames[0]["latency_ns"], **setup,
                              regions=frames[0]["regions"], bytes=frames[0]["bytes"],
                              resident_geometry_B=c.geometry() if c.mode in (RESIDENT, BINNED) else 0,
                              fps=f"{N * 1e9 / sum(f['end_interval_ns'] for f in continuous):.3f}",
                              ticks=len(durations), **self.bindings[key])
        percentiles(result, "tick_ns", durations)
        for field in ("draws", "prepare_ns", "prepare_cpu_ns", "begin_ns", "pack_ns", "record_ns",
                      "compile_ns", "emit_ns", "submit_ns", "validation_ns", "replay_ns", "wait_ns",
                      "wall_ns", "cpu_ns", "gpu_ns", "end_interval_ns", "latency_ns", "t1_B", "t2_B", "peak_B"):
            series = frames[WARM + N:] if field == "latency_ns" else continuous
            percentiles(result, field, [r[field] for r in series])
        return result


def report(group: str, data: bytes) -> bytes:
    checks = Checks()
    stream = io.BytesIO(data)
    header = stream.readline()
    rows: list[Result] = []
    for phase, repeat, case in matrix(group):
        expected = f"case={phase}-{repeat}-{case.name()}\n".encode()
        require(header == expected, f"missing or out of order {expected!r}")
        block = io.BytesIO()
        for header in stream:
            if header.startswith(b"case="):
                break
            block.write(header)
        else:
            header = b""
        row = checks.check(phase, repeat, case, block.getvalue())
        if row:
            rows.append(row)
    require(not header, "extra case")
    if group == "modes":
        rows.extend(dict(case=c.name(), **result) for c, result in checks.bindings.items())
    output = io.StringIO()
    writer = csv.DictWriter(output, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    return output.getvalue().encode()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("group", choices=("modes", "variants", "bins", "core", "scale", "threads"))
    parser.add_argument("out", type=Path)
    parser.add_argument("build", type=Path, nargs="?")
    args = parser.parse_args()
    if args.build:
        run(args.group, args.out, args.build.resolve())
    summary = report(args.group, gzip.decompress((args.out / "samples.log.gz").read_bytes()))
    if args.build:
        if len(summary) >= 100 * 1024:
            save(args.out / "summary.csv.gz", summary)
        else:
            (args.out / "summary.csv").write_bytes(summary)
    else:
        sys.stdout.buffer.write(summary)
