"""Audit 12 complete frames per process, then run each trace in both orders."""
import csv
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

CASES = list(itertools.product(range(3), range(2), range(4)))
POPULATIONS = [(8192, 6000), (1537, 9900), (6000, 6000), (10000, 512),
               (0, 0), (512, 0), (0, 6000), (0, 0)]
SAMPLES = 101
WARM = 6


def check(ok: bool, message: str) -> None:
    if not ok:
        raise ValueError(message)


def numbers(lines: list[str], key: str) -> list[dict[str, int]]:
    return [{k: int(v) for k, v in (pair.split("=") for pair in line.split())}
            for line in lines if line.startswith(key + "=")]


def series() -> list[tuple[int, int, int, int]]:
    return [(scene, api, strategy, repeat) for repeat in (1, 2)
            for scene, api, strategy in (CASES if repeat == 1 else reversed(CASES))]


def summary(data: bytes, light: bool, cases: list[tuple[int, int, int, int]] | None = None) -> bytes:
    rows: list[dict[str, int | float]] = []
    adapter = ""
    for case, group in zip(series() if cases is None else cases, data.decode().split("case=")[1:], strict=True):
        name, *lines = group.splitlines()
        scene, api, strategy, repeat = case
        check(name == ",".join(map(str, case)), name)
        labels = [line.removeprefix("timestamp_device=").strip()
                  for line in lines if line.startswith("timestamp_device=")]
        check(len(labels) == 1 and bool(labels[0]), f"missing or ambiguous device in {name}")
        adapter = adapter or labels[0]
        check(labels[0] == adapter, f"device changed in {name}")
        row: dict[str, int | float] = dict(scene=scene, api=api, strategy=strategy, repeat=repeat)
        base, = numbers(lines, "base")
        memory, = numbers(lines, "rss")
        first, second = numbers(lines, "drained")
        cpu = numbers(lines, "step")
        device = numbers(lines, "gpu_frame")
        check(len(cpu) == WARM + 2*SAMPLES and len(device) == len(cpu) + (0 if api else 2), name)
        check(first["drained"] == 0 and second["drained"] == 1 and
              all(w["elapsed"] > 0 and w["cpu"] > 0 for w in (first, second)), name)
        check(base["base"] > 0 and base["scratch"] == (342904 if strategy == 3 else 0)
              and memory["rss"] > 0 and memory["peak_vk"] > 0, name)
        for i, d in enumerate(device):
            check(d["gpu_frame"] == i+1, name)
        for i, (f, d) in enumerate(zip(cpu, device[-len(cpu):], strict=True)):
            j = i if i < WARM else (i-WARM) % SAMPLES
            a, b = POPULATIONS[j % 4 + 4*(scene == 1)]
            check((f["step"], f["a"], f["b"]) == (j, a, b), name)
            visible = min(a, 8192) + min(b, 8192)
            draws = (visible, int(a > 0)+int(b > 0), int(a > 0)+int(b > 0), 2)[strategy]
            calls = draws if strategy >= 2 else 0
            tables = 16*visible if strategy != 3 else 0
            transferred = 1280224 + tables + (20*draws if strategy == 2 else 0)
            if light:
                check(not {"native_draws", "native_instances", "indirect_calls"}.intersection(d), name)
            else:
                check(d.get("native_draws") == draws and d.get("indirect_calls", 0) == calls
                      and d.get("native_instances") == (visible if strategy < 2 else 0), name)
            check(f["draws"] == draws and d["passes"] == 2
                  and f["dispatch"] == d["dispatches"] == (4 if strategy == 3 else 0)
                  and f["tables"] == tables and f["bytes"] == d["bytes"] == transferred
                  and f["copies"] == d["regions"] > 0, name)
            check(0 < f["validate"] and 0 < f["replay"] and f["validate"] + f["replay"] <= f["submit"]
                  and 0 < f["emit"] <= f["compile"] and 0 < f["resolve"] <= f["compile"]
                  and f["submit"] + f["compile"] + f["record"] + f["pack"] + f["prepare"] <= f["wall"]
                  and f["t1"] == draws*(120 if strategy >= 2 else 80)
                  and f["peak"] >= transferred and f["t2"] > 0, name)
            check(d["generation_ns"] <= d["pre_ns"] and (d["generation_ns"] > 0) == (strategy == 3)
                  and d["render_ns"] > 0 and abs(d["pre_ns"]+d["render_ns"]-d["gpu_ns"]) <= 1, name)
            f.update(d, visible=visible, calls=calls)
        row.update(base, **memory, samples=SAMPLES, fps=round(SAMPLES*1e9/first["elapsed"], 2),
                   cpu=first["cpu"]//SAMPLES, cold=cpu[0]["wall"])
        steady = cpu[WARM:WARM+SAMPLES]
        for field in ("prepare", "pack", "record", "compile", "resolve", "emit", "instance", "submit",
                      "validate", "replay", "wall", "gpu_ns", "pre_ns", "generation_ns", "render_ns"):
            row[field] = sorted(f[field] for f in steady)[SAMPLES//2]
        for field in ("visible", "draws", "calls", "dispatch", "bytes", "tables", "copies", "t1", "t2"):
            row[field] = round(sum(f[field] for f in steady)/SAMPLES, 2)
        row["peak"] = max(f["peak"] for f in steady)
        for percentile in (50, 95, 99):
            row[f"latency{percentile}"] = sorted(f["wall"] for f in cpu[-SAMPLES:])[math.ceil(SAMPLES*percentile/100)-1]
        rows.append(row)
    stream = io.StringIO()
    writer = csv.DictWriter(stream, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    return stream.getvalue().encode()


def run(build: Path, dest: Path, light: bool) -> None:
    dest.mkdir()
    with tempfile.TemporaryDirectory() as work:
        image = Path(work)/"image"
        reference: dict[int, bytes] = {}
        for repeat in (0, 1, 2):
            for scene, api, strategy in (CASES if repeat < 2 else reversed(CASES)):
                name = f"{scene},{api},{strategy},{repeat}"
                print(name, flush=True)
                args = [str(build/"visibility"), str(api), str(strategy), str(scene)]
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
                    check(len(pixels) == 12*256*256*4 and pixels == reference.setdefault(scene, pixels), name)
                    log += f"images={hashlib.sha256(pixels).hexdigest()}\n".encode()
                with (dest/("samples.log" if repeat else "audit.log")).open("ab") as out:
                    out.write(f"case={name}\n".encode() + log)
    data = (dest/"samples.log").read_bytes()
    (dest/"summary.csv").write_bytes(summary(data, light))
    for raw in dest.glob("*.log"):
        archive = raw.with_suffix(".log.gz")
        archive.write_bytes(gzip.compress(raw.read_bytes(), mtime=0))
        check(gzip.decompress(archive.read_bytes()) == raw.read_bytes(), str(raw))
        raw.unlink()


if __name__ == "__main__":
    without_counter = sys.argv[-1] == "--light"
    paths = [Path(arg).resolve() for arg in sys.argv[1:] if arg != "--light"]
    if len(paths) == 1:
        sys.stdout.buffer.write(summary(gzip.decompress(paths[0].read_bytes()), without_counter))
    else:
        build_path, output_path = paths
        run(build_path, output_path, without_counter)
