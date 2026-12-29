"""Run in separate processes, verify full output before collecting times."""
import csv
import gzip
import hashlib
import itertools
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def number(line):
    return {k: int(v) for k, v in (pair.split("=") for pair in line.split())}


def summarize(data, path):
    groups = data.decode().split("case=")[1:]
    result = []
    for group in groups:
        key, *lines = group.splitlines()
        row = dict(zip(("api", "strategy", "span", "pattern", "rate", "repeat"),
                       map(int, key.split(",")), strict=True))
        frames = [number(x) for x in lines if x.startswith("frame=")]
        gpu = [number(x) for x in lines if x.startswith("gpu_frame=")]
        windows = [number(x) for x in lines if x.startswith("drained=")]
        n = len(frames) // 2
        # SDL initializes the two sampled textures with individual clear passes.
        warm = 6 if row["api"] else 8
        assert n and len(windows) == 2 and len(gpu) == warm + n * 2
        assert all(g["native_draws"] == 0 for g in gpu[:warm-6])
        row.update(next(number(x) for x in lines if x.startswith("base=")))
        row.update(samples=n, fps=round(n * 1e9 / windows[0]["elapsed"], 2),
                   cpu=windows[0]["cpu"] // n)
        for i, frame in enumerate(frames):
            device = gpu[warm+i]
            assert frame["frame"] == i % n and device["gpu_frame"] == i + warm + 1
            assert frame["bytes"] == device["bytes"] and frame["copies"] == device["regions"]
            assert frame["draws"] == device["native_draws"] and device["native_instances"] == 100000
            frame.update(device)
        stages = ("index", "coverage", "overlap", "useful") if "index" in frames[0] else ()
        for k in (*stages, "wall", "record", "compile", "instance", "submit", "peak", "draws",
                  "bytes", "copies", "gpu_ns", "pre_ns", "render_ns"):
            row[k] = sorted(x[k] for x in frames[:n])[n//2]
        latency = sorted(x["wall"] for x in frames[n:])
        for q in (50, 95, 99):
            row[f"latency{q}"] = latency[math.ceil(q*n/100)-1]
        result.append(row)
    with path.open("w") as out:
        writer = csv.DictWriter(out, list(result[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(result)


def run(build, dest, cases, count, verified=None, updates=False):
    dest.mkdir()
    raw = bytearray()
    if verified:
        keys = {tuple(map(int, row.split()[0].split(","))) for row in verified.read_text().splitlines()}
        assert keys == {(*case, 0) for case in cases}
    with tempfile.TemporaryDirectory() as tmp:
        target = Path(tmp) / "image"
        expected: dict[tuple[int, int], bytes] = {}
        for repeat in range(1 if verified else 0, 3):
            for api, strategy, span, pattern, rate in (cases if repeat < 2 else cases[::-1]):
                args = [build/"driven", str(api), str(strategy), str(span),
                        str(count if repeat else 0), target]
                if updates:
                    args.extend([str(pattern), str(rate)])
                env = os.environ.copy()
                if repeat:
                    env.update(VK_ADD_LAYER_PATH=str(build), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
                else:
                    env["VK_LAYER_VALIDATE_SYNC"] = "1"
                key = f"{api},{strategy},{span},{pattern},{rate},{repeat}"
                print(key, flush=True)
                p = subprocess.run(args, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                if p.returncode or any(t in p.stdout for t in (b"VUID-", b"Validation Error", b"SYNC-HAZARD")):
                    raise RuntimeError(p.stdout.decode())
                if repeat:
                    raw.extend(f"case={key}\n".encode() + p.stdout)
                    if raw.count(b"case=") % 24 == 0:
                        (dest/"checkpoint.gz").write_bytes(gzip.compress(raw, 1, mtime=0))
                else:
                    pixels = target.read_bytes()
                    assert len(pixels) == 6 * 512 * 512 * 4
                    assert expected.setdefault((pattern, rate), pixels) == pixels
                    with (dest / "audit.txt").open("a") as audit:
                        print(key, hashlib.sha256(pixels).hexdigest(), file=audit)
    compressed = gzip.compress(raw, mtime=0)
    (dest/"samples.log.gz").write_bytes(compressed)
    assert gzip.decompress(compressed) == raw
    summarize(raw, dest/"summary.csv")
    (dest/"checkpoint.gz").unlink(missing_ok=True)


if __name__ == "__main__":
    if sys.argv[1] == "--updates":
        cases = list(itertools.product(range(2), (0, 1, 3, 4, 5, 6), (100000,), range(2),
                                       (0, 1, 5, 10, 15, 20, 25, 50, 100)))
        run(Path(sys.argv[2]).resolve(), Path(sys.argv[3]), cases, 31,
            Path(sys.argv[4]) if len(sys.argv) > 4 else None, updates=True)
    elif Path(sys.argv[1]).is_dir():
        run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]),
            list(itertools.product(range(2), range(3), (100000, 100), (0,), (0,))), 101)
    else:
        summarize(gzip.decompress(Path(sys.argv[1]).read_bytes()), Path(sys.argv[2]))  # offline
