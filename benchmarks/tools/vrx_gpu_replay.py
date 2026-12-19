"""Reconcile the strict SDL pairs, original staging controls and validator probes."""
import csv
import gzip
import sys
from pathlib import Path
from itertools import groupby

from vrx_gpu_samples import Row, paired_frames
from vrx_gpu_scaling import MODES, CADENCE, LATENCY
from vrx_gpu_staging import check, setup, TIMES, METRICS
from vrx_percentiles import percentiles

STATES = ("fixed", "geometry", "material", "pipeline")
SIZES = (1000, 10000, 25000, 50000, 75000, 100000)
BINDINGS = ("pipelines", "materials", "samplers", "buffers")
COSTS = ("upload", "pass", "bind", "draw")
KEY = ("scene", "policy", "input", "path")
COUNTS = (*BINDINGS, *METRICS)
CATEGORIES = tuple(f"{c}_{k}" for c in COSTS for k in ("count", "ns"))


def matrix(reverse: bool, sweep: bool) -> list[tuple[str, ...]]:
    step = -1 if reverse else 1
    result: list[tuple[str, ...]] = [(scene, p, "100000", "vrx") for scene in ("identical", "unique")
              for p in ("full", "static")[::step]]
    if sweep:
        result.extend((scene, "full", str(n), path) for n in SIZES[::step]
                      for scene in STATES for path in ("vrx", "sdl")[::step])
    result.append(("sparse", "shared", "0", "vrx"))
    return result


def verify(row: Row, mode: str, profile: bool) -> None:
    scene, n = row["scene"], int(row["input"])
    check(row, mode, strict_draws=n if scene in STATES else 0)
    pipes = n if scene == "pipeline" else int(n > 0)
    pairs = n if scene == "material" else pipes
    buffers = 2*n + 2 if scene in ("geometry", "unique") else 4*pipes
    if tuple(int(row[c]) for c in BINDINGS) != (pipes, pairs, pairs, buffers):
        raise ValueError(f"Binding mismatch {row}")
    if profile:
        draws = int(row["draws"])
        counts = (int(row["copies"]), 4, pipes + 2*pairs + buffers + draws, draws)
        if (counts != tuple(int(row[c+"_count"]) for c in COSTS)
                or sum(int(row[c+"_ns"]) for c in COSTS) > int(row["validation_ns"])):
            raise ValueError(f"Validation accounting mismatch {row}")


def summarize(directory: Path) -> None:
    devices: set[str] = set()
    signatures: dict[tuple[str, ...], tuple[str, ...]] = {}
    tags = ("variant", "run", "mode", *KEY)
    metrics = tuple(c for c in COUNTS if c not in tags)
    with gzip.open(directory / "samples.csv.gz", "wt", newline="") as raw, \
            (directory / "percentiles.csv").open("w", newline="") as out:
        samples = csv.writer(raw, lineterminator="\n")
        stats = csv.writer(out, lineterminator="\n")
        samples.writerow([*tags, "sample", "frame", *metrics, *TIMES, *CATEGORIES])
        stats.writerow([*tags, "samples", *metrics,
                        *(f"{t[:-3]}_{p}_ns" for t in TIMES for p in ("median", "p95", "p99")),
                        *(f"replay_{p}_ns_per_draw" for p in ("median", "p95", "p99")),
                        *(f"{c}_{k}" for c in COSTS for k in ("count", "median_ns", "ns_per_op"))])
        for i, mode in enumerate((*MODES, "throughput", "throughput")):
            profile = i >= 4
            variant = "profile" if profile else "ordinary"
            reverse = i == 5 if profile else i >= 2
            path = directory / f"{variant}-{i % 4}.log"
            device, _, rows = paired_frames(path)
            devices.add(device)
            setup(path)
            groups = groupby(rows, lambda r: tuple(r[c] for c in KEY))
            for expected, (key, group) in zip(matrix(reverse, not profile and mode == "throughput"),
                                               groups, strict=True):
                frames = list(group)
                if (len(devices) != 1 or key != expected or
                        [int(r["sample"]) for r in frames] != list(range(-5, 101))):
                    raise ValueError(f"Unexpected series {key}, expected {expected}")
                prefix = [variant, str(1 + reverse), mode, *key]
                for r in frames:
                    verify(r, mode, profile)
                measured = frames[5:]
                for r in measured:
                    signature = tuple(r[c] for c in metrics)
                    if signatures.setdefault(key[:-1], signature) != signature:
                        raise ValueError(f"Unmatched work {key}")
                    samples.writerow([*prefix, r["sample"], r["frame"], *signature,
                                      *(r[c] for c in TIMES), *(r.get(c, "") for c in CATEGORIES)])
                values = {t: percentiles([int(r[t]) for r in measured]) for t in TIMES}
                missing = CADENCE if mode == "latency" else LATENCY
                draws = int(measured[0]["draws"])
                costs: list[int | float | str] = []
                for c in COSTS:
                    if profile:
                        count = int(measured[0][c+"_count"])
                        median = percentiles([int(r[c+"_ns"]) for r in measured])[0]
                        costs.extend([count, median, median/count if count else ""])
                    else:
                        costs.extend([""]*3)
                stats.writerow([*prefix, len(measured), *signatures[key[:-1]],
                                *(x if t not in missing else "" for t in TIMES for x in values[t]),
                                *(x/draws if draws else "" for x in values["replay_ns"]), *costs])


def audit(directory: Path) -> None:
    native = ("vk_pipeline", "vk_sets", "vk_vertex", "vk_index", "native_draws", "native_instances")
    device, _, rows = paired_frames(directory / "audit.log")
    signatures: dict[tuple[str, ...], tuple[str, ...]] = {}
    groups = groupby(rows, lambda r: tuple(r[c] for c in KEY))
    with (directory / "bindings.csv").open("w", newline="") as out:
        writer = csv.writer(out, lineterminator="\n")
        writer.writerow(["device", *KEY, *BINDINGS, *native])
        for expected, (key, group) in zip(matrix(False, True), groups, strict=True):
            frames = list(group)
            if key != expected or [int(r["sample"]) for r in frames] != list(range(-5, 1)):
                raise ValueError(f"Missing audit frames {key}")
            for r in frames:
                verify(r, "throughput", False)
                if r["sample"] == "-5":
                    continue
                work = tuple(r[c] for c in native)
                pair = (key[0], key[2])
                if signatures.setdefault(pair, work) != work or (int(r["draws"]) and "0" in work):
                    raise ValueError(f"Native binding mismatch {key} {work}")
            writer.writerow([device, *key, *(frames[-1][c] for c in (*BINDINGS, *native))])


if __name__ == "__main__":
    (audit if sys.argv[2:] == ["--audit"] else summarize)(Path(sys.argv[1]))
