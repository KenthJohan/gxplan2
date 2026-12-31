"""Audit the private grouping variant, then run and replay matched frame windows."""
import argparse
import csv
import gzip
import io
from pathlib import Path
import re
import tempfile
from typing import Iterator, NamedTuple

from integrated import (APIS, NATIVE, SCENES, VRX_PATHS, Result, Trial, check_bindings,
                        check_routes, collect, percentiles, placement, save, uploads)
from native import BINNED, MATCHED, RESIDENT, ROCKS, UNIQUE, VRX, breakdown, readbacks
from samples import N, TOTAL, WARM, numbers, pair_frames, require

METHODS = ("ordinary", "staged", "linear", "compact", "mesh", "runs", "bins", "singleton")
ORDERS = ("hash", "sorted", "blocks", "aba")
MATERIALS, UI = 2, 4


class Input(NamedTuple):
    scene: int
    order: str
    materials: int
    cap: int = 0


class Case(NamedTuple):
    source: Input
    method: str
    trial: Trial

    def profile(self) -> str:
        s = self.source
        return f"{METHODS.index(self.method)}-{ORDERS.index(s.order)}-{s.materials}-{s.cap}"

    def draws(self, frame: int) -> int:
        if self.trial.mode == MATCHED:
            return self.trial.inputs
        if self.source.order == "aba":
            return 6667 if self.method == "mesh" and self.source.cap == 2 else 10000
        if self.source.scene == MATERIALS:
            if self.source.cap:
                require(self.source.materials == 1, "split control must have a single run")
                return (self.trial.inputs + self.source.cap - 1) // self.source.cap
            return self.source.materials
        return self.trial.draws(frame)


def sources() -> Iterator[Input]:
    for m in (1, 8, 64, 256):
        for order in ORDERS[:1 if m == 1 else 3]:
            yield Input(MATERIALS, order, m)
    yield Input(ROCKS, "sorted", 10)
    yield Input(UNIQUE, "sorted", 1)
    yield Input(UI, "sorted", 10)
    for cap in (1, 2):
        yield Input(MATERIALS, "aba", 1, cap)


def methods(s: Input) -> tuple[str, ...]:
    if s.cap:
        return ("ordinary", "compact", "mesh")
    if s.scene in (UNIQUE, UI):
        return ("ordinary", "compact", "runs")
    return ("ordinary", "staged", "linear", "compact", "runs", "bins")


def candidate(s: Input, method: str, api: int, variant: str) -> Case:
    n = 50000 if s.scene == ROCKS else 10000
    mode = MATCHED if method == "reference" else BINNED if method == "bins" else RESIDENT
    return Case(s, "runs" if method == "reference" else method, Trial(s.scene, n, api, mode, variant=variant))


def matrix(group: str) -> Iterator[tuple[str, int, Case]]:
    cases = []
    for s in sources():
        if group == "order" and not s.cap:
            continue
        anchor = s == Input(MATERIALS, "hash", 256) or s.scene != MATERIALS
        if group == "repeat" and not (anchor or s.cap or s.materials == 1):
            continue
        variants = ("slices", "fresh", "plan") if anchor else ("slices",)
        phase = "audit" if s.scene == ROCKS else "probe"
        yield phase, 0, candidate(s, "reference", VRX, "slices")
        for api in VRX_PATHS:
            for variant in variants:
                for method in methods(s):
                    if group == "repeat" and method not in ("ordinary", "compact", "mesh"):
                        continue
                    case = candidate(s, method, api, variant)
                    yield phase, 0, case
                    cases.append(case)
    if group == "audit":
        return
    for run in range(1, 5 if group in ("repeat", "order") else 3):
        for case in (cases if run % 2 else cases[::-1]):
            yield "light" if group == "repeat" else "time", run, case


