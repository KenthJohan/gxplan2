"""7H.3. Collect or recheck four-frame audits and paired optimized frames."""
import argparse
import csv
import gzip
import io
import os
import tempfile
from pathlib import Path
from typing import Iterator

from integrated import (Checks, Trial, VRX_PATHS, check_bindings, collect, percentiles, save)
from native import MATCHED, UNIQUE, VRX, breakdown
from samples import pair_frames, require

GROUPS = {"reuse": ("7g", "matrix", "owner", "frozen"),
          "lookup": ("7g", "matrix", "bytes", "next", "owner"),
          "selection": ("7g", "owner", "frozen")}
OFFSETS = (0, 48)
Case = tuple[str, int, int, int, Trial]


def cases(group: str) -> Iterator[Case]:
    for scene in ((0,) if group == "reuse" else (0, UNIQUE)):
        yield "probe", 0, 1, 0, Trial(scene, 10000, VRX, MATCHED, "7g-0")
    workloads = [(0, n, p) for n in (1, 100, 10000) for p in (0, 1)]
    if group != "reuse":
        workloads.append((UNIQUE, 1, 0))
    trials = [(n, p, Trial(scene, 10000, api, binary=f"{arm}-{offset}"))
              for scene, n, p in workloads for api in VRX_PATHS
              for offset in OFFSETS for arm in GROUPS[group]]
    for n, p, case in trials:
        yield "probe", 0, n, p, case
        if case.binary.endswith("-0"):
            yield "reference", 0, n, p, case
    for run in (1, 2):
        for phase in (("time", "light") if run == 1 else ("light", "time")):
            for n, p, case in trials if run == 1 else reversed(trials):
                yield phase, run, n, p, case


def collect_cases(group: str, build: Path, path: Path) -> None:
    with tempfile.TemporaryDirectory() as work, path.open("xb") as log:
        for phase, run, n, p, case in cases(group):
            os.environ.update(VRX_ARRAYS=str(n), VRX_PERMUTED=str(p),
                              VRX_REFERENCE=str(int(phase == "reference")))
            data = collect(build, Path(work), "probe" if phase == "reference" else phase, case)
            log.write(f"case={phase}-{run}-{n}-{p}-{case.name()}\n".encode() + data)
            log.flush()


def summary(group: str, data: bytes) -> bytes:
    checks = Checks(validation=True, allocation=True)
    reference: dict[tuple[int, int, int], tuple[int, ...]] = {}
    out = io.StringIO()
    writer: csv.DictWriter[str] | None = None
    samples = data.split(b"case=")[1:]
    for (phase, run, n, p, case), block in zip(cases(group), samples, strict=True):
        header, body = block.split(b"\n", 1)
        require(header.decode() == f"{phase}-{run}-{n}-{p}-{case.name()}", "trial order")
        if phase == "reference":
            lines = iter(body.decode().splitlines())
            require(next(lines) == checks.device, "reference device")
            for frame in (1, 4):
                require(next(lines) == checks.images[case.scene, case.inputs, frame], "reference image")
            next(lines)
            for f in pair_frames(lines, case.name(), 4):
                check_bindings(case, f)
                require(f["draws"] == f["native_draws"] == f["native_instances"] == 10000 and
                        f["passes"] == 1 and f["t1_B"] == 800000, "reference work")
                require(breakdown(f) == {(14, 1): (10000 + n, 800000)}, "reference uploads")
                digest = (f["t2_B"], f["digest"], f["decoded"], f["records"])
                key = (case.scene, n, f["frame"])
                require(reference.setdefault(key, digest) == digest and
                        checks.decoded[case.scene, case.mode, f["frame"]][1] == f["records"], "reference mismatch")
            require(next(lines, "") == "", "extra reference frames")
            continue
        row = checks.check(phase, run, case, body)
        if row:
            require(row["t2_B_p50"] == (680140 if case.scene == UNIQUE else 208), "T2 bytes")
            row.update(arrays=n, order="permuted" if p else "ordered", table_B=160000)
            frames = pair_frames(iter(body.decode().splitlines()[2:]), case.name(), 207)
            percentiles(row, "instance_ns", [f["instance_ns"] for f in frames[5:106]])
            if group == "reuse":
                width = {"owner": 8, "frozen": 16}.get(case.binary.split("-")[0], 0)
                for f in frames:
                    require(f["capacity_B"] == f["selection_B"] == 10000 * width, "selection bytes")
                    require(f["reserve_ns"] + f["walk_ns"] <= f["allocate_ns"] <= f["compile_ns"]
                            and (f["walk_ns"] > 0) == bool(width), "selection stages")
                for field in ("allocate_ns", "reserve_ns", "walk_ns", "selection_B", "capacity_B"):
                    percentiles(row, field, [f[field] for f in frames[5:106]])
                row["cold_reserve_ns"] = frames[0]["reserve_ns"]
            if writer is None:
                writer = csv.DictWriter(out, list(row), lineterminator="\n")
                writer.writeheader()
            writer.writerow(row)
    return out.getvalue().encode()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("group", choices=GROUPS)
    parser.add_argument("directory", type=Path)
    parser.add_argument("build", type=Path, nargs="?")
    args = parser.parse_args()
    base = args.directory / args.group
    if args.build:
        args.directory.mkdir(exist_ok=True)
        collect_cases(args.group, args.build.resolve(), base.with_suffix(".raw"))
        save(base.with_suffix(".log.gz"), base.with_suffix(".raw").read_bytes())
    result = summary(args.group, gzip.decompress(base.with_suffix(".log.gz").read_bytes()))
    if args.build:
        save(base.with_suffix(".csv.gz"), result)
    else:
        print(result.decode(), end="")
