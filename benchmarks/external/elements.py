"""Collect and replay equal-work material and incremental Flecs comparisons."""
import argparse
import csv
from functools import cache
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

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "flecs/tools"))
from patterns import ranges

TIMES = ("tracking", "mutation", "query", "propagate", "extract", "publish", "project",
         "group", "pack", "record", "compile", "replay", "submit", "total", "gpu_ns")
COUNTS = ("changed", "runs", "migrated", "replaced", "fetched", "packets", "emitted",
          "t1", "t2", "peak", "regions", "bytes")
PROBE = ("sharing", "permissions", "pairs", "sort", "checks", "ranges")
APIS = ("sdl", "vulkan")
VARIANTS = ("old", "pairs", "slots", "reads", "current")
PAGES = (0, 1, 8, 64)
RATES = (0, 1, 5, 10, 15, 20, 25, 50, 100)


class Trial(NamedTuple):
    api: str
    scene: str
    page: int
    imports: int
    rate: int
    scattered: int
    variant: str
    run: int = 0

    @property
    def n(self) -> int:
        return (21 if self.run else 6) if self.scene == "churn" else (101 if self.run else 9)

    @property
    def warm(self) -> int:
        return (4 if self.scene == "churn" else 5) if self.run else 0


def cases(group: str) -> Iterator[Trial]:
    order: list[Trial] = []
    if group == "churn":
        for api, rate, pattern, page in product(APIS, RATES, (0, 1), PAGES):
            order.append(Trial(api, "churn", page, 10, rate, pattern, "current"))
    else:
        for api in APIS:
            for n, variant in product((1, 4, 16, 64, 128, 256), VARIANTS):
                order.append(Trial(api, "single", 0, n, 0, 0, variant))
            for scene in ("ordinary", "bins"):
                for variant in VARIANTS:
                    order.append(Trial(api, scene, 0, 256, 0, 0, variant))
                order.append(Trial(api, scene, 1, 256, 0, 0, "current"))
    yield from order
    for run in range(1, 3 if group == "churn" else 5):
        for c in order if run % 2 else reversed(order):
            if run <= 2 or (c.scene != "single" and c.variant == "current"):
                yield c._replace(run=run)


def require(ok: bool, key: object) -> None:
    if not ok:
        raise ValueError(f"Element comparison failed {key}")


