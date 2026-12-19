"""Run and independently check the 6K.1 matrix. Omit BUILD to replay saved results."""
import argparse
import csv
import gzip
import io
import os
import re
from pathlib import Path
import subprocess
import sys
import tempfile
from typing import Iterator, NamedTuple

from samples import TOTAL, check_frames, numbers, require, statistics

VRX, SDL, BGFX, VULKAN = 0, 1, 2, 5
UNIQUE, ROCKS = 1, 3
MATCHED, RESIDENT, AUTOMATIC, BINNED = range(4)


class Case(NamedTuple):
    scene: int
    api: int
    variant: str = "default"
    mode: int = RESIDENT


def experiments() -> Iterator[Case]:
    for api in (SDL, VULKAN, BGFX):
        yield Case(ROCKS, api)
        yield Case(ROCKS, api, "material")
    for variant in ("cache-material", "cache-frame", "cached", "push", "shader",
                    "slots", "host-uniform", "uncached-upload", "broad"):
        yield Case(ROCKS, VULKAN, variant)
    for variant in ("slices", "first-index", "base-vertex", "default"):
        for api in (SDL, VULKAN):
            yield Case(UNIQUE, api, variant)


def matrix(placement: bool = False) -> Iterator[tuple[str, int, Case]]:
    if placement:
        cases = [Case(ROCKS, SDL), Case(ROCKS, BGFX)]
        cases.extend(Case(ROCKS, VULKAN, v) for v in
                     ("default", "uncached-upload", "local-upload", "local-copy"))
    else:
        cases = list(experiments())
    for phase in ("validate", "audit"):
        for scene in ((ROCKS,) if placement else (ROCKS, UNIQUE)):
            yield phase, 0, Case(scene, VRX, mode=MATCHED)
        if phase == "audit" and not placement:
            # Together with strict VRX, SDL and bgfx resident, these
            # cover all eight original asteroid paths at wraparound.
            for api in (SDL, BGFX):
                yield phase, 0, Case(ROCKS, api, mode=MATCHED)
            for mode in (AUTOMATIC, RESIDENT, BINNED):
                yield phase, 0, Case(ROCKS, VRX, mode=mode)
        for case in cases:
            if phase == "audit" or case.api != BGFX:
                yield phase, 0, case
    for run in range(1, 5):
        for case in (cases if run % 2 else cases[::-1]):
            yield "time", run, case


def check_bindings(c: Case, row: dict[str, int]) -> None:
    n = row["draws"]
    v = c.variant
    require(row["vk_pipeline"] == 1 and row["vk_sets"] == 4 * n, "pipeline/sets")
    require(row["vk_vertex"] == (n if v in ("slices", "first-index") else 1), "vertex")
    require(row["vk_index"] == (n if v in ("slices", "base-vertex") else 1), "index")
    require(row["addresses"] == n and row["per_page"] > 0, "offset audit")
    frame = v in ("cache-frame", "cached")
    pages = (n - 1) // row["per_page"] + 1
    require(row["storage_writes"] == (0 if frame else 2), "storage sets")
    require(row["uniform_writes"] == (0 if frame or v == "push" else pages), "uniform sets")
    require(row["pushes"] == (n if v == "push" else 0), "push constants")
    images = 1 if c.scene == UNIQUE else 10 if v == "material" else 1000
    require(row["material_writes"] == (0 if v in ("cached", "cache-material") else images),
            "material sets")


def label(phase: str, run: int, c: Case) -> str:
    return f"case={phase}-{run}-{c.scene}-{c.api}-{c.mode}-{c.variant}"


def readbacks(phase: str, scene: int) -> tuple[int, ...]:
    if phase == "time":
        return ()
    if phase == "validate":
        return (1, 4)
    return (1, 49, 50, 99, 100, 106, 207) if scene == ROCKS else (1, 106, 207)


RTX = "timestamp_device=NVIDIA GeForce RTX 5080"
UNKNOWN = 2 ** 32 - 1
Breakdown = dict[tuple[int, int], tuple[int, int]]


def breakdown(row: dict[str, int]) -> Breakdown:
    if "pairs" not in row:
        # Legacy logs captured one copy only. Never infer the placement
        # of other regions from that observation.
        require(row["regions"] == 1 and "src_flags" in row and "dst_flags" in row,
                "incomplete legacy placement")
        return {(row["src_flags"], row["dst_flags"]): (1, row["bytes"])}
    result: Breakdown = {}
    require(0 <= row["pairs"] <= row["regions"], "invalid placement bucket count")
    for i in range(row["pairs"]):
        pair = row[f"src{i}"], row[f"dst{i}"]
        values = row[f"regions{i}"], row[f"bytes{i}"]
        require(pair not in result and 0 <= min(pair) <= max(pair) <= UNKNOWN and min(values) > 0, "invalid placement bucket")
        result[pair] = values
    require(sum(v[0] for v in result.values()) == row["regions"] and
            sum(v[1] for v in result.values()) == row["bytes"], "placement totals")
    return result


