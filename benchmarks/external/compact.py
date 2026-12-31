"""Matched compact recording controls. Omit builds for strict log replay."""
import argparse
import csv
import gzip
import io
from pathlib import Path
from tempfile import TemporaryDirectory
from typing import Iterator, NamedTuple

import grouping as ids
from integrated import Checks, NATIVE, Result, Trial, collect, percentiles, save
from native import ROCKS, UNIQUE, VRX
from paired_graphs import trials
from samples import N, WARM, numbers, require

DISPUTED = Path("docs/data/vrx-9b2/pairs/stages.txt")


class Run(NamedTuple):
    arm: str
    repeat: int
    phase: str
    trial: Trial
    case: ids.Case | None = None


def ordinary(group: str) -> Iterator[Run]:
    # The same reference probes precede each pair series. Reverse both
    # pair order and which executable goes first, independently.
    for phase, repeat, trial in trials(DISPUTED):
        # Recheck the two layout-sensitive release results and the two
        # SDL plan diagnostics with their original binaries and probes.
        if group == "confirm" and trial.scene == ids.MATERIALS:
            continue
        if group == "resolve" and (trial.api != VRX or trial.scene == ROCKS):
            continue
        if not repeat:
            arms = ["base"] if group == "before" else ["base", "linked"]
        elif group == "before":
            if repeat != 1:
                continue
            arms = ["base"]
        else:
            ab, aa = ["before", "after"], ["self1", "self2"]
            if repeat % 2 == 0:
                ab.reverse()
                aa.reverse()
            arms = ab + aa if repeat in (1, 4) else aa + ab
        for arm in arms:
            yield Run(arm, repeat, phase, trial)


def recording(group: str) -> Iterator[Run]:
    cases = []
    active = group in ("active", "choice")
    sources = [ids.Input(ids.MATERIALS, "sorted", 256), ids.Input(ROCKS, "sorted", 10),
               ids.Input(UNIQUE, "sorted", 1), ids.Input(ids.UI, "sorted", 10),
               ids.Input(ids.MATERIALS, "hash", 256)]
    if active:
        sources.append(ids.Input(ids.MATERIALS, "sorted", 1, cap=64))
    for source in sources:
        phase = "audit" if source.scene == ROCKS else "probe"
        ref = ids.candidate(source, "reference", VRX, "slices")
        yield Run("reference", 0, phase, ref.trial, ref)
        variants = [("slices", 0)]
        if source.scene in (ids.MATERIALS, ROCKS) and not source.cap:
            variants.append(("plan", 0))
            if active and source.order == "sorted":
                variants.append(("slices", 4))
        for variant, workers in variants:
            methods = ["ordinary"]
            if active:
                if source.scene == ids.MATERIALS and variant == "slices" and not (source.cap or workers):
                    methods.append("singleton")
                methods.append("compact" if source.order == "hash" else "linear")
            for api in (VRX, NATIVE) if group == "choice" else (NATIVE,):
                for method in methods:
                    case = ids.candidate(source, method, api, variant)
                    case = case._replace(trial=case.trial._replace(workers=workers))
                    yield Run(method, 0, phase, case.trial, case)
                    cases.append(case)
    for repeat in range(1, 2 if group == "before" else 5):
        for case in cases if repeat % 2 else cases[::-1]:
            yield Run(case.method, repeat, "light", case.trial, case)


