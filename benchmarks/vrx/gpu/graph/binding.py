"""Audit 8B binding checks and recheck the allocator comparison independently."""
import csv
import gzip
from hashlib import sha256
from itertools import product
import os
from pathlib import Path
from statistics import median
import subprocess
import sys
import tempfile
from typing import Iterator, NamedTuple

from paired import WARM, expected, fields, require

VARIANTS = ("old", "pairs", "slots", "reads", "current")
COUNT = ("pairs", "sort", "checks", "ranges", "slot", "length")


class Case(NamedTuple):
    run: int
    api: str
    scene: str
    version: str
    mmap: int


def cases() -> Iterator[Case]:
    for api, scene, variant in product(("sdl", "vulkan"), ("unique", "resident"), VARIANTS):
        yield Case(0, api, scene, variant, 0)
    order = list(product(("sdl", "vulkan"), (0, 131072, 32 << 20), ("7i", "fresh", "plan")))
    for trial in range(1, 3):
        for api, threshold, version in order:
            yield Case(trial, api, "reads", version, threshold)
        order.reverse()


def collect(root: Path, archive: Path) -> None:
    log = bytearray()
    with tempfile.TemporaryDirectory() as work:
        for c in cases():
            print(c, file=sys.stderr, flush=True)
            env = dict(os.environ, VK_ADD_LAYER_PATH=str(root), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
            for key in ("VRX_USE_PLAN", "MALLOC_MMAP_THRESHOLD_", "MALLOC_TRIM_THRESHOLD_", "GLIBC_TUNABLES"):
                env.pop(key, None)
            if c.mmap:
                env.update(MALLOC_MMAP_THRESHOLD_=str(c.mmap), MALLOC_TRIM_THRESHOLD_=str(64 << 20))
            if c.version not in ("7i", "fresh"):
                env["VRX_USE_PLAN"] = "1"
            name = "resident-7i" if c.version == "7i" else "resident-current" if c.run else "probe-" + c.version
            data = subprocess.check_output([root / name, c.api, c.scene], env=env, cwd=work)
            image = Path(work) / c.scene
            digest = sha256(image.read_bytes()).hexdigest()
            image.unlink()
            log.extend(f"{c} image={digest}\n".encode() + data)
    with archive.open("xb") as out:
        out.write(gzip.compress(log, mtime=0))
    require(gzip.decompress(archive.read_bytes()) == log, archive)


def check(archive: Path) -> None:
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow([*Case._fields, "minor_faults", "fps", "cpu_ns", "partition_ns", "bind_ns",
                     "sharing_ns", "permissions_ns", *COUNT])
    device = ""
    with gzip.open(archive, "rt") as lines:
        for c in cases():
            n, digest, work = expected(c.scene)
            require(next(lines).strip() == f"{c} image={digest}", c)
            name = next(lines).strip()
            device = device or name
            require(name == device and name.startswith("timestamp_device="), c)
            size = WARM + n
            probe = [] if c.run else [fields(next(lines)) for _ in range(size)]
            totals = fields(next(lines))
            require(totals.get("builds", 0) == int(c.version not in ("fresh", "7i")), c)
            frames = [fields(next(lines)) for _ in range(size)]
            for i, frame in enumerate(frames):
                gpu = fields(next(lines))
                require(frame["frame"] == gpu["gpu_frame"] == i + 1 and gpu["gpu_ns"] > 0, c)
                require([frame[k] for k in ("inputs", "draws", "dispatches", "instances",
                        "copies", "transfer_B", "t1_B", "t2_B")] == work, c)
                require(gpu["regions"] == work[4] and gpu["bytes"] == work[5], c)
            steady = frames[WARM:]
            row: list[object] = [*c, totals["minor_faults"]]
            if c.run:
                row.extend([round(1e9*n/totals["elapsed_ns"], 2), round(totals["process_ns"]/n)])
            else:
                row.extend(["", ""])
            row.extend(median(frame[k] for frame in steady) for k in ("partition_ns", "bind_ns"))
            if probe:
                counts = [probe[0][k] for k in COUNT]
                require(all([p[k] for k in COUNT] == counts for p in probe), c)
                if c.scene == "unique":
                    require(counts[0] == (32896 if c.version in ("old", "reads") else
                                           16256 if c.version == "pairs" else 254), (c, counts))
                else:
                    require(counts[3] == (0 if c.version in ("reads", "current") else 30000), c)
                row.extend(median(p[k] for p in probe[WARM:]) for k in ("sharing", "permissions"))
                row.extend(counts)
            else:
                row.extend([""] * (2 + len(COUNT)))
            writer.writerow(row)
        require(next(lines, "") == "", "extra records")


if __name__ == "__main__":
    directory = Path(sys.argv[1]).resolve()
    data_path = directory / "binding.log.gz"
    if "--run" in sys.argv:
        collect(directory, data_path)
    check(data_path)
