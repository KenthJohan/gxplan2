"""Reconstruct physical work, application IDs and images independently of VRX."""
from functools import cache
import gzip
import hashlib
from pathlib import Path
import sys
from typing import Iterator

from cases import Case, TABLES, VIEWS, WARM, trials
from metrics import DEVICE, check

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"driven"))
from audit_updates import layout
from runs import numbers
from visibility import POPULATIONS

Row = dict[str, int]
HISTORY = Path(__file__).resolve().parents[4]/"docs/data/vrx-9/integrated/confirm"


def groups(path: Path, phase: str) -> Iterator[tuple[Case, list[str]]]:
    with gzip.open(path/(phase+".log.gz"), "rt") as source:
        header = source.readline()
        for case in trials(phase):
            check(header.strip() == "case="+case.label, f"missing or out-of-order {case.label}")
            lines = []
            for line in source:
                if line.startswith("case="):
                    header = line
                    break
                check(not any(bad in line for bad in ("VUID-", "SYNC-HAZARD", "Validation Error", "ERROR / SPEC")),
                      line)
                lines.append(line.strip())
            else:
                header = ""
            yield case, lines
        check(not header, "extra case")


@cache
def selection(scene: int, step: int, view: int) -> tuple[int, list[int]]:
    if scene in (5, 6, 7):
        n = 1248
        shift = step*8
    else:
        n = POPULATIONS[step+4*(scene == 1)][view]
        shift = 0
    start = 10000-n-shift if view and scene != 2 else shift
    # Invert the striping/permutation, then take the ordered, bounded prefix.
    indices = range(start, start+n)
    if scene == 6:
        ids = sorted((x % 1250)*8 + x//1250 for x in indices)
    elif scene in (0, 1, 8):
        inverse = pow(37, -1, 10000)
        ids = sorted((x*inverse) % 10000 for x in indices)
    else:
        ids = list(indices)
    return n, ids[:8192 if scene < 3 else 10000]


@cache
def table_digest(pattern: int, rate: int, frames: int) -> str:
    # One lit pixel per occupant. Walk the circular window in edit order
    # instead of testing every destination. Use integer half-up conversion.
    pixels = bytearray(b"\0\0\xff\xff"*512**2)
    inverse = pow(7919, -1, 100000) if pattern else 1
    offsets = []
    for j in range(100000):
        y, x = divmod(j*inverse % 100000, 400)
        p = 4*((511-y)*512+x)
        pixels[p:p+4] = b"\xff\xff\0\xff"
        offsets.append(p+1)
    offsets *= 2
    out = hashlib.sha256()
    for step in range(1, frames+1):
        first = (-137*step) % 100000
        code = ((1+step % 127)*255+64)//128
        for offset in offsets[first:first+rate*1000]:
            pixels[offset] = code
        out.update(pixels)
    return out.hexdigest()


@cache
def image_digest(scene: int) -> str:
    out = hashlib.sha256()
    for step in range(12):
        pixels = bytearray(b"\0\0\xff\xff"*256**2)
        for view in range(2):
            for rank, i in enumerate(selection(scene, step % 4, view)[1]):
                mesh = i if scene == 7 else i//8 % 125 if scene in (5, 8) else 0
                sequence = (1000000 if view else 1) + rank + 13*mesh
                offset = 4*((255-view*128-i//256)*256 + i % 256)
                pixels[offset:offset+4] = bytes((255, 1+(sequence*17+i) % 254, 0, 255))
        out.update(pixels)
    return out.hexdigest()


@cache
def shape(c: Case) -> tuple[int, int, int]:
    scene = VIEWS[c.workload][0]
    run = c.strategy in (4, 5, 6, 8)
    width = 1 if scene == 7 else 8 if run or scene in (5, 8) else 10000
    meshes = 10000 if scene == 7 else 125 if scene in (5, 8) else 1
    return width, meshes, 10000//width if run else 0


@cache
def view_work(c: Case, step: int, view: int) -> tuple[int, int, int]:
    n, ids = selection(VIEWS[c.workload][0], step, view)
    return n, len(ids), len({i//shape(c)[0] for i in ids})


def config(c: Case, lines: list[str], n: int) -> None:
    base, = numbers(lines, "base")
    check(base["base"] > 0, c.label)
    if c.table:
        check(base["retained"] == 20400000*bool(c.strategy), "table residency")
        return
    scene = VIEWS[c.workload][0]
    width, meshes, commands = shape(c)
    spec, = numbers(lines, "scene")
    series, = numbers(lines, "samples")
    check(series == dict(samples=n, hierarchical=c.hierarchy), c.label)
    check(spec == dict(scene=scene, api=c.api, strategy=c.strategy, width=width, meshes=meshes,
                       limit=4294967295 if c.api else 65535, first=1, count=c.api), c.label)
    plan, = numbers(lines, "plan_ns")
    capacity = 8192 if scene < 3 else 10000
    scratch = 64 + 2*(16*capacity + (160648 + 16 + 20*commands if commands else 40324 + 24))
    check(plan["candidates"] == 10000 and plan["capacity"] == capacity and
          plan["commands"] == commands and base["setup"] >= plan["plan_ns"] > 0 and
          base["scratch"] == (0 if c.strategy == 9 else scratch), "plan setup "+c.label)


def audit(path: Path) -> None:
    traces: dict[str, str] = {}
    previous = {k: digest for k, digest in
                (line.split() for line in (HISTORY/"updates/audit.txt").read_text().splitlines())}
    # 9.6 keyed plan controls by (api, strategy, scene, repeat), packed
    # controls by (scene, api, strategy, repeat). Both saved 12 frames.
    images: dict[int, str] = {}
    for folder, column in (("plans-audit", 2), ("audit", 0)):
        with gzip.open(HISTORY/folder/"samples.log.gz", "rt") as source:
            for block in source.read().split("case=")[1:]:
                key, *body = block.splitlines()
                scene = int(key.split(",")[column])
                if scene in {spec[0] for spec in VIEWS.values()}:
                    digest, = [line.removeprefix("images=") for line in body if line.startswith("images=")]
                    check(images.setdefault(scene, digest) == digest, "inconsistent 9.6 controls")
    for c, lines in groups(path, "audit"):
        config(c, lines, c.n)
        (result,) = [line for line in lines if line.startswith("images=")]
        digest, size = result.split()
        digest = digest.removeprefix("images=")
        check(len(bytes.fromhex(digest)) == 32 and traces.setdefault(c.workload, result) == result,
              "unequal images "+c.label)
        if c.table:
            pattern, rate, _ = TABLES[c.workload]
            frames = WARM + 2*c.n if rate else WARM
            reference = previous[f"0,0,100000,{pattern},{rate},0"]
            check(size == f"bytes={frames*512**2*4}" and "first="+reference in lines and
                  digest == table_digest(pattern, rate, frames), "table trace "+c.label)
            continue
        scene = VIEWS[c.workload][0]
        check(size == f"bytes={12*256**2*4}" and digest == image_digest(scene) == images[scene],
              "view trace "+c.label)
        host = numbers(lines, "step")
        check([(h["step"], h["slot"]) for h in host] == [(i, i % 3) for i in range(12)], "audit slots")
        expected = []
        for i, h in enumerate(host):
            for v in range(2):
                count, visible, live = view_work(c, i % 4, v)
                check(h["ab"[v]] == count, "audit frustum")
                if scene >= 3:
                    expected.append(dict(audit_step=i, view=v, slot=i % 3, visible=visible, nonempty=live))
        check(numbers(lines, "audit_step") == expected, "audited commands "+c.label)


def table_frame(c: Case, step: int, host: Row, device: Row) -> None:
    pattern, rate, _ = TABLES[c.workload]
    pages = layout(pattern, rate, step)
    useful = pages[1][0]*64
    if c.strategy in (3, 5):
        records, runs = pages[64 if c.strategy == 5 else 1]
        volume, copies = 1600000 + records*128, runs+1
    else:
        volume, copies = {0: (8000000, 1), 1: (14400000, 2), 2: (1600000, 1)}[c.strategy]
    check((host["useful"], host["bytes"], host["copies"]) == (useful, volume, copies),
          f"table traffic {c.label} step {step}")
    check(host["draws"] == device["native_draws"] == device["passes"] == 1 and
          host["t1"] == 80 and device["native_instances"] == 100000, "table draws")
    host.update(visible=100000, nonempty=1, calls=1, executed=1, dispatch=0, pack=0)


def view_frame(c: Case, step: int, f: Row, d: Row, detail: bool) -> None:
    a, b = (view_work(c, step % 4, i) for i in range(2))
    check((f["step"], f["a"], f["b"]) == (step, a[0], b[0]), "frusta")
    visible, live = a[1]+b[1], a[2]+b[2]
    gpu = c.strategy != 9
    logical = 2 if gpu else live
    slots = shape(c)[2]*2 or logical
    calls = slots if c.strategy == 4 else logical
    table = 0 if gpu else 16*visible
    check(f["draws"] == logical and f["tables"] == table and f["bytes"] == 1280224+table and
          f["t1"] == logical*(120 if gpu else 80) and d["passes"] == 2 and
          f["dispatch"] == d["dispatches"] == (4+2*c.hierarchy if gpu else 0), "physical work "+c.label)
    check(f["submit"] >= f["replay"]+f["validate"] and min(f["replay"], f["validate"], f["pack"]) > 0
          and f["compile"] >= f["instantiate"] > 0 and f["peak"] >= f["bytes"], "host stages")
    check(d["pre_ns"] >= d["generation_ns"] and (d["generation_ns"] > 0) == gpu, "generation")
    if detail:
        check(d["native_draws"] == slots and d["native_instances"] == (0 if gpu else visible) and
              d.get("indirect_calls", 0) == (calls if gpu else 0) and
              d.get("counted_calls", 0) == (2 if c.strategy == 6 else 0), "native draws")
    else:
        check(not {"native_draws", "indirect_calls", "counted_calls"}.intersection(d), "light counters")
    f.update(visible=visible, nonempty=live, calls=calls, executed=live if c.strategy == 6 else slots)


def frames(c: Case, lines: list[str], detail: bool) -> list[Row]:
    n = 9 if detail else c.n
    config(c, lines, n)
    check([x for x in lines if x.startswith("timestamp_device=")] == ["timestamp_device="+DEVICE],
          "changed adapter")
    gpu = numbers(lines, "gpu_frame")
    check([d["gpu_frame"] for d in gpu] == list(range(1, WARM+2*n+1+(0 if c.api else 2))), "ordinals")
    if not c.table:
        features, = numbers(lines, "vendor")
        check(features == dict(vendor=4318, device=11266, driver=2601861248, limit=4294967295,
                               multi=1, first=1, count=c.api), "device features")
    host = numbers(lines, "frame" if c.table else "step")
    start = WARM if c.table else 0
    for i, (f, d) in enumerate(zip(host, gpu[start+(0 if c.api else 2):], strict=True), start):
        j = i if i < WARM else (i-WARM) % n
        check(f["slot"] == i % 3 and (f["wait"] > 0) == (i >= 3) and f["record"] > f["wait"],
              "fence or slot "+c.label)
        if c.table:
            check(f["frame"] == j, "table ordinal")
            table_frame(c, i+1, f, d)
        else:
            view_frame(c, j, f, d, detail)
        check(f["copies"] == d["regions"] > 0 and f["bytes"] == d["bytes"] and
              min(f[k] for k in ("peak", "t2", "compile", "submit")) > 0, "work mismatch")
        if c.table:
            f["wall"] += f["prepare"]
        check(f["wall"] >= sum(f[k] for k in ("record", "prepare", "pack", "compile", "submit")),
              "overlapping stages")
        check(d["render_ns"] > 0 and abs(d["pre_ns"]+d["render_ns"]-d["gpu_ns"]) <= 1, "clock split")
        f["record"] -= f["wait"]
        f.update(d)
    return host[-2*n:]


def verify_detail(path: Path) -> None:
    for case, lines in groups(path, "detail"):
        frames(case, lines, True)