class Check:
    def __init__(self, singletons: bool = False) -> None:
        self.singletons = singletons
        self.device = ""
        self.images: dict[tuple[Input, int], str] = {}
        self.streams: dict[tuple[Input, int, bool, str], tuple[int, int]] = {}
        self.probes: dict[Case, dict[int, tuple[int, int, int]]] = {}

    def inspect(self, data: bytes, phase: str, run: int, case: Case) -> Result:
        s, method, c = case
        audit = phase in ("probe", "audit")
        ref = c.mode == MATCHED
        label = f"{case} {phase} {run}"
        lines = iter(data.decode().splitlines())
        device = next(lines)
        self.device = self.device or device
        require(device.startswith("timestamp_device=") and device == self.device, "device changed")
        if audit:
            for k in readbacks("validate" if phase == "probe" else phase, s.scene):
                image = next(lines)
                require(re.fullmatch(rf"image={k} crc=[0-9a-f]{{8}}", image) is not None, label)
                if ref:
                    self.images[s, k] = image
                require(self.images[s, k] == image, "image mismatch")
        setup = numbers(next(lines))
        require((setup["plan_ns"] > 0) == (c.variant == "plan") and
                0 <= setup["plan_ns"] <= setup["setup_ns"], "cold plan")
        frames = pair_frames(lines, label, 4 if phase == "probe" else TOTAL)
        require(next(lines, "") == "", label)
        ids = method not in ("runs", "bins")
        for f in frames:
            k = f["frame"]
            check_routes(c, f, phase)
            require((f["regions"], f["bytes"]) == uploads(c) and f["passes"] == 1, label)
            require(f["draws"] == case.draws(k), f"draws {label} frame {k}")
            if phase == "light":
                require("native_draws" not in f and "native_instances" not in f, label)
            else:
                require(f["native_draws"] == f["draws"] and f["native_instances"] == c.inputs, label)
            require(f["selections"] == (c.inputs if ids else f["packets"]), "lost selections")
            if method in ("ordinary", "staged"):
                require(f["packets"] == c.inputs and f["t1_B"] == 80 * c.inputs, label)
            if method in ("runs", "bins"):
                require(f["t1_B"] == 80 * f["packets"], label)
            if method in ("compact", "linear", "mesh", "singleton"):
                if self.singletons or method == "singleton":
                    require(f["packets"] == c.inputs and f["t1_B"] == 104 * c.inputs, label)
                elif method == "mesh":
                    require(f["packets"] == 6667 and f["t1_B"] == 720032, label)
                size = 88 * f["packets"] + 12 * c.inputs
                require(size <= f["t1_B"] <= size + 4 * f["packets"], label)
            require(f["verified"] == (c.inputs if audit and not ref else 0) and
                    f["rejects"] == (3 if audit and not ref else 0), label)
            require(("pairs" in f) == audit, "wrong timestamp layer")
            if audit:
                require(placement(device, c, breakdown(f)) == "matched", label)
                if s.cap and not ref:
                    binds = (6667 if method == "mesh" else c.inputs) if s.order == "aba" else 1
                    sets = f["draws"] + 2 if c.api == NATIVE else 4 * f["draws"]
                    require(f["vk_pipeline"] == 1 and f["vk_sets"] == sets and
                            f["vk_vertex"] == f["vk_index"] == binds, label)
                elif not ref or s.scene != MATERIALS:
                    check_bindings(c, f)
                if ids:
                    identity = (s, k, c.variant != "slices", "mesh" if method == "mesh" else "stable")
                    stream = f["digest"], f["t2_B"]
                    require(self.streams.setdefault(identity, stream) == stream, "changed T2")
            # Flecs wrap changes run lengths and alignment. The full audit
            # covers every live asteroid frame. Static probes must agree.
            ordinal = k if s.scene == ROCKS else 1
            shape = f["packets"], f["t1_B"], f["t2_B"]
            if audit:
                self.probes.setdefault(case, {}).setdefault(ordinal, shape)
            require(self.probes[case][ordinal] == shape, f"changed shape {label} frame {k}")
            extra = f["count_ns"] + f["scatter_ns"]
            f["pack_ns" if method == "bins" else "record_ns"] -= extra
            require(min(f["pack_ns"], f["record_ns"], f["validation_ns"], f["replay_ns"]) > 0, label)
            f["ready_ns"] = sum(f[key + "_ns"] for key in ("prepare", "begin", "pack", "count", "scatter", "record"))
            f["front_ns"] = f["ready_ns"] + f["compile_ns"]
            f["full_ns"] = f["prepare_ns"] + f["wall_ns"]
            f["drained_ns"] = f["prepare_ns"] + f["latency_ns"]
        first = frames[0]
        if audit:
            return {}
        require(0 < setup["window_start"] < setup["window_end"] and setup["window_cpu"] > 0, label)
        steady = frames[WARM:WARM + N]
        host = setup["window_end"] - setup["window_start"]
        row: Result = dict(scene=SCENES[c.scene], inputs=c.inputs, materials=s.materials,
                           order=s.order if s.scene == MATERIALS else "live" if s.scene in (UI, ROCKS) else "unique",
                           cap=s.cap, api=APIS[c.api], variant=c.variant, method=method, phase=phase, run=run,
                           n=N, cold_ns=first["drained_ns"], **setup, regions=first["regions"], bytes=first["bytes"],
                           geometry_B=c.geometry(), process_ns=setup["window_cpu"] // N,
                           fps=f"{N * 1e9 / sum(f['end_interval_ns'] for f in steady):.3f}",
                           host_fps=f"{N * 1e9 / host:.3f}")
        for key in ("draws", "requests", "packets", "selections", "t1_B", "t2_B", "peak_B", "retained_B", "scratch_B",
                    "prepare_ns", "prepare_cpu_ns", "begin_ns", "pack_ns", "count_ns", "scatter_ns", "record_ns",
                    "resolve_ns", "gather_ns", "partition_ns", "sort_ns", "batch_ns", "ready_ns", "front_ns", "compile_ns", "packet_check_ns", "instance_ns", "emit_ns",
                    "submit_ns", "validation_ns", "replay_ns", "wait_ns", "cpu_ns", "wall_ns", "full_ns",
                    "gpu_ns", "end_interval_ns", "latency_ns", "drained_ns"):
            series = frames[WARM + N:] if key in ("latency_ns", "drained_ns") else steady
            percentiles(row, key, [f[key] for f in series])
        return row


