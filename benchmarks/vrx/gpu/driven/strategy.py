"""9.6. Match stable prefixes, rendered pixels and complete continuous/drained traces."""
import csv
from functools import cache
import gzip
import hashlib
import io
import itertools
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from typing import NamedTuple
from runs import numbers
from visibility import POPULATIONS, SAMPLES, WARM, check


class Shape(NamedTuple):
    candidates: int = 10000
    visible: int = 1248
    slots: int = 1250
    width: int = 8
    meshes: int = 125
    views: int = 2
    per_batch: int = 8
    state: int = 0


class Case(NamedTuple):
    api: int
    strategy: int
    scene: int
    shape: Shape
    hierarchical: int = 0

    def arguments(self) -> list[int]:
        args = [self.api, self.strategy, self.scene]
        if self.scene == 16:
            args.extend((*self.shape, self.hierarchical))
        return args


def cases(group: str) -> list[Case]:
    if group == "native-scan":
        return [c for c in cases("scan") if c.api == 1]
    if group == "plans":
        return [Case(a, t, s, Shape(visible=0, slots=0, width=10000, meshes=1, per_batch=10000))
                for s, a, t in itertools.product(range(3), range(2), (0, 1, 9, 2, 3))]
    if group == "scan":
        pairs = [(n, 1024) for n in (1024, 10000, 65535, 131075, 262141)]
        pairs += [(65535, k) for k in (0, 8192, 32768, 65535)]
        return [Case(a, t, 16, Shape(n, k, 0 if t == 3 else (n+7)//8, meshes=1), h)
                for n, k in pairs for a in range(2) for t in (3, 8, 6) if a or t != 6 for h in range(2)]
    check(group == "density", group)
    shapes = [
        # Keep the distribution fixed when varying the size of the zero tail.
        *(Shape(slots=n) for n in (1250, 2500, 5000, 10000)),
        # Same candidates and visible work, redistribute across occupied slots.
        *(Shape(per_batch=k) for k in (1, 2, 4)),
        # 156 occupied slots per view throughout this series.
        *(Shape(visible=156*k, per_batch=k) for k in (1, 2, 4)),
        Shape(views=1), Shape(state=1), Shape(state=2), Shape(state=3),
        Shape(meshes=1), Shape(width=1, slots=10000, per_batch=1),
        Shape(width=1, slots=10000, per_batch=1, meshes=10000),
    ]
    return [Case(a, t, 16, shape) for shape in shapes for a in range(3)
            for t in (4, 5, 8, 6) if a or t != 6]


@cache
def selection(shape: Shape, view: int) -> list[int]:
    n, k, _, width, _, _, per, _ = shape
    first = n-k if view else 0
    if width == per:
        return list(range(first, first+k))
    # Invert the striping instead of walking the classifier's input.
    return sorted(((x//per) % (n//width))*width + (x//(n//width*per))*per + x % per
                  for x in range(first, first+k))


@cache
def occupied(shape: Shape, view: int) -> int:
    return len({i//shape.width for i in selection(shape, view)})


@cache
def expected_frame(shape: Shape) -> bytes:
    image = bytearray(b"\0\0\xff\xff" * 1024**2)
    for view in range(shape.views):
        for rank, i in enumerate(selection(shape, view)):
            y, x = divmod(i, 1024)
            offset = 4*((1023-512*view-y)*1024+x)
            mesh = (i//shape.width) % shape.meshes
            seq = (1000000 if view else 1) + rank + 13*mesh
            image[offset:offset+4] = bytes((255, 1+(seq*17+i) % 254, 255*(view & shape.state), 255))
    return bytes(image)


@cache
def expected_sequence(shape: Shape) -> str:
    digest = hashlib.sha256()
    for _ in range(12):
        digest.update(expected_frame(shape))
    return digest.hexdigest()


def trials(group: str, phase: str) -> list[tuple[Case, int]]:
    check(phase in ("audit", "detail", "light"), phase)
    matrix = cases(group)
    return [(c, r) for r in ([0] if phase == "audit" else [1, 2])
            for c in (matrix[::-1] if r == 2 else matrix)]


def label(c: Case, repeat: int) -> str:
    return ",".join(map(str, (*c.arguments(), repeat)))


def audit(c: Case, lines: list[str], host: list[dict[str, int]], hashes: dict[int, str]) -> None:
    name = str(c)
    digest, = [line[7:] for line in lines if line.startswith("images=")]
    check(len(host) == 12 and len(bytes.fromhex(digest)) == 32, name)
    check(all(f["step"] == i for i, f in enumerate(host)), name)
    if c.scene < 3:
        check(hashes.setdefault(c.scene, digest) == digest, name)
        return
    s = c.shape
    check(digest == expected_sequence(s), "pixels "+name)
    # audit_step reports occupied input batches, even when one instanced
    # command consumes all selected records. work() counts actual commands.
    rows = numbers(lines, "audit_step")
    check(len(rows) == s.views*12, name)
    for i, d in enumerate(rows):
        step, view = divmod(i, s.views)
        check(d == dict(audit_step=step, view=view, slot=step % 3, visible=s.visible,
                        nonempty=occupied(s, view)), name)


@cache
def work(c: Case, step: int) -> tuple[int, ...]:
    s, t = c.shape, c.strategy
    if c.scene < 3:
        a, b = POPULATIONS[step+4*(c.scene == 1)]
        visible, live = min(a, 8192)+min(b, 8192), int(a > 0)+int(b > 0)
    else:
        a, b = s.visible, s.visible if s.views == 2 else 0
        visible = a+b
        live = sum(occupied(s, v) for v in range(s.views)) if s.slots else s.views*int(a > 0)
    gpu = t in (3, 4, 5, 6, 8)
    logical = s.views if gpu else visible if t == 0 else live
    table = 0 if gpu else 16*visible
    size = s.views*(64*s.candidates+112)+table+(20*logical if t == 2 else 0)
    submitted = s.views*s.slots if s.slots else logical
    return (a, b, visible, live if t else visible, logical, table, size, submitted,
            submitted if t == 4 else logical, s.views*(2+c.hierarchical) if gpu else 0)


def verify_frame(c: Case, phase: str, f: dict[str, int], d: dict[str, int], j: int) -> None:
    s, t = c.shape, c.strategy
    a, b, visible, live, logical, table, size, submitted, calls, dispatch = work(c, j % 4)
    name = str(c)
    check((f["step"], f["a"], f["b"]) == (j, a, b), name)
    check(f["draws"] == logical and f["tables"] == table and f["bytes"] == d["bytes"] == size
          and f["copies"] == d["regions"] > 0 and d["passes"] == s.views
          and f["dispatch"] == d["dispatches"] == dispatch, "work "+name)
    indirect = bool(dispatch) or t == 2
    counters = {"native_draws", "indirect_calls", "native_instances", "counted_calls",
                "classify_ns", "scatter_ns", "sync_ns"}
    if phase == "light":
        check(not counters.intersection(d) and not any(k.startswith("dispatch") and k.endswith("_ns")
                                                       for k in d), "unexpected counters "+name)
    else:
        check(d["native_draws"] == submitted and d["native_instances"] == (0 if indirect else visible)
              and d.get("indirect_calls", 0) == (calls if indirect else 0), "calls "+name)
        if dispatch:
            check(d["counted_calls"] == (s.views if t == 6 else 0), name)
            if c.scene == 16:
                stages = [d[f"dispatch{i}_ns"] for i in range(dispatch)]
                d.update(classify_ns=sum(stages[:s.views]), scan_ns=sum(stages[s.views:-s.views]),
                         scatter_ns=sum(stages[-s.views:]))
            check(abs(sum(d.get(k, 0) for k in ("classify_ns", "scan_ns", "scatter_ns", "sync_ns"))
                      - d["generation_ns"]) <= dispatch+1, "stages "+name)
    check(d["generation_ns"] <= d["pre_ns"] and (d["generation_ns"] > 0) == bool(dispatch)
          and d["render_ns"] > 0 and abs(d["pre_ns"]+d["render_ns"]-d["gpu_ns"]) <= 1, name)
    check(f["record"]+f["prepare"]+f["pack"]+f["compile"]+f["submit"] <= f["wall"]
          and min(f[k] for k in ("pack", "submit", "replay", "record")) > 0, name)
    if c.api == 2:
        check(all(f[k] == 0 for k in ("compile", "emit", "resolve", "instantiate", "validate",
                                      "t1", "t2", "peak", "instance")), name)
    else:
        check(f["validate"] > 0 and f["validate"]+f["replay"] <= f["submit"]
              and 0 < f["emit"] <= f["compile"] and 0 < f["resolve"] <= f["compile"]
              and f["instantiate"] <= f["compile"] and (f["instantiate"] > 0) == (t >= 3)
              and f["t1"] == logical*(120 if indirect else 80) and f["t2"] > 0 and f["peak"] >= size, name)
    f.update(d, visible=visible, nonempty=live, submitted=submitted,
             executed=live if t == 6 else submitted, calls=calls)


def summary(group: str, phase: str, raw: bytes) -> bytes:
    rows: list[dict[str, str | int | float]] = []
    hashes: dict[int, str] = {}
    identity = ""
    head, *chunks = raw.decode().split("case=")
    check(not head, "unexpected preamble")
    for (c, repeat), chunk in zip(trials(group, phase), chunks, strict=True):
        name, *lines = chunk.splitlines()
        check(name == label(c, repeat) and not any(x in chunk for x in
              ("VUID-", "Validation Error", "SYNC-HAZARD", "ERROR / SPEC")), name)
        a, t, scene, s, hierarchical = c
        plan, = numbers(lines, "plan_ns")
        setup, = numbers(lines, "base")
        planned = t >= 3 and a != 2
        check(setup["base"] > 0 and setup["setup"] >= plan["plan_ns"] >= 0
              and (plan["plan_ns"] > 0) == planned and plan["candidates"] == s.candidates
              and plan["capacity"] == (8192 if scene < 3 else s.candidates) and plan["commands"] == s.slots, name)
        blocks = (s.candidates+127)//128
        mask = 16+8*blocks+16*s.candidates if s.slots else 8+4*blocks+4*s.candidates
        scratch = 64+s.views*(mask+16*plan["capacity"]+(16+20*s.slots if s.slots else 24))
        check(setup["scratch"] == (scratch if t in (3, 4, 5, 6, 8) else 0), "scratch "+name)
        if scene == 16:
            parameters, = numbers(lines, "views")
            check(parameters == dict(views=s.views, per_batch=s.per_batch, state=s.state,
                                     hierarchical=hierarchical, visible=s.visible), name)
        host = numbers(lines, "step")
        if not repeat:
            audit(c, lines, host, hashes)
            continue
        device, = [line[17:].strip() for line in lines if line.startswith("timestamp_device=")]
        features, = numbers(lines, "vendor")
        adapter = device+"/"+"/".join(str(features[k]) for k in ("vendor", "device", "driver", "limit"))
        identity = identity or adapter
        check(bool(device) and identity == adapter and min(features[k] for k in ("vendor", "device", "driver")) > 0
              and features["multi"] == features["first"] == 1 and features["count"] == int(a != 0)
              and features["limit"] >= max(65535, s.slots), "device or features "+name)
        if scene == 16:
            config, = numbers(lines, "scene")
            check(config == dict(scene=scene, api=a, strategy=t, width=s.width, meshes=s.meshes,
                                 limit=features["limit"] if a else 65535, first=1, count=int(a != 0)), name)
        memory, = numbers(lines, "rss")
        retained, = numbers(lines, "retained")
        check(memory["peak_vk"] >= retained["retained"] > 0 and memory["rss"] > 0
              and ((retained["stream"] > 0) == (a != 2)), name)
        first, second = numbers(lines, "drained")
        check((first["drained"], second["drained"]) == (0, 1) and
              all(w["elapsed"] > 0 and w["cpu"] > 0 for w in (first, second)), name)
        gpu = numbers(lines, "gpu_frame")
        check(len(host) == WARM+2*SAMPLES and len(gpu) == len(host)+(0 if a else 2)
              and all(d["gpu_frame"] == i+1 for i, d in enumerate(gpu)), "ordinal "+name)
        for i, (f, d) in enumerate(zip(host, gpu[-len(host):], strict=True)):
            verify_frame(c, phase, f, d, i if i < WARM else (i-WARM) % SAMPLES)
        row: dict[str, str | int | float] = dict(scene=scene, api=a, strategy=t, repeat=repeat, device=adapter,
            hierarchical=hierarchical, blocks=blocks, views=s.views, width=s.width, meshes=s.meshes,
            per_batch=s.per_batch, state=s.state, samples=SAMPLES, fps=round(SAMPLES*1e9/first["elapsed"], 2),
            process=first["cpu"]//SAMPLES, cold=host[0]["wall"])
        row.update(setup, **memory, **retained, **plan)
        steady = host[WARM:WARM+SAMPLES]
        for k in ("wall", "prepare", "pack", "record", "compile", "resolve", "instantiate", "emit", "instance",
                  "validate", "replay", "submit", "gpu_ns", "pre_ns", "generation_ns",
                  "classify_ns", "scan_ns", "scatter_ns", "sync_ns", "render_ns"):
            row[k] = "NA" if k not in steady[0] else sorted(f[k] for f in steady)[SAMPLES//2]
        for k in ("draws", "calls", "submitted", "executed", "nonempty", "visible", "copies",
                  "bytes", "tables", "t1", "t2", "dispatch"):
            row[k] = round(sum(f[k] for f in steady)/SAMPLES, 2)
        row["peak"] = max(f["peak"] for f in steady)
        for pct in (50, 95, 99):
            row[f"latency{pct}"] = sorted(f["wall"] for f in host[-SAMPLES:])[math.ceil(SAMPLES*pct/100)-1]
        rows.append(row)
    if not rows:
        return b""
    dst = io.StringIO()
    writer = csv.DictWriter(dst, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    return dst.getvalue().encode()


def run(group: str, phase: str, build: Path, dest: Path) -> None:
    dest.mkdir()
    with tempfile.TemporaryDirectory() as work:
        image = Path(work)/"image"
        for c, repeat in trials(group, phase):
            name = label(c, repeat)
            print(name, flush=True)
            args = [str(build/"visibility"), *map(str, c.arguments())]
            env = os.environ.copy()
            if not repeat:
                args.append(str(image))
                env["VK_LAYER_VALIDATE_SYNC"] = "1"
            else:
                env.update(VK_ADD_LAYER_PATH=str(build), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
            result = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
            data = result.stdout
            check(not result.returncode, data.decode())
            if not repeat:
                digest = hashlib.sha256()
                with image.open("rb") as file:
                    for _ in range(12):
                        frame = file.read(4*(256 if group == "plans" else 1024)**2)
                        check(len(frame) == 4*(256 if group == "plans" else 1024)**2, name)
                        if group != "plans":
                            check(frame == expected_frame(c.shape), "pixels "+name)
                        digest.update(frame)
                    check(not file.read(1), name)
                data += f"images={digest.hexdigest()}\n".encode()
                image.unlink()
            with (dest/"samples.log").open("ab") as out:
                out.write(("case="+name+"\n").encode()+data)
    raw = (dest/"samples.log").read_bytes()
    path = dest/"samples.log.gz"
    path.write_bytes(gzip.compress(raw, mtime=0))
    check(gzip.decompress(path.read_bytes()) == raw, "archive")
    csv_data = summary(group, phase, raw)
    if csv_data:
        (dest/"summary.csv").write_bytes(csv_data)
    (dest/"samples.log").unlink()


if __name__ == "__main__":
    if len(sys.argv) == 5:
        run(sys.argv[1], sys.argv[2], Path(sys.argv[3]).resolve(), Path(sys.argv[4]))
    else:
        group_arg, phase_arg, source = sys.argv[1:]
        sys.stdout.buffer.write(summary(group_arg, phase_arg, gzip.decompress(Path(source).read_bytes())))
