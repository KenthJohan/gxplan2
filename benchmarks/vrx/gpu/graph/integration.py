"""Collect and replay milestone 8's matched graph windows and transient audits."""
import argparse
import csv
import gzip
from hashlib import sha256
from itertools import product
from math import ceil
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from typing import Iterator, NamedTuple

from paired import WARM, require

DATA = Path(__file__).resolve().parents[4] / "docs/data"
BASE = DATA / "vrx-84/graph"
N = 101
OLD = ("7f", "7h", "7i")
CHAINS = ("chain", "many", "cut")
OWNED = ("combined", "partial", "culled")
POLICIES = ("plan", "rebuild", "separate", "independent", "adaptive")
TIMES = ("build_ns", "partition_ns", "compile_ns", "frame_ns", "gpu_ns", "latency_ns")
WORK = ("inputs", "draws", "instances", "dispatches", "groups", "passes", "loads", "stores",
        "copies", "transfer_B", "t1_B", "t2_B", "peak_B")
MEMORY = ("peak_live", "bound", "allocated", "retained", "hits", "misses", "aliases")


class Trial(NamedTuple):
    run: int
    api: str
    mode: int
    scene: str
    path: str

    def name(self) -> str:
        return "-".join(map(str, self))


def rows(file: str) -> list[dict[str, str]]:
    with (BASE / file).open() as f:
        return list(csv.DictReader(f))


HISTORY = {r["scene"]: r for r in rows("audit.csv") if r["backend"] == "sdl" and r["mode"] == "0"}
CHAIN = {(r["scene"], int(r["mode"]), r["policy"]): r for r in rows("chains.csv")
         if r["backend"] == "sdl" and r["path"] == "audit"}


def cases() -> Iterator[Trial]:
    order = []
    for api in ("sdl", "vulkan"):
        for scene in HISTORY:
            for path in (*OLD, "fresh", "plan"):
                if scene != "explicit" or path != "plan":
                    order.append(Trial(1, api, 0, scene, path))
        for mode, chain, variant in product((0, 1), CHAINS, ("fresh", "plan", "fresh-separate", "separate")):
            order.append(Trial(1, api, mode, chain, variant))
        for mode, scene, variant in product((0, 1), OWNED, POLICIES):
            case = Trial(1, api, mode, scene, variant)
            yield case._replace(run=0)
            order.append(case)
    yield from order
    yield from (c._replace(run=2) for c in reversed(order))


def digest(path: Path) -> dict[str, str]:
    return {f: h for h, f in (line.split() for line in path.read_text().splitlines())}


def verify_shaders(root: Path) -> None:
    expected = {}
    for build in (*OLD, "current", "separate"):
        base = DATA / "vrx-7h1/graph" if build == "7f" else BASE
        for file, value in digest(base / "shaders.sha256").items():
            expected[f"src-{build}/{file}"] = value
    require(digest(root / "shaders.sha256") == expected, "shader mismatch")


def expected_image(c: Trial) -> str:
    if c.scene in CHAINS:
        return digest(BASE / "chains.sha256")[f"merged-sdl-0/{c.scene}"]
    if c.scene in HISTORY:
        return digest(BASE / "outputs.sha256")[f"sdl-0/{c.scene}"]
    # Pixel centers under three eight-pixel triangles. The warmed run reads
    # the last three slots (frames 231..233). Audits read all nine.
    result = sha256()
    if c.scene == "combined":
        for i in range(231, 234) if c.run else range(9):
            image = bytearray(b"\x00\x00\xff\xff" * 4096)
            for x in (24, 32, 40):
                center = x + (-4 if i % 2 else 4)
                for y in range(29, 36):
                    half = (y - 27) // 2
                    for column in range(center - half, center + half):
                        offset = 4 * (64 * y + column)
                        image[offset:offset+4] = b"\x00\xff\x00\xff"
            result.update(image)
    return result.hexdigest()