def execute(group: str, out: Path, build: Path | None) -> None:
    checks = Check(group == "order")
    rows = []
    if build:
        out.mkdir()
    with tempfile.TemporaryDirectory() as work:
        for phase in (("audit",) if group == "audit" else ("audit", "time")):
            path = out / (phase + ".log.gz")
            log = io.BytesIO() if build else io.BytesIO(gzip.decompress(path.read_bytes()))
            header = log.readline()
            for step, run, case in matrix(group):
                if (phase == "audit") != (run == 0):
                    continue
                name = f"case={step}-{run}-{case.profile()}-{case.trial.name()}\n".encode()
                if build:
                    print(name.decode().strip(), flush=True)
                    data = collect(build, Path(work), step, case.trial, case.profile())
                    log.write(name + data)
                else:
                    require(header == name, f"out of order {name!r}")
                    block = io.BytesIO()
                    for header in log:
                        if header.startswith(b"case="):
                            break
                        block.write(header)
                    else:
                        header = b""
                    data = block.getvalue()
                row = checks.inspect(data, step, run, case)
                if row:
                    rows.append(row)
            if build:
                save(path, log.getvalue())
            else:
                require(not header, "extra case")
    if rows:
        stream = io.StringIO()
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
        summary = stream.getvalue().encode()
        if len(summary) >= 100 * 1024:
            target = out / "summary.csv.gz"
            if build:
                save(target, summary)
            saved = gzip.decompress(target.read_bytes())
        else:
            target = out / "summary.csv"
            if build:
                target.write_bytes(summary)
            saved = target.read_bytes()
        require(saved == summary, "summary changed")
    print(checks.device, len(checks.probes), "audits,", len(rows), "timings")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("group", choices=("audit", "sweep", "repeat", "order"))
    parser.add_argument("out", type=Path)
    parser.add_argument("build", type=Path, nargs="?")
    args = parser.parse_args()
    execute(args.group, args.out, args.build.resolve() if args.build else None)
