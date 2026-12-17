"""Check the direct geometry audit and mixed-frame controls before summarizing."""
import csv
import gzip
import sys
from functools import cache
from itertools import groupby
from pathlib import Path

from vrx_gpu_samples import COUNTS, Row, paired_frames
from vrx_gpu_scaling import STAGES
from vrx_percentiles import percentiles

REBIND = ("both", "vertex", "index", "neither")
FAST = {"shared": 100000, "same1": 75000, "cut1": 99999, "phase1": 99999,
        "same8": 75000, "cut8": 100000, "phase8": 100000, "world": 92000}
KEY = ("scene", "input", "policy")
WORK = (*COUNTS[1:], "materials", "buffers", "native_draws", "native_instances")
NATIVE = ("vk_pipeline", "vk_sets", "vk_vertex", "vk_index")
NESTED = ("validate_ns", "sort_ns", "batch_ns")
TIMES = (*STAGES, *NESTED, "cpu_ns", "gpu_ns", "end_interval_ns")


def matrix(reverse: bool, audit: bool, rotation: int) -> list[tuple[str, int, str]]:
    step = -1 if reverse else 1
    groups = [("unique", size, policy) for size in (1000, 100000)[::step]
              for policy in REBIND[rotation:] + REBIND[:rotation]]
    if audit or rotation:
        return groups
    mixed = [(scene, 100000, policy) for scene in FAST for policy in ("local", "full", "frame")]
    return groups + mixed[::step]


@cache
def runs(scene: str) -> int:
    if scene != "world":
        # All 256 materials occur in each large interval. The last K packets
        # of phase zero use K distinct materials and a second mesh.
        return 1024 + (0 if scene == "shared" else int(scene[-1]))
    opaque = sorted(((j * 2654435761 >> 24) % 256, j * 7919 % 1024, j)
                    for j in range(90000, 94000))
    changes = sum(1 for _ in groupby(opaque, lambda v: (v[0], v[2] % 16)))
    return 3 * 256 + changes + 2 + 2000 + 2000


def check(row: Row, audit: bool) -> None:
    def val(k: str) -> int:
        return int(row[k])

    n, scene, policy = val("input"), row["scene"], row["policy"]
    ref = val("sample") == -5
    draws = n if ref or scene == "unique" else runs(scene)
    counts = dict(draws=draws, native_draws=draws, instances=n, native_instances=n,
                  fast=FAST[scene] if (policy == "local" or (scene == "shared" and policy == "frame")) and not ref else 0,
                  requests=draws + 3, copies=n + 3 if ref else 3,
                  useful_B=146*n, transfer_B=146*n, t1_B=80*n)
    if scene == "unique":
        counts.update(buffers=2*n+2, materials=1)
    if audit:
        counts.update(vk_pipeline=1, vk_sets=4*n,
                      vk_vertex=n if ref or policy in ("both", "vertex") else 1,
                      vk_index=n if ref or policy in ("both", "index") else 1)
    if any(val(k) != v for k, v in counts.items()):
        raise ValueError(f"Unexpected work {row} vs {counts}")
    if (sum(map(val, STAGES)) > val("cpu_ns") or sum(map(val, NESTED)) > val("compile_ns")
            or (val("sample") >= 0 and min(map(val, TIMES)) <= 0)):
        raise ValueError(f"Missing or overlapping stages {row}")


def summarize(directory: Path, logs: Path) -> None:
    devices: set[str] = set()
    signatures: dict[tuple[str, int], tuple[str, ...]] = {}
    tags = ("order", *KEY)
    with gzip.open(directory / "samples.csv.gz", "wt", newline="") as raw, \
            (directory / "bindings.csv").open("w", newline="") as bindings, \
            (directory / "percentiles.csv").open("w", newline="") as summary:
        samples = csv.writer(raw, lineterminator="\n")
        audit_rows = csv.writer(bindings, lineterminator="\n")
        stats = csv.writer(summary, lineterminator="\n")
        samples.writerow([*tags, "sample", "frame", "fast", *WORK, *TIMES])
        audit_rows.writerow(["device", *tags, "frames", *NATIVE, "native_draws", "native_instances"])
        stats.writerow([*tags, "samples", "fast", *WORK,
                        *(f"{t[:-3]}_{p}_ns" for t in TIMES for p in ("median", "p95", "p99")),
                        *(f"replay_{p}_ns_per_draw" for p in ("median", "p95", "p99")), "completed_fps"])
        for variant in ("ordinary", "audit"):
            audit = variant == "audit"
            for trial in range(8):
                reverse, rotation = divmod(trial, 4)
                order = ("reverse" if reverse else "forward") + f"-{rotation}"
                device, _, rows = paired_frames(logs / f"{variant}-{order}.log")
                devices.add(device)
                groups = groupby(rows, lambda r: (r["scene"], int(r["input"]), r["policy"]))
                for expected, (key, group) in zip(matrix(bool(reverse), audit, rotation), groups, strict=True):
                    frames = list(group)
                    if (len(devices) != 1 or key != expected or
                            [int(r["sample"]) for r in frames] != list(range(-5, 1 if audit else 101))):
                        raise ValueError(f"Unexpected series {key}, expected {expected}")
                    for row in frames:
                        check(row, audit)
                        if row["sample"] != "-5":
                            work = tuple(row[c] for c in WORK)
                            if signatures.setdefault(key[:2], work) != work:
                                raise ValueError(f"Unmatched work in {key}")
                    last = frames[-1]
                    if audit:
                        audit_rows.writerow([device, order, *key, len(frames)-1,
                                             *(last[c] for c in (*NATIVE, "native_draws", "native_instances"))])
                        continue
                    measured = frames[5:]
                    for row in measured:
                        samples.writerow([order, *key, row["sample"], row["frame"], row["fast"],
                                          *(row[c] for c in (*WORK, *TIMES))])
                    times = {t: percentiles([int(r[t]) for r in measured]) for t in TIMES}
                    fps = 1e9 * len(measured) / sum(int(r["end_interval_ns"]) for r in measured)
                    stats.writerow([order, *key, len(measured), last["fast"], *signatures[key[:2]],
                                    *(v for t in TIMES for v in times[t]),
                                    *(v/int(last["draws"]) for v in times["replay_ns"]), f"{fps:.3f}"])


if __name__ == "__main__":
    summarize(Path(sys.argv[1]), Path(sys.argv[2]))
