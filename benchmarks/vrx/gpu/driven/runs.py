"""Matched 9.5 traces. Validate raw frames independently of the submission code."""
import csv
from functools import cache
import gzip
import hashlib
import io
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from visibility import POPULATIONS, SAMPLES, WARM, check

Case = tuple[int, int, int]
MODES = (4, 5, 8, 6)
CASES: list[Case] = []
for scene in range(3, 10):
    for api in range(3):
        if api != 2 and scene in (6, 8, 9):
            CASES.extend((scene, api, t) for t in range(4 if scene == 6 else 3))
        CASES.extend((scene, api, t) for t in MODES if api or t != 6)
CASES.extend((s, a, t) for s in range(10, 14) for a in range(2) for t in (1, 3, 7))


@cache
def population(s: int, step: int, view: int, strategy: int) -> tuple[int, int, int]:
    """Frustum candidates, rendered instances and nonempty commands per view."""
    if s >= 10:
        if strategy == 1:
            return 10000, 10000, 1
        left = (step - 1) * (-9 if view else 9)
        if s == 13:
            left = (-12, 96, 260, 0)[(step + view) % 4]
        width = (9, 150, 384, 384)[s-10]
        # All four corners strictly inside the projected foreground triangle.
        visible = 1
        for i in range(9999):
            x, y = i % 256 + .5 + int(left/4), i // 256 + .5
            inside = x - 1 > left and y - 1 > 0 and (x+1-left)*126 + (y+1)*width < 126*width
            if -.5 <= x <= 256.5 and (strategy == 3 or not inside):
                visible += 1
        return 10000, visible, 1
    n = 1248 if s < 8 else POPULATIONS[step][view]
    if s == 6 and strategy < 4:
        return n, n, n if strategy == 0 else 1
    if s == 8:
        begin = 10000-n if view else 0
        live = len({i//8 for i in range(10000) if begin <= i*37 % 10000 < begin+n})
        return n, n, n if strategy == 0 else live
    return n, n, {4: 624, 5: 156}.get(s, n)


def shape(case: Case) -> tuple[int, int, int]:
    s, _, t = case
    width = 1 if s in (7, 9) else 10000 if s >= 10 or (s == 6 and t < 4) else 8
    meshes = 10000 if width == 1 else 1 if s == 6 or s >= 10 else 125
    return width, meshes, 10000//width if t in MODES else 0


def numbers(lines: list[str], key: str) -> list[dict[str, int]]:
    rows = []
    for line in lines:
        if line.startswith(key + "="):
            pairs = line.split()
            row = {k: int(v) for k, v in (pair.split("=") for pair in pairs)}
            check(len(row) == len(pairs) and min(row.values()) >= 0, line)
            rows.append(row)
    return rows


def groups(data: bytes, kind: str) -> list[tuple[Case, int, list[str]]]:
    rounds = [0] if kind == "audit" else [1, 2]
    expected = [(c, i) for i in rounds for c in (CASES[::-1] if i == 2 else CASES)]
    head, *chunks = data.decode().split("case=")
    check(not head and len(chunks) == len(expected), "missing or extra case")
    result = []
    for (case, repeat), chunk in zip(expected, chunks, strict=True):
        name, *lines = chunk.splitlines()
        check(name == ",".join(map(str, (*case, repeat))), name)
        check(not any(bad in chunk for bad in ("VUID-", "SYNC-HAZARD", "Validation Error", "ERROR / SPEC")), name)
        result.append((case, repeat, lines))
    return result


def summarize(data: bytes, kind: str) -> bytes:
    check(kind in ("audit", "runs", "runs-light"), kind)
    light = kind == "runs-light"
    rows: list[dict[str, int | float | str]] = []
    identity = ""
    native_limit = 0
    hardware_limit = 0
    hashes: dict[int, str] = {}
    for case, repeat, lines in groups(data, kind):
        s, a, t = case
        name = str((*case, repeat))
        width, meshes, slots = shape(case)
        gpu = t >= 3
        config, = numbers(lines, "scene")
        if a and not native_limit:
            native_limit = config["limit"]
        check(config == dict(scene=s, api=a, strategy=t, width=width, meshes=meshes,
                             limit=native_limit if a else 65535, first=1, count=int(a != 0))
              and slots <= config["limit"] <= 2**32-1, name)
        setup, = numbers(lines, "base")
        plan, = numbers(lines, "plan_ns")
        check(setup["base"] > 0 and setup["setup"] >= plan["plan_ns"] >= 0 and
              (plan["plan_ns"] > 0) == (gpu and a != 2) and
              plan["capacity"] == plan["candidates"] == 10000 and plan["commands"] == slots, name)
        scratch = 64 + 2*(160000 + (160648 + 16 + 20*slots if slots else 40324 + 24))
        check(setup["scratch"] == (scratch if gpu else 0), name)
        host = numbers(lines, "step")
        if not repeat:
            digest, = [line[7:] for line in lines if line.startswith("images=")]
            check(len(digest) == 64 and digest == hashes.setdefault(s, digest), name)
            audit = numbers(lines, "audit_step")
            check(len(audit) == 24 and len(host) == 12, name)
            for i, d in enumerate(audit):
                step, view = divmod(i, 2)
                n, visible, live = population(s, step % 4, view, t)
                check(host[step]["step"] == step and host[step]["ab"[view]] == n, name)
                # Audit logs occupied batches even when the CPU emits one draw per instance.
                if t == 0:
                    live = population(s, step % 4, view, 1)[2]
                check(d == dict(audit_step=step, view=view, slot=step % 3, visible=visible,
                                nonempty=live), name)
            continue
        labels = [line.removeprefix("timestamp_device=").strip() for line in lines
                  if line.startswith("timestamp_device=")]
        check(len(labels) == 1 and bool(labels[0]), "device label " + name)
        label = labels[0]
        features, = numbers(lines, "vendor")
        adapter = label + "/" + "/".join(str(features[k]) for k in ("vendor", "device", "driver"))
        identity = identity or adapter
        check(adapter == identity and min(features[k] for k in ("vendor", "device", "driver")) > 0,
              "device mismatch " + name)
        hardware_limit = hardware_limit or features["limit"]
        check(features["multi"] == features["first"] == 1 and features["limit"] == hardware_limit
              and (hardware_limit == native_limit if a else hardware_limit >= config["limit"])
              and features["count"] == int(a != 0), "enabled features " + name)
        memory, = numbers(lines, "rss")
        retained, = numbers(lines, "retained")
        check(memory["peak_vk"] >= retained["retained"] > 0 and memory["rss"] > 0 and
              all((retained[k] > 0) == (a != 2) for k in ("frozen", "stream")), name)
        window, drained = numbers(lines, "drained")
        check(window["drained"] == 0 and drained["drained"] == 1 and
              all(w["elapsed"] > 0 and w["cpu"] > 0 for w in (window, drained)), name)
        device = numbers(lines, "gpu_frame")
        check(len(host) == WARM+2*SAMPLES and len(device) == len(host)+(0 if a else 2), name)
        check(all(d["gpu_frame"] == i+1 for i, d in enumerate(device)), "frame ordinal " + name)
        for i, (f, d) in enumerate(zip(host, device[-len(host):], strict=True)):
            j = i if i < WARM else (i-WARM) % SAMPLES
            va, vb = (population(s, j % 4, v, t) for v in range(2))
            visible, live = va[1]+vb[1], va[2]+vb[2]
            check((f["step"], f["a"], f["b"]) == (j, va[0], vb[0]), name)
            logical = 2 if gpu else live
            submitted = 2*slots if slots else logical
            calls = submitted if t == 4 else logical
            table = 0 if gpu else 16*visible
            size = 1280224+table+(20*logical if t == 2 else 0)
            check(f["draws"] == logical and f["tables"] == table and f["bytes"] == d["bytes"] == size and
                  f["copies"] == d["regions"] > 0 and d["passes"] == 2 and
                  f["dispatch"] == d["dispatches"] == (4 if gpu else 0), "work " + name)
            counters = {"native_draws", "indirect_calls", "native_instances", "counted_calls",
                        "classify_ns", "scatter_ns", "sync_ns"}
            if light:
                check(not counters.intersection(d), "unexpected counters " + name)
            else:
                check(d.get("native_draws") == submitted and d.get("native_instances") == (visible if t < 2 else 0)
                      and d.get("indirect_calls") == (calls if t >= 2 else None), "draws " + name)
                if gpu:
                    check(d["counted_calls"] == (2 if t == 6 else 0) and
                          min(d[k] for k in ("classify_ns", "scatter_ns", "sync_ns")) >= 0 and
                          abs(d["classify_ns"]+d["scatter_ns"]+d["sync_ns"]-d["generation_ns"]) <= 2, name)
                else:
                    check(not counters.difference({"native_draws", "native_instances", "indirect_calls"}).intersection(d), name)
            check(0 <= d["generation_ns"] <= d["pre_ns"] and (d["generation_ns"] > 0) == gpu and
                  d["render_ns"] > 0 and abs(d["gpu_ns"]-d["pre_ns"]-d["render_ns"]) <= 1, name)
            check(all(f[k] > 0 for k in ("prepare", "pack", "record", "submit", "replay")) and
                  f["wall"] >= sum(f[k] for k in ("prepare", "pack", "record", "compile", "submit")) +
                  (f["replay"] if a == 2 else 0), name)
            if a == 2:
                check(all(f[k] == 0 for k in ("t1", "t2", "compile", "instance", "resolve", "emit", "validate", "peak")), name)
            else:
                check(f["compile"] >= f["resolve"] > 0 and f["compile"] >= f["emit"] > 0 and
                      f["submit"] >= f["validate"]+f["replay"] and f["validate"] > 0 and
                      f["t1"] == logical*(80 if t < 2 else 120) and
                      retained["stream"] >= f["t2"] > 0 and f["peak"] >= size, name)
            f.update(d, calls=calls, submitted=submitted, executed=live if t == 6 else submitted,
                     nonempty=live, visible=visible)
        row: dict[str, int | float | str] = dict(scene=s, api=a, strategy=t, repeat=repeat, device=identity,
                                                samples=SAMPLES, fps=round(SAMPLES*1e9/window["elapsed"], 2),
                                                process=window["cpu"]//SAMPLES, cold=host[0]["wall"])
        row.update(setup, **memory, **retained, **plan)
        steady = host[WARM:WARM+SAMPLES]
        for k in ("wall", "prepare", "pack", "record", "compile", "resolve", "emit", "instance",
                  "validate", "replay", "submit", "gpu_ns", "pre_ns", "generation_ns",
                  "classify_ns", "scatter_ns", "sync_ns", "render_ns"):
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


def run(kind: str, build: Path, dest: Path) -> None:
    check(kind in ("audit", "runs", "runs-light"), kind)
    dest.mkdir()
    with tempfile.TemporaryDirectory() as work:
        image = Path(work)/"image"
        reference: dict[int, bytes] = {}
        for repeat in ([0] if kind == "audit" else [1, 2]):
            for s, a, t in (CASES[::-1] if repeat == 2 else CASES):
                label = f"case={s},{a},{t},{repeat}"
                print(label, flush=True)
                args = [str(build/"visibility"), str(a), str(t), str(s)]
                env = os.environ.copy()
                if not repeat:
                    args.append(str(image))
                    env["VK_LAYER_VALIDATE_SYNC"] = "1"
                else:
                    env.update(VK_ADD_LAYER_PATH=str(build), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
                proc = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
                log = proc.stdout
                check(not proc.returncode and not any(token in log for token in
                      (b"VUID-", b"Validation Error", b"SYNC-HAZARD", b"ERROR / SPEC")), log.decode())
                if not repeat:
                    pixels = image.read_bytes()
                    check(len(pixels) == 12*256*256*4 and pixels == reference.setdefault(s, pixels), label)
                    log += f"images={hashlib.sha256(pixels).hexdigest()}\n".encode()
                    image.unlink()
                with (dest/"samples.log").open("ab") as out:
                    out.write((label+"\n").encode() + log)
    data = (dest/"samples.log").read_bytes()
    archived = dest/"samples.log.gz"
    archived.write_bytes(gzip.compress(data, mtime=0))
    check(gzip.decompress(archived.read_bytes()) == data, "archive")
    summary = summarize(data, kind)
    if summary:
        (dest/"summary.csv").write_bytes(summary)
    (dest/"samples.log").unlink()


if __name__ == "__main__":
    if len(sys.argv) == 4:
        run(sys.argv[1], Path(sys.argv[2]).resolve(), Path(sys.argv[3]))
    else:
        sys.stdout.buffer.write(summarize(gzip.decompress(Path(sys.argv[2]).read_bytes()), sys.argv[1]))