def collect(group: str, build: Path, out: Path) -> None:
    out.mkdir()
    raw = out / "samples.log"
    env = dict(os.environ, VK_ADD_LAYER_PATH=str(build), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
    with tempfile.TemporaryDirectory() as work, raw.open("xb") as log:
        for c in cases(group):
            print(c, file=sys.stderr, flush=True)
            binary = build / c.variant / ("time" if c.run else "probe")
            cmd = [str(binary), c.api, c.scene, *map(str, (c.page, c.imports, c.rate, c.scattered, c.n, int(not c.run)))]
            data = subprocess.check_output(cmd, cwd=work, env=env)
            image = Path(work) / "image.bgra"
            stamp = "-"
            if not c.run:
                require(image.stat().st_size == 800 * 600 * 4 * c.n, c)
                stamp = sha256(image.read_bytes()).hexdigest()
                image.unlink()
            log.write(f"{c} image={stamp}\n".encode() + data)
    data = raw.read_bytes()
    archived = out / "samples.log.gz"
    archived.write_bytes(gzip.compress(data, mtime=0))
    require(data == gzip.decompress(archived.read_bytes()), archived)


@cache
def expected(step: int, rate: int, scattered: int) -> tuple[int, ...]:
    runs = list(ranges(step, rate, bool(scattered)))
    sizes = [len(runs), 100000]
    for page in PAGES[1:]:
        end = total = 0
        for first, count in runs:
            begin = max(end, first // page * page)
            end = min(100000, (first + count + page - 1) // page * page)
            total += end - begin
        sizes.append(total)
    return tuple(sizes)


def fields(line: str) -> dict[str, int]:
    return {k: int(v) for k, v in (word.split("=") for word in line.split())}


def verify(c: Trial, i: int, row: dict[str, int]) -> None:
    churn = c.scene == "churn"
    n = 100000 if churn else 256 if c.scene == "single" else 10000
    require(row["step"] == row["gpu_frame"] == i and row["gpu_ns"] > 0, c)
    require(row["passes"] == row["regions"] == 1 and row["bytes"] == 80*n and
            row["native_instances"] == n and row["native_draws"] == row["emitted"], (c, row))
    require(row["t1"] == 80*row["packets"] and row["pack"] > 0, c)
    if churn:
        sizes = expected(i, c.rate, c.scattered)
        require(row["changed"] == 1000*c.rate and row["runs"] == sizes[0] and
                row["migrated"] == row["replaced"] == 10*c.rate and
                row["fetched"] == sizes[1 + PAGES.index(c.page)], (c, row, sizes))
        require(0 < row["packets"] <= 10 and row["tracking"] > 0, c)
    else:
        require(row["packets"] == (10000 if c.scene == "ordinary" else 256) and row["emitted"] == 256, c)
    if c.run:
        require(row["image"] == row["ids"] == 0, c)
    else:
        if n == 10000:
            # Strict external 8.5 material control, identical shader and geometry.
            require(row["image"] == 0xd36e4a91, (c, row))
        require(row["image"] != 0 and row["ids"] != 0, c)
        require(row["ranges"] == (row["packets"] if c.variant in ("current", "reads") else 4*row["packets"]), c)


def report(group: str, root: Path) -> None:
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow([*Trial._fields, "n", "fps", "cpu_ns", "setup", "plan", "plan_B", "retained", *COUNTS,
                     *PROBE, *(f"{k}_p{p}" for k in TIMES for p in (50, 95, 99))])
    images: dict[tuple[str, int, int], str] = {}
    seen: dict[tuple[str, int, int, int], list[int]] = {}
    device = ""
    with gzip.open(root / "samples.log.gz", "rt") as lines:
        for c in cases(group):
            name, digest = next(lines).strip().split(" image=")
            require(name == str(c), (name, c))
            scene = "materials" if c.scene in ("bins", "ordinary") else c.scene
            if c.run:
                require(digest == "-", c)
            else:
                require(len(digest) == 64 and images.setdefault((scene, c.rate, c.scattered), digest) == digest, c)
            header = [next(lines).strip() for _ in range(1 if c.run else 2)]
            stamp = next(line for line in header if line.startswith("timestamp_device="))
            device = device or stamp
            require(stamp == device, c)
            plan = 0
            if not c.run:
                plan = fields(next(line for line in header if line.startswith("allocations=")))["plan_B"]
                require(plan > 0, c)
            probes = [] if c.run else [fields(next(lines)) for _ in range(c.n)]
            setup = fields(next(lines))
            require(setup["plan"] > 0 and (setup["retained"] > 0) == bool(c.page), c)
            frames = [fields(next(lines)) for _ in range(c.warm+c.n)]
            for i, row in enumerate(frames):
                row.update(fields(next(lines)))
                if probes:
                    row.update(probes[i])
                verify(c, i+1, row)
                key = (c.scene, c.rate, c.scattered, i)
                work = [row[k] for k in ("changed", "runs", "packets", "emitted", "t1", "t2", "bytes")]
                require(seen.setdefault(key, work) == work, (c, row))
            steady = frames[c.warm:]
            require(setup["wall"] >= sum(r["total"] for r in steady), c)
            writer.writerow([*c, c.n, round(1e9*c.n/setup["wall"], 2) if c.run else "",
                             round(setup["cpu"]/c.n) if c.run else "", setup["setup"], setup["plan"], plan,
                             setup["retained"], *(sorted(r[k] for r in steady)[c.n//2] for k in COUNTS),
                             *(sorted(r[k] for r in probes)[c.n//2] if probes else "" for k in PROBE),
                             *(sorted(r[k] for r in steady)[ceil(p*c.n/100)-1] if c.run else ""
                               for k in TIMES for p in (50, 95, 99))])
        require(next(lines, "") == "", "extra records")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("group", choices=("materials", "churn"))
    parser.add_argument("out", type=Path)
    parser.add_argument("build", type=Path, nargs="?")
    args = parser.parse_args()
    if args.build:
        collect(args.group, args.build.resolve(), args.out)
    report(args.group, args.out)