def placement_status(expected: Breakdown | None, observed: Breakdown) -> str:
    if expected is None or any(UNKNOWN in key for key in observed):
        return "unknown"
    return "matched" if observed == expected else "changed"


def rtx_source(api: int, variant: str) -> int:
    """Source flags on this device for the original external paths."""
    if api == VULKAN:
        return {"uncached-upload": 6, "local-upload": 7, "local-copy": 7}.get(variant, 14)
    return {VRX: 14, SDL: 14, BGFX: 7}[api]


def summary(lines: Iterator[str], placement: bool) -> Iterator[dict[str, str | int]]:
    images: dict[tuple[int, int], str] = {}
    device = ""
    for phase, run, c in matrix(placement):
        name = label(phase, run, c)
        require(next(lines) == name, f"missing or out of order {name}")
        adapter = next(lines)
        device = device or adapter
        require(device.startswith("timestamp_device=") and adapter == device, name)
        for k in readbacks(phase, c.scene):
            image = next(lines)
            require(re.fullmatch(rf"image={k} crc=[0-9a-f]{{8}}", image) is not None, name)
            require(images.setdefault((c.scene, k), image) == image, f"image mismatch at {name}")
        setup = numbers(next(lines))
        require(min(setup[k] for k in ("rss_B", "vk_B", "setup_ns")) > 0, name)
        total = 4 if phase == "validate" else TOTAL
        frames = check_frames(lines, name, c.mode, c.scene, c.api, total)
        for row in frames:
            require(("vk_sets" in row) == (phase == "audit"), name)
            if phase == "audit" and "pairs" in row:
                breakdown(row)
            if phase == "audit" and c.scene == UNIQUE and c.api == VRX:
                require(row["vk_vertex"] == row["vk_index"] == row["draws"], "strict slices")
            if phase == "audit" and c.mode == RESIDENT:
                if c.api in (VULKAN, SDL):
                    check_bindings(c, row)
                if placement:
                    expected = {(rtx_source(c.api, c.variant), 1): (row["regions"], row["bytes"])}
                    require(device == RTX and placement_status(expected, breakdown(row)) == "matched",
                            "upload placement differs from archived 6K.1 control")
        if phase == "time":
            yield dict(variant=c.variant, **statistics(frames, setup, c.mode, run, c.scene, c.api))
    require(next(lines, "") == "", "extra records")


def collect(build: Path, tmp: Path, placement: bool) -> bytes:
    log = io.BytesIO()
    for phase, run, case in matrix(placement):
        name = label(phase, run, case)
        print(name, flush=True)
        layer = build / "audit" if phase == "audit" else build
        env = dict(os.environ, VK_ADD_LAYER_PATH=str(layer), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
        for key in ("VRX_AUDIT_DIRECT", "VRX_AUDIT_UNIQUE", "VRX_ASYNC_SUBMIT"):
            env.pop(key, None)
        if phase == "audit":
            env["LD_LIBRARY_PATH"] = os.pathsep.join(filter(None, (str(layer), env.get("LD_LIBRARY_PATH"))))
            if case.api in (SDL, VULKAN) and case.mode == RESIDENT:
                env["VRX_AUDIT_DIRECT"] = case.variant
        if phase == "validate":
            env["VK_INSTANCE_LAYERS"] += ":VK_LAYER_KHRONOS_validation"
            env["VK_LAYER_VALIDATE_SYNC"] = "1"
            env["VK_LOADER_DEBUG"] = "layer"
        reference = case.api == VRX and case.mode == MATCHED
        args = [str(build / "compare"), str(case.api), str(case.scene), str(case.mode),
                str(tmp / f"ref-{case.scene}"), str(int(reference)), case.variant, phase]
        result = subprocess.run(args, env=env, capture_output=True)
        if (result.returncode or b"Validation" in result.stdout + result.stderr or
                b"VUID-" in result.stdout + result.stderr):
            sys.stderr.buffer.write(result.stderr + result.stdout)
            raise RuntimeError(name)
        if phase == "validate":
            require(b"device layer \"VK_LAYER_KHRONOS_validation\"" in result.stderr,
                    f"validation layer missing at {name}: {result.stderr.decode()}")
        log.write((name + "\n").encode())
        log.write(result.stdout)
    return log.getvalue()


def report(data: bytes, placement: bool = False) -> str:
    rows = list(summary(iter(data.decode().splitlines()), placement))
    stream = io.StringIO()
    writer = csv.DictWriter(stream, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    return stream.getvalue()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    parser.add_argument("build", type=Path, nargs="?")
    parser.add_argument("--placement", action="store_true")
    args = parser.parse_args()
    out = args.out
    raw = out / "samples.log.gz"
    if args.build:
        out.mkdir()
        with tempfile.TemporaryDirectory() as work:
            original = collect(args.build.resolve(), Path(work), args.placement)
        raw.write_bytes(gzip.compress(original, mtime=0))
        require(gzip.decompress(raw.read_bytes()) == original, "archive mismatch")
        (out / "summary.csv").write_text(report(original, args.placement))
    else:
        sys.stdout.write(report(gzip.decompress(raw.read_bytes()), args.placement))