def execute(group: str, out: Path, builds: list[Path]) -> None:
    active = group in ("active", "choice")
    if builds:
        require(len(builds) == (1 if active else 2 if group == "before" else 4), "build count")
        out.mkdir()
    checks, logical = Checks(), ids.Check()
    rows: list[Result] = []
    with TemporaryDirectory() as work:
        for name, series in (("ordinary", ordinary(group)), ("ids", recording(group))):
            if (name == "ordinary" and active) or (name == "ids" and not active and group != "before"):
                continue
            path = out / (name + ".log.gz")
            log = io.BytesIO() if builds else io.BytesIO(gzip.decompress(path.read_bytes()))
            header = log.readline()
            for arm, repeat, phase, trial, case in series:
                profile = case.profile() if case else ""
                label = f"case={arm}-{repeat}-{phase}-{profile}-{trial.name()}\n".encode()
                if builds:
                    print(label.decode().strip(), flush=True)
                    # Two adjacent AB/BA repeats per independently rebuilt pair.
                    offset = 2 if len(builds) == 4 and repeat > 2 else 0
                    build = builds[-1 if case else offset + int(arm in ("linked", "after"))]
                    data = collect(build.resolve(), Path(work), phase, trial, profile)
                    log.write(label + data)
                else:
                    require(header == label, f"out of order {label!r}")
                    block = io.BytesIO()
                    for header in log:
                        if header.startswith(b"case="):
                            break
                        block.write(header)
                    else:
                        header = b""
                    data = block.getvalue()
                row = logical.inspect(data, phase, repeat, case) if case else checks.check(phase, repeat, trial, data)
                if not case and not repeat:
                    require(all(probe["placement"] == "matched" for probe in checks.bindings.values()),
                            "ordinary transfer placement changed")
                if row:
                    row["arm"] = arm
                    row["host_fps"] = f'{1e9 * N / (int(row["window_end"]) - int(row["window_start"])):.3f}'
                    if active:
                        row["workers"] = trial.workers
                        frames = [numbers(line) for line in data.decode().splitlines() if line.startswith("resolve_ns=")]
                        require(len(frames) == WARM + 2 * N, "missing frames")
                        for f in frames:
                            require(f["requests"] == 1 + f["draws"], "changed table count")
                            require(f["selections"] == trial.inputs, "selection count")
                            if trial.scene in (ids.UI, UNIQUE):
                                require(f["packets"] == trial.inputs, "negative control grouped")
                            if trial.scene == ids.MATERIALS and arm in ("linear", "compact"):
                                require(case is not None and f["packets"] == case.source.materials,
                                        "expected one recording header per material")
                            if trial.scene == ROCKS and arm == "linear":
                                # Vrx.c rotates residues 1..step of each 100 IDs.
                                # Two 50-ID meshes become four runs except when
                                # aligned, or when the shifted range spans a seam.
                                step = f["frame"] % 100
                                headers = f["draws"] if step in (0, 49, 99) else trial.inputs // 25
                                require(f["packets"] == headers, "asteroid run count")
                        for field in ("record_ns", "allocate_ns", "copy_ns"):
                            key = "produce_ns" if field == "record_ns" else field
                            percentiles(row, key, [f[field] for f in frames[WARM:WARM + N]])
                    if group in ("stages", "resolve"):
                        frames = [numbers(line) for line in data.decode().splitlines() if line.startswith("resolve_ns=")]
                        require(len(frames) == WARM + 2 * N, "missing stages")
                        for stage in ("resolve", "gather", "packet", "partition", "sort", "batch", "allocate", "copy"):
                            percentiles(row, stage + "_ns", [f[stage + "_ns"] for f in frames[WARM:WARM + N]])
                    rows.append(row)
            if builds:
                save(path, log.getvalue())
            else:
                require(not header, "extra case")
    stream = io.StringIO()
    writer = csv.DictWriter(stream, fieldnames=list(dict.fromkeys(k for row in rows for k in row)), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    summary = stream.getvalue().encode()
    target = out / "summary.csv"
    if len(summary) >= 100 * 1024:
        target = out / "summary.csv.gz"
        if builds:
            save(target, summary)
        require(gzip.decompress(target.read_bytes()) == summary, "summary changed")
    else:
        if builds:
            target.write_bytes(summary)
        require(target.read_bytes() == summary, "summary changed")
    print(checks.device or logical.device, len(rows), "timings")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("group", choices=("before", "gate", "stages", "confirm", "resolve", "active", "choice"))
    parser.add_argument("out", type=Path)
    parser.add_argument("builds", type=Path, nargs="*")
    args = parser.parse_args()
    execute(args.group, args.out, args.builds)