def expected_work(c: Trial) -> dict[str, int]:
    separate = c.path.endswith("separate")
    if c.scene in OWNED:
        groups = {"combined": 4, "partial": 1, "culled": 0}[c.scene]
        passes = 2 if groups == 4 and not separate else groups
        copies = 0
        if groups:
            copies = (6 + groups if c.mode else 3 if c.path == "adaptive" else 6) + (2 if groups == 4 else 1)
        return dict(groups=groups, passes=passes, loads=passes - min(groups, 2), stores=passes,
                    inputs=4, draws=groups, instances=groups, dispatches=0, t1_B=320,
                    copies=copies, transfer_B={4: 432, 1: 360, 0: 0}[groups])
    chain = c.scene in CHAINS
    row = CHAIN[c.scene, c.mode, "separate" if separate else "merged"] if chain else HISTORY[c.scene]
    counts = {k: int(row[k]) for k in ("draws", "dispatches", "t1_B", "t2_B", "transfer_B")}
    packets = counts["t1_B"] // (136 if c.scene in ("reads", "unique", "small", "hidden") else 80)
    groups = int(row["live"]) - counts["dispatches"]
    passes = 1 if c.scene == "explicit" or (chain and not separate and c.scene != "cut") else groups
    return dict(counts, groups=groups, passes=passes, loads=passes - 1 if chain else 0, stores=passes,
                inputs=packets, instances=int(row["records_B"]) // 16 or packets, copies=int(row["regions"]))


def expected_pool(c: Trial, frame: int) -> tuple[int, ...]:
    if c.scene not in ("combined", "partial"):
        return (0,) * len(MEMORY)
    independent = c.path == "independent"
    full = c.scene == "combined"
    live = 64 * 64 * 4 + 24
    bound = live * (2 if independent and full else 1)
    cold = independent or frame <= 3
    misses = (4 if independent and full else 2) if cold else 0
    aliases = int(full and not independent and c.api == "vulkan")
    return (live, bound, bound if cold else 0, bound * min(frame, 3),
            (4 if full else 2) - misses, misses, aliases)


def effect_cases() -> Iterator[tuple[Trial, bool]]:
    for c in cases():
        if not c.run:
            yield c, False
            if c.scene != "culled":
                yield c, True


def effects(root: Path, run: bool) -> None:
    """Replay the positive and negative controls with the same work checks."""
    archive = root / "effects.log.gz"
    if run:
        log = bytearray()
        with tempfile.TemporaryDirectory() as work:
            for c, omit in effect_cases():
                env = dict(os.environ, VK_ADD_LAYER_PATH=str(root / "effect"),
                           VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing", VK_LAYER_VALIDATE_SYNC="1")
                env.pop("VRX_OMIT_EFFECT", None)
                if omit:
                    env["VRX_OMIT_EFFECT"] = "1"
                separate = c.path == "separate"
                cmd = [str(root / ("separate" if separate else "current")), c.api, str(c.mode),
                       c.scene, "plan" if separate else c.path, "audit"]
                result = subprocess.run(cmd, cwd=work, env=env, capture_output=True, check=True)
                require(not any(word in result.stderr + result.stdout for word in
                                (b"VUID-", b"Validation Error", b"SYNC-HAZARD", b"ERROR / SPEC")), c)
                image = Path(work) / c.scene
                stamp = sha256(image.read_bytes()).hexdigest()
                image.unlink()
                log.extend(f"case={c.name()} omit={int(omit)} image={stamp}\n".encode() + result.stdout)
        with archive.open("xb") as out:
            out.write(gzip.compress(log, mtime=0))
        require(gzip.decompress(archive.read_bytes()) == log, archive)
    print("api,mode,scene,policy,omit,frames,accepted,min_samples,max_samples")
    with gzip.open(archive, "rt") as lines:
        device = ""
        for c, omit in effect_cases():
            require(next(lines).strip() == f"case={c.name()} omit={int(omit)} image={expected_image(c)}", c)
            name = next(lines).strip()
            device = device or name
            require(name == device and name.startswith("timestamp_device="), c)
            count = 0 if c.scene == "culled" else 9
            data = [next(lines) for _ in range(10 + count)]
            window(c, iter(data))
            results = [fields(line) for line in data[10:]]
            passed = [a["effect_draws"] == 1 and a["samples"] > 0 for a in results]
            if omit:
                require(all(a["effect_draws"] == a["samples"] == 0 for a in results), c)
            require(passed == [not omit] * count, c)
            samples = [a["samples"] for a in results] or [0]
            print(c.api, c.mode, c.scene, c.path, int(omit), 9, sum(passed) if count else 9,
                  min(samples), max(samples), sep=",")
        require(next(lines, "") == "", "extra probe records")


def collect(root: Path) -> None:
    log = root / "samples.log"
    env = dict(os.environ, VK_ADD_LAYER_PATH=str(root), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing",
               VK_LAYER_VALIDATE_SYNC="1")
    with log.open("xb") as out, tempfile.TemporaryDirectory() as work:
        for c in cases():
            print(c.name(), file=sys.stderr, flush=True)
            binary = c.path if c.path in OLD else "separate" if c.path.endswith("separate") else "current"
            path = "plan" if c.path == "separate" else c.path
            args = [str(root / binary), c.api, str(c.mode), c.scene, path]
            if not c.run:
                args.append("audit")
            result = subprocess.run(args, cwd=work, env=env, capture_output=True)
            if result.stderr:
                sys.stderr.buffer.write(result.stderr)
            require(result.returncode == 0 and not any(word in result.stderr + result.stdout for word in
                    (b"VUID-", b"Validation Error", b"SYNC-HAZARD", b"ERROR / SPEC")), c)
            image = Path(work) / c.scene
            stamp = sha256(image.read_bytes()).hexdigest()
            require(stamp == expected_image(c), (c, stamp))
            image.unlink()
            out.write(f"case={c.name()} image={stamp}\n".encode() + result.stdout)
    data = log.read_bytes()
    archive = root / "samples.log.gz"
    with archive.open("xb") as output:
        output.write(gzip.compress(data, mtime=0))
    require(data == gzip.decompress(archive.read_bytes()), archive)


def fields(line: str) -> dict[str, int]:
    words = line.split()
    row = {k: int(v) for k, v in (word.split("=") for word in words)}
    require(len(words) == len(row) and min(row.values()) >= 0, line)
    return row


def window(c: Trial, lines: Iterator[str]) -> list[object]:
    totals = fields(next(lines))
    wall, cpu, setup = (totals[k] for k in ("elapsed_ns", "process_ns", "setup_ns"))
    reuse = c.path in ("plan", "independent", "adaptive", "separate")
    require((setup > 0) == reuse and (wall > 0 and cpu > 0) == bool(c.run), c)
    count = WARM + 2*N if c.run else 9
    frames = [fields(next(lines)) for _ in range(count)]
    expected = expected_work(c)
    rendered = c.scene != "culled"
    for i, a in enumerate(frames, start=1):
        key = (c, i)
        require(a["frame"] == i and all(a[k] == v for k, v in expected.items()), (key, a, expected))
        require((a["build_ns"] > 0) == (c.path == "rebuild") and
                0 < a["partition_ns"] <= a["compile_ns"] <= a["frame_ns"] - a["build_ns"], key)
        require((a["latency_ns"] >= a["frame_ns"]) if i > WARM + N else a["latency_ns"] == 0, key)
        require(a["t2_B"] == frames[0]["t2_B"] and (a["t2_B"] > 0) == rendered, key)
        if c.path not in OLD:
            require(tuple(a[k] for k in MEMORY) == expected_pool(c, i), (key, "capacity"))
        if rendered:
            gpu = fields(next(lines))
            require(gpu["gpu_frame"] == i and gpu["gpu_ns"] > 0 and gpu["native_passes"] == a["passes"]
                    and gpu["regions"] == a["copies"] and gpu["bytes"] == a["transfer_B"], (key, gpu))
            a["gpu_ns"] = gpu["gpu_ns"]
    if not c.run:
        return []
    steady = frames[WARM:WARM+N]
    require(wall >= sum(f["frame_ns"] for f in steady), c)
    summary: list[object] = [*c, setup, round(N*1e9/wall, 2) if rendered else "NA", round(cpu/N),
                             *(max(f[k] for f in steady) for k in WORK),
                             *(max(f.get(k, 0) for f in steady) for k in MEMORY)]
    for k in TIMES:
        values = sorted(f[k] for f in (frames[-N:] if k == "latency_ns" else steady) if k in f)
        summary.extend(values[ceil(N*p/100)-1] if values else "NA" for p in (50, 95, 99))
    return summary


def report(root: Path) -> None:
    verify_shaders(root)
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow([*Trial._fields, "setup_ns", "fps", "process_ns_per_frame", *WORK, *MEMORY,
                     *(f"{k}_p{p}" for k in TIMES for p in (50, 95, 99))])
    device = ""
    with gzip.open(root / "samples.log.gz", "rt") as lines:
        for c in cases():
            require(next(lines).strip() == f"case={c.name()} image={expected_image(c)}", c)
            current = next(lines).strip()
            device = device or current
            require(current.startswith("timestamp_device=") and current == device, c)
            result = window(c, lines)
            if result:
                writer.writerow(result)
        require(next(lines, "") == "", "extra records")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--run", action="store_true")
    parser.add_argument("--effects", action="store_true")
    args = parser.parse_args()
    directory = args.directory.resolve()
    if args.effects:
        effects(directory, args.run)
        sys.exit(0)
    if args.run:
        collect(directory)
    report(directory)
