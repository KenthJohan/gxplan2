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
from samples import N, WARM, numbers, pair_frames, require

WALKS = ("decode_ns", "full_ns", "no_registry_ns", "no_draw_ns", "no_mask_ns")
NATIVE, MIXED = 6, 5
PATHS = (VRX, SDL, NATIVE, VULKAN, BGFX)
VRX_PATHS = (VRX, NATIVE)
APIS = ("vrx-sdl", "sdl", "bgfx", "", "", "vulkan", "vrx-vulkan")
SCENES = ("repeated", "unique", "materials", "asteroids", "ui", "mixed")
MODES = ("matched", "resident", "automatic", "binned")
GRAPH_PATHS = ("fresh", "plan")
RECORDING_BUILDS = ("base-stages", "stages", "base-bare", "bare")
BARE = ("base-bare", "bare")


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
    layout: str = ""

    def name(self) -> str:
        return "-".join(map(str, self if self.layout else self[:-1]))

    def draws(self, k: int) -> int:
        if self.mode == MATCHED:
            return self.inputs
        extra = int(self.api in VRX_PATHS and self.mode != BINNED and self.layout != "dynamic" and k % 100 >= 50)
        return (1, self.inputs, 256, 1000 + extra, self.inputs, self.inputs // 5 + 1)[self.scene]

    def geometry(self) -> int:
        meshes = {ROCKS: 1000, 4: 1, MIXED: self.inputs // 5 + 1}.get(self.scene, self.inputs)
        stride = 72 if self.layout in ("handles", "widths") else 66
        return (stride * meshes + 3) & ~3


RADEON = "timestamp_device=AMD Ryzen 7 7800X3D 8-Core Processor (RADV RAPHAEL_MENDOCINO)"
PLACEMENT_MATRIX = ("fixed", "dynamic", "resident")
PLACEMENT_GROUPS = (*PLACEMENT_MATRIX, "recheck", "confirm")
LOCAL_CONTROLS = ("local-slices", "local-slices-shader", "local-slices-push", "local-slices-broad")


def efficiency(group: str) -> Iterator[Trial]:
    if group == "confirm":
        # Recheck native candidates after moving producer mapping selection to slot begin.
        for source in PLACEMENT_MATRIX:
            for case in efficiency(source):
                if case.api == NATIVE and case.binary == "compare" and case.variant in (
                        "slices", "matrix-direct", "matrix-local", "bulk-local"):
                    yield case
        return
    # Fixed bins keep the same 1,000 draws across the asteroid wrap.
    scenes = {"fixed": [ROCKS], "dynamic": list(range(5)), "resident": [0, 1, 2, 4], "recheck": [ROCKS]}
    for scene in scenes[group]:
        n = 50000 if scene == ROCKS else 10000
        mode = MATCHED if group in ("dynamic", "recheck") else RESIDENT
        native = Trial(scene, n, NATIVE, BINNED if group == "fixed" else mode)
        for api in PATHS:
            if api in VRX_PATHS:
                yield native._replace(api=api)
            else:
                yield Trial(scene, n, api, mode, variant="ordered-slices" if group == "fixed" else "slices")
        yield native._replace(binary="range")
        if group == "fixed":
            yield native._replace(binary="generation")
            for variant in ("default", "uncached-upload", "local-upload", "local-copy"):
                yield Trial(scene, n, VULKAN, variant=variant)
        for variant in ("matrix-local", "bulk-local", "matrix-direct", "bulk-direct"):
            yield native._replace(variant=variant)
        if group == "fixed":
            for variant in ("record-local", "all-local", "all-direct"):
                yield native._replace(variant=variant)
        for variant in LOCAL_CONTROLS:
            yield Trial(scene, n, VULKAN, mode, variant=variant)


def placement_matrix(group: str) -> Iterator[tuple[str, int, Trial]]:
    cases = list(efficiency(group))
    scenes = list(dict.fromkeys((c.scene, c.inputs) for c in cases))
    for phase in ("probe", "validate"):
        for scene, n in scenes:
            ref = Trial(scene, n, VRX, MATCHED)
            yield phase, 0, ref
            for c in cases:
                if c.scene != scene or c == ref:
                    continue
                if phase == "validate" and c.api not in (NATIVE, VULKAN):
                    continue
                yield phase, 0, c
    for repeat in (1, 2):
        for c in (cases if repeat == 1 else cases[::-1]):
            phases = ["time", "split"]
            if c.api == NATIVE and (c.mode == BINNED or c.scene == UNIQUE) and c.variant in (
                    "slices", "bulk-local", "matrix-direct", "bulk-direct", "matrix-local"):
                phases.append("light")
            for phase in (phases if repeat == 1 else phases[::-1]):
                yield phase, repeat, c


def workload(group: str) -> Iterator[Trial]:
    if group == "graph-repeat":
        for case in workload("graphs"):
            if (case.scene in (2, ROCKS) and
                    (case.mode == BINNED or case.api == BGFX and case.mode == RESIDENT)):
                yield case
    elif group == "graphs":
        for case in workload("core"):
            if case.api == BGFX:
                yield case
            elif case.api in VRX_PATHS:
                yield case
                for path in GRAPH_PATHS:
                    yield case._replace(variant=path)
    elif group == "scale":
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


def addressing_matrix() -> Iterator[tuple[str, int, Trial]]:
    # Each SDL slice audit writes the stream for the next three comparisons.
    cases = [Trial(scene, n, api, mode, variant=variant, layout=layout)
             for scene, n, mode, layout in (
                 (UNIQUE, 10000, RESIDENT, "fixed"),
                 (ROCKS, 50000, BINNED, "fixed"),
                 (ROCKS, 50000, BINNED, "handles"),
                 (ROCKS, 50000, BINNED, "widths"),
                 (ROCKS, 50000, AUTOMATIC, "dynamic"))
             for api in VRX_PATHS for variant in ("slices", "first-index")]
    for phase in ("validate", "audit"):
        yield phase, 0, Trial(UNIQUE, 10000, VRX, MATCHED)
        yield phase, 0, Trial(ROCKS, 50000, VRX, MATCHED)
        for case in cases:
            yield phase, 0, case
    for run in range(1, 5):
        for phase in (("time", "light") if run in (1, 4) else ("light", "time")):
            for case in cases if run % 2 else cases[::-1]:
                yield phase, run, case


def stream_writer(c: Trial) -> bool:
    return c.binary == "stages" and c.api == VRX and c.variant == "slices" and c.mode != MATCHED


def recording_matrix() -> Iterator[tuple[str, int, Trial]]:
    producers = ((UNIQUE, RESIDENT), (2, AUTOMATIC), (2, RESIDENT), (2, BINNED),
                 (0, RESIDENT), (ROCKS, RESIDENT))
    cases = [Trial(scene, 50000 if scene == ROCKS else 10000, api, mode, binary, path)
             for scene, mode in producers for api in VRX_PATHS
             for binary in RECORDING_BUILDS for path in ("slices", *GRAPH_PATHS)]
    for phase in ("validate", "audit"):
        for scene in dict.fromkeys(scene for scene, _ in producers):
            yield phase, 0, Trial(scene, 50000 if scene == ROCKS else 10000, VRX, MATCHED, "stages")
        for scene, mode in producers:
            # One temporary reference per producer, shared by every build.
            rows = [c for c in cases if (c.scene, c.mode) == (scene, mode)]
            for case in sorted(rows, key=lambda c: not stream_writer(c)):
                yield phase, 0, case
    for run in (1, 2):
        for case in cases if run == 1 else reversed(cases):
            yield "light" if case.binary in BARE else "time", run, case


def matrix(group: str) -> Iterator[tuple[str, int, Trial]]:
    if group == "recording":
        yield from recording_matrix()
        return
    if group == "addressing":
        yield from addressing_matrix()
        return
    if group in PLACEMENT_GROUPS:
        yield from placement_matrix(group)
        return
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


def collect(build: Path, tmp: Path, phase: str, c: Trial, inputs: str = "") -> bytes:
    audit = phase in ("audit", "probe")
    layer = build / "audit" if audit else build / phase if phase in ("light", "split") else build
    env = dict(os.environ, VK_ADD_LAYER_PATH=str(layer), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
    for key in ("VRX_AUDIT_DIRECT", "VRX_AUDIT_UNIQUE", "VRX_AUDIT_BINS", "VRX_ASYNC_SUBMIT"):
        env.pop(key, None)
    if c.threaded:
        env["VRX_ASYNC_SUBMIT"] = "1"
    if layer != build:
        env["LD_LIBRARY_PATH"] = os.pathsep.join(filter(None, (str(layer), env.get("LD_LIBRARY_PATH"))))
    if audit and c.scene == UNIQUE and c.mode == RESIDENT and c.api != BGFX and c.variant != "multipass":
        first = c.binary == "first" or c.variant == "first-index"
        env["VRX_AUDIT_UNIQUE"] = c.variant if c.variant == "local-slices-push" else (
            "first-index" if first else "slices")
    if audit and c.scene == ROCKS and c.layout:
        env.update(VRX_AUDIT_UNIQUE=c.variant, VRX_AUDIT_BINS=c.layout)
    if phase == "validate":
        env.update(VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing:VK_LAYER_KHRONOS_validation",
                   VK_LAYER_VALIDATE_SYNC="1", VK_LOADER_DEBUG="layer")
    ref = c == Trial(c.scene, c.inputs, VRX, MATCHED)
    if c.binary in RECORDING_BUILDS:
        ref = c.mode == MATCHED
        env.pop("VRX_WRITE_STREAM", None)
        if stream_writer(c):
            env["VRX_WRITE_STREAM"] = "1"
    args = [str(build / c.binary), str(c.api), str(c.scene), str(c.mode),
            str(tmp / f"ref-{c.scene}-{c.inputs}"), str(int(ref)), c.variant,
            "time" if phase in ("light", "split") else phase, str(c.inputs), str(c.workers), str(c.threaded)]
    if c.layout:
        args.append(c.layout)
    elif inputs:
        args.append(inputs)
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
    checks = Checks(group in PLACEMENT_GROUPS or group in ("addressing", "recording"))
    # Keep completed processes recoverable even if a later check fails.
    with tempfile.TemporaryDirectory() as work, tempfile.NamedTemporaryFile(dir=out, delete=False) as log:
        for phase, repeat, c in matrix(group):
            name = f"{phase}-{repeat}-{c.name()}"
            print(name, flush=True)
            data = collect(build, Path(work), phase, c)
            log.write(f"case={name}\n".encode())
            log.write(data)
            log.flush()
            checks.check(phase, repeat, c, data)
    raw = Path(log.name)
    save(out / "samples.log.gz", raw.read_bytes())
    raw.unlink()


def transfers(c: Trial) -> Breakdown:
    """Selected 6K and 6L device controls, by actual source and destination."""
    dynamic = c.mode in (MATCHED, AUTOMATIC)
    geometry = c.geometry() if dynamic else 0
    data = 80 * c.inputs
    if c.api != NATIVE:
        source = 7 if c.variant in LOCAL_CONTROLS else rtx_source(c.api, c.variant)
        return {(source, 1): (c.draws(1) + 1 if c.variant == "reference" else 3 if dynamic else 1,
                              data + geometry)}
    if c.variant == "bulk-local":
        return {(7, 1): (3 if dynamic else 1, data + geometry)}
    result: Breakdown = {}

    def add(src: int, dst: int, count: int, size: int) -> None:
        regions, total = result.get((src, dst), (0, 0))
        result[src, dst] = regions + count, total + size

    if dynamic:
        add(14, 1, 2, geometry)
    if c.variant in ("matrix-local", "record-local"):
        local = (64 if c.variant == "matrix-local" else 16) * c.inputs
        add(7, 1, 1, local)
        add(14, 1, 1, data - local)
    elif c.variant == "matrix-direct":
        add(14, 7, 1, 16 * c.inputs)
    elif c.variant not in ("all-direct", "bulk-direct"):
        source = 7 if c.variant == "all-local" else 6 if c.binary == "original" else 14
        add(source, 1, c.draws(1) + 1 if c.variant == "reference" else 1, data)
    return result


def placement(device: str, trial: Trial, observed: Breakdown) -> str:
    known = device == RTX or (device == RADEON and trial.scene != MIXED and
                              trial.inputs == (50000 if trial.scene == ROCKS else 10000))
    return placement_status(transfers(trial) if known else None, observed)


def uploads(c: Trial) -> tuple[int, int]:
    pairs = transfers(c)
    return sum(v[0] for v in pairs.values()), sum(v[1] for v in pairs.values())


def check_routes(c: Trial, f: dict[str, int], phase: str) -> None:
    data = 80 * c.inputs
    geometry = c.geometry() if c.mode in (MATCHED, AUTOMATIC) else 0
    bulk = c.variant in ("bulk-direct", "local-copy", "bulk-local")
    host = (3, data + geometry) if geometry and c.variant == "bulk-local" else (int(bulk), data if bulk else 0)
    direct = {"matrix-direct": 64 * c.inputs, "bulk-direct": data, "all-direct": data}.get(c.variant, 0)
    require((f["host_regions"], f["host_B"]) == host, "host repack")
    require((f["direct_regions"], f["direct_B"]) == (int(bool(direct)), direct), "direct coverage")
    require(f["bytes"] + direct == data + geometry, "total transfer coverage")
    if phase == "probe" and c.api == NATIVE:
        require((f["staging_flags"], f["storage_flags"]) == (14, 7 if direct else 1), "native maps")
    if phase == "split":
        require(f["pre_ns"] >= 0 and f["render_ns"] > 0 and
                0 <= f["gpu_ns"] - f["pre_ns"] - f["render_ns"] <= 1, "GPU split")
    else:
        require("pre_ns" not in f and "render_ns" not in f, "unexpected timestamp")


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
    if c.api in VRX_PATHS and c.binary not in BARE:
        require(0 < frame["emit_ns"] <= frame["compile_ns"] and
                0 < frame["validation_ns"] + frame["replay_ns"] <= frame["submit_ns"] and
                min(frame["validation_ns"], frame["replay_ns"], frame["t1_B"], frame["t2_B"]) > 0, label)


STAGES = ("resolve", "gather", "packet", "partition", "sort", "batch", "allocate", "instance", "copy", "emit")
NESTED = ("expand", "schedule", "dependencies", "hazards", "instantiate")


def check_recording(c: Trial, f: dict[str, int], timing: bool) -> None:
    active = c.binary not in BARE
    fresh = c.variant == "fresh" and active
    reuse = c.variant == "plan" and active
    for key in (*STAGES, *NESTED, "validation", "replay", "wait"):
        value = f[key + "_ns"]
        expected = reuse if key == "instantiate" else fresh if key in NESTED else active
        if expected:
            require(value >= (0 if key == "wait" else 1), f"missing {key} probe")
        else:
            require(value == 0, f"unexpected {key} probe")
    require(f["dependencies_ns"] + f["hazards_ns"] <= f["schedule_ns"], "dependency clocks")
    f["lower_ns"] = f["partition_ns"] - f["expand_ns"] - f["schedule_ns"] - f["instantiate_ns"]
    require(f["lower_ns"] >= 0 and sum(f[k + "_ns"] for k in STAGES) <= f["compile_ns"], "stage clocks")
    require(f["wait_ns"] <= f["begin_ns"], "slot wait")
    checked = 0
    if not timing and c.mode != MATCHED:
        checked = 80 * c.inputs + (c.geometry() if c.mode == AUTOMATIC or f["frame"] == 1 else 0)
    require(f["checked_B"] == checked, "buffer readback")
    require(f["useful_B"] == f["bytes"] and f["requests"] == f["regions"] + f["draws"], "upload requests")
    require(f["packets"] * 80 == f["t1_B"] and f["packets"] >= f["draws"], "recorded packets")
    require(f["compile_ns"] > 0 and f["submit_ns"] > 0 and f["t2_B"] > 0, "missing outer clock or T2")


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
    reuse = first and c.layout not in ("handles", "widths")
    require(frame["vk_index"] == (1 if reuse else geometry), "index bindings")
    # Concurrent encoders interleave opaque asteroid spans in bgfx.
    if c.api == BGFX and c.workers > 1 and c.scene == ROCKS:
        require(0 < frame["vk_vertex"] <= n, "encoder vertex bindings")
    else:
        require(frame["vk_vertex"] == (1 if packed else geometry), "vertex bindings")
    if c.layout or (c.scene == UNIQUE and c.api != BGFX and c.mode == RESIDENT and c.variant != "multipass"):
        require(frame["addresses"] == n, "effective address audit")
        require(frame["pushes"] == (n if c.variant == "local-slices-push" else 0), "push constants")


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
    def __init__(self, routes: bool = False) -> None:
        self.routes = routes
        self.device = ""
        self.images: dict[tuple[int, int, int], str] = {}
        self.plans: dict[tuple[int, int, int, str, int], tuple[int, int]] = {}
        self.streams: dict[tuple[int, int, int, str, int, bool], int] = {}
        self.bindings: dict[Trial, Result] = {}
        self.unsupported: dict[Trial, str] = {}
        self.effective: dict[tuple[int, int, int], tuple[int, int, int]] = {}

    def check(self, phase: str, repeat: int, c: Trial, data: bytes, n: int = N) -> Result | None:
        lines = iter(data.decode().splitlines())
        device = next(lines)
        self.device = self.device or device
        require(device.startswith("timestamp_device=") and device == self.device, "device mismatch")
        key = c._replace(busy=0)
        audit = phase in ("probe", "audit")
        timing = phase in ("time", "light", "split")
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
        if c.layout:
            require(setup["first_index"] == (c.variant == "first-index"), "wrong replay")
            require(setup.get("stream_frames", 0) == (WARM + 2 * n if audit else 0), "stream coverage")
        recording = c.binary in RECORDING_BUILDS
        if recording:
            expected = 0 if timing or c.mode == MATCHED else 4 if phase == "validate" else WARM + 2 * n
            require(setup.get("stream_frames", 0) == expected and
                    setup.get("stream_writer", 0) == bool(expected and stream_writer(c)), "recording stream")
            require((setup["plan_ns"] > 0) == (c.variant == "plan"), "definition count")
        if c.variant in GRAPH_PATHS:
            require(0 <= setup["plan_ns"] <= setup["setup_ns"] and
                    (setup["plan_ns"] > 0) == (c.variant == "plan"), "plan setup")
        frames = pair_frames(lines, c.name(), 4 if phase in ("probe", "validate") else WARM + 2 * n, n)
        observed: set[tuple[tuple[int, int, int, int], ...]] = set()
        statuses = set()
        if self.routes:
            require(setup["vk_peak_B"] >= setup["vk_B"], "allocation peak")
        for frame in frames:
            if self.routes:
                check_routes(c, frame, phase)
            check_draws(c, frame, phase == "light")
            if recording:
                check_recording(c, frame, timing)
                identity = c.scene, c.mode, frame["frame"]
                work = (frame["packets"], frame["requests"], frame["t2_B"] - 4 * (c.variant in GRAPH_PATHS))
                require(self.effective.setdefault(identity, work) == work, "effective work changed")
            require(all(k not in frame for k in (*WALKS, "probes_ns")), "unexpected stage probes")
            require(("pairs" in frame) == audit, "wrong audit layer")
            if audit:
                check_bindings(c, frame)
                buckets = breakdown(frame)
                observed.add(tuple(sorted((*k, *v) for k, v in buckets.items())))
                statuses.add(placement(device, c, buckets))
            if c.api in VRX_PATHS:
                kind = c.variant if c.variant in ("multipass", "reference") else c.layout or "single"
                plan = (c.scene, c.inputs, c.mode, "graph" if c.variant in GRAPH_PATHS else kind, frame["frame"])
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
            if self.routes:
                require(stats["placement"] == "matched", "unmatched transfer flags")
                stats["device"] = self.device.removeprefix("timestamp_device=")
                for name in ("staging_flags", "storage_flags", "host_regions", "host_B", "direct_regions", "direct_B"):
                    stats[name] = frames[0][name]
            self.bindings[key] = stats
        if not timing:
            return None
        require(0 < setup["window_start"] < setup["window_end"] and setup["window_cpu"] > 0,
                "missing CPU interval")
        continuous = frames[WARM:WARM + n]
        result: Result = dict(scene=SCENES[c.scene], inputs=c.inputs, api=APIS[c.api],
                              mode=MODES[c.mode], binary=c.binary, variant=c.variant,
                              workers=c.workers, render_thread=c.threaded,
                              budget=1 + c.workers + c.threaded, busy=c.busy, phase=phase, run=repeat,
                              n=n, cold_latency_ns=frames[0]["latency_ns"], **setup,
                              regions=frames[0]["regions"], bytes=frames[0]["bytes"],
                              resident_geometry_B=c.geometry() if c.mode in (RESIDENT, BINNED) else 0,
                              fps=f"{n * 1e9 / sum(f['end_interval_ns'] for f in continuous):.3f}",
                              ticks=len(durations), **self.bindings[key])
        percentiles(result, "tick_ns", durations)
        if c.layout:
            result["layout"] = c.layout
            for field in ("wall", "submit"):
                percentiles(result, field + "_minus_replay_ns",
                            [r[field + "_ns"] - r["replay_ns"] for r in continuous])
        for field in ("draws", "prepare_ns", "prepare_cpu_ns", "begin_ns", "pack_ns", "record_ns",
                      "compile_ns", "emit_ns", "submit_ns", "validation_ns", "replay_ns", "wait_ns",
                      "wall_ns", "cpu_ns", "gpu_ns", "end_interval_ns", "latency_ns", "t1_B", "t2_B", "peak_B"):
            series = frames[WARM + n:] if field == "latency_ns" else continuous
            percentiles(result, field, [r[field] for r in series])
        if self.routes:
            for field in ("instance_ns", "pre_ns", "render_ns"):
                percentiles(result, field, [r[field] for r in continuous if field in r])
        if recording:
            for field in ("packets", "requests", "useful_B"):
                percentiles(result, field, [f[field] for f in continuous])
            for stage in (*STAGES, *NESTED, "lower", "validation", "replay", "wait"):
                field = stage + "_ns"
                percentiles(result, field, [f[field] for f in continuous] if c.binary not in BARE else [])
            percentiles(result, "drain_ns", [f["latency_ns"] - f["wall_ns"] for f in frames[WARM + n:]])
        return result


def report(group: str, data: bytes, cases: Iterator[tuple[str, int, Trial]] | None = None) -> bytes:
    checks = Checks(group in PLACEMENT_GROUPS or group in ("addressing", "recording"))
    stream = io.BytesIO(data)
    header = stream.readline()
    rows: list[Result] = []
    for phase, repeat, case in matrix(group) if cases is None else cases:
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
    if group in ("graphs", "graph-repeat"):
        require(all(row["placement"] == "matched" for row in rows), "graph placement mismatch")
    if group == "modes":
        rows.extend(dict(case=c.name(), **result) for c, result in checks.bindings.items())
    output = io.StringIO()
    writer = csv.DictWriter(output, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    return output.getvalue().encode()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("group", choices=(*PLACEMENT_GROUPS, "addressing", "recording", "modes", "variants", "bins", "core", "graphs", "graph-repeat", "scale", "threads"))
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
