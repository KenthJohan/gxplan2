"""Reject incomplete or unequal execution runs before comparing elapsed times."""
import csv
import gzip
import sys
from pathlib import Path
from typing import Iterator

ARMS = ("7e", "live", "pair", "pairlive", "reuse", "exact", "split")
CPU = ("7e", "live", "pair", "pairlive", "split", "exact")
BACKENDS = ("sdl", "vulkan")
CONTROLS = ("read1", "read1k", "read10k", "read100k", "groups1", "groups16", "groups256",
            "match", "fan_in", "fan_out", "separate", "share8", "share64", "chain", "bridge",
            "dense", "cold_dense", "after_dense", "cold100k", "after100k")
# Expanded accesses, original arcs, distinct pairs, live pairs, live work,
# removed work, entry bytes, record bytes, optimized draws, dispatches.
WORK = {
    "reads": (100003, 100000, 1, 1, 2, 0, 32, 0, 100000, 1),
    "small": (4, 1, 1, 1, 2, 0, 32, 0, 1, 1),
    "hidden": (4, 1, 1, 1, 2, 0, 32, 0, 1, 1),
    "unique": (385, 128, 128, 128, 129, 0, 4096, 0, 128, 128),
    "resident": (30001, 0, 0, 0, 1, 0, 640000, 160000, 1, 0),
    "explicit": (0, 0, 0, 0, 0, 0, 640000, 160000, 1, 0),
    "dense": (30001, 0, 0, 0, 1, 0, 640000, 160000, 2, 0),
    "sparse": (30001, 0, 0, 0, 1, 0, 640000, 160000, 9975, 0),
    "effects": (16, 9, 6, 6, 4, 0, 256, 64, 4, 0),
    "views": (3084, 1033, 10, 10, 8, 0, 65664, 16384, 4, 4),
    "half": (3084, 1028, 7, 3, 4, 4, 65664, 8192, 2, 2),
    "quarter": (3084, 1027, 7, 1, 2, 6, 65664, 4096, 1, 1),
    "shared": (3078, 1033, 10, 10, 5, 0, 65568, 16384, 4, 1),
}
Row = dict[str, str]


def read(root: Path, name: str) -> Iterator[Row]:
    path = root / f"{name}.csv"
    source = path.open() if path.exists() else gzip.open(str(path) + ".gz", "rt")
    with source:
        yield from csv.DictReader(source)


def require(ok: bool, label: object) -> None:
    if not ok:
        raise ValueError(f"invalid execution sample {label}")


def peaks(a: dict[str, int], key: tuple[str, ...]) -> None:
    # Category maxima need not coincide. The concurrent high-water mark
    # must fit between the largest category and their sum.
    groups = ("decl", "index", "edge", "other", "pub")
    for group in (*groups, "total"):
        require(0 <= a[group + "_used"] <= a[group + "_reserved"], key)
    for field in ("used", "reserved"):
        values = [a[group + "_" + field] for group in groups]
        require(max(values) <= a["total_" + field] <= sum(values), key)
    require(a["decl_reserved"] >= a["access_B"] and
            a["edge_reserved"] >= a["arc_B"] + a["lookup_B"], key)


def audit_rows(rows: Iterator[Row]) -> None:
    sizes: dict[tuple[int, str], tuple[int, ...]] = {}
    storage: dict[tuple[str, int, str], dict[str, int]] = {}
    for arm in ARMS:
        combined = arm in ("pair", "pairlive", "split")
        compact = arm in ("live", "pairlive")
        for backend in BACKENDS:
            for mode in (0, 1):
                max_groups = max_passes = max_draws = 0
                for scene, work in WORK.items():
                    row = next(rows)
                    key = arm, backend, str(mode), scene
                    require(tuple(row.pop(k) for k in ("arm", "backend", "mode", "scene")) == key, key)
                    a = {k: int(v) for k, v in row.items()}
                    uses, arcs, pairs, live_pairs, live, removed, entry, records, draws, dispatches = work
                    if mode and records:
                        draws = records // 16
                    expected = uses, pairs if combined else arcs, pairs, live_pairs, live, removed, entry, records, draws, dispatches
                    require(tuple(a[k] for k in ("accesses", "arcs", "pairs", "live_pairs", "live", "removed",
                                                  "entry_B", "records_B", "draws", "dispatches")) == expected, key)
                    require(a["transfer_B"] == entry + records and a["retained_B"] == 0, key)
                    # Reference mode keeps each input and generated instance request.
                    cameras = 4 if scene in ("views", "half", "quarter") else dispatches
                    requests = cameras + int(records > 0) + records // 16
                    require(a["regions"] == (requests if mode else 1), key)
                    if combined and arcs:
                        require(a["lookup_B"] > 0 and a["probes"] >= arcs, key)
                    else:
                        require(a["lookup_B"] == a["probes"] == 0, key)
                    require(a["result_B"] == (0 if compact else 12 * live_pairs), key)
                    live_arcs = {"half": 514, "quarter": 256}.get(scene, arcs)
                    published = live_pairs if combined else live_arcs
                    require(a["dep_B"] == (0 if compact else 12 * published), key)
                    publication = (4 + 8 * live if compact else 32 + 8 * live + a["dep_B"]) if live else 0
                    require(a["pub_reserved"] == publication, key)
                    require(a["access_B"] >= 72 * uses and (arm != "exact" or a["access_B"] == 72 * uses), key)
                    require(a["total_reserved"] >= a["total_used"] >= a["pub_reserved"] and
                            a["total_reserved"] >= a["access_B"] + a["lookup_B"], key)
                    peaks(a, key)
                    # Frozen 7F.2 x86-64 layout. Count *inputs* before culling
                    # and keep the high water even through explicit frames.
                    inputs = (entry - 32 * cameras) // 64 if records else draws
                    max_draws = max(max_draws, inputs)
                    max_groups = max(max_groups, live + removed)
                    max_passes = max(max_passes, live - dispatches)
                    spans = 2 * 16 * max_draws + 4 * (max_groups + 1)
                    graph = (16 + 96 + 4 * (arm == "reuse")) * max_groups + 40 * max_passes
                    require((a["span_capacity_B"], a["graph_capacity_B"]) == (spans, graph), key)
                    signature = tuple(a[k] for k in ("regions", "t1_B", "t2_B", "span_capacity_B"))
                    require(sizes.setdefault((mode, scene), signature) == signature, key)
                    require(storage.setdefault((arm, mode, scene), a) == a, key)
                    control = storage["7e", mode, scene]
                    extra = 4 * (live + removed) if arm == "reuse" else 0
                    require(a["compiler_B"] == control["compiler_B"] + extra, key)
    require(next(rows, None) is None, "extra audit")


def audit(root: Path) -> None:
    audit_rows(read(root, "audit"))


def controls(root: Path) -> None:
    rows = read(root, "cpu")
    baseline: dict[tuple[str, int], tuple[str, ...]] = {}
    for run, arms in enumerate((CPU, CPU[::-1]), 1):
        for arm in arms:
            for scene in CONTROLS:
                for i in range(101):
                    row = next(rows)
                    key = str(run), arm, scene, str(i)
                    require(tuple(row[k] for k in ("run", "arm", "case", "trial")) == key, key)
                    signature = tuple(row[k] for k in ("seed", "accesses", "live", "published"))
                    require(baseline.setdefault((scene, i), signature) == signature and int(row["wall_ns"]) > 0, key)
    require(next(rows, None) is None, "extra control")


def frames(root: Path) -> None:
    rows = read(root, "frames")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    times = ("frame_ns", "compile_ns", "partition_ns", "publish_ns", "order_ns")
    writer.writerow(["run", "arm", "backend", "scene", "completed_ns", "process_ns",
                     *(f"{k}_p{p}" for k in times for p in (50, 95, 99))])
    for run in range(1, 5):
        for arm in ARMS if run % 2 else ARMS[::-1]:
            for backend in BACKENDS if run % 2 else BACKENDS[::-1]:
                for scene, work in WORK.items():
                    key = str(run), arm, backend, scene
                    samples: dict[str, list[int]] = {k: [] for k in times}
                    elapsed = cpu = 0
                    for i in range(101):
                        row = next(rows)
                        require(tuple(row.pop(k) for k in ("run", "arm", "backend", "scene")) == key, key)
                        a = {k: int(v) for k, v in row.items()}
                        require(a["frame"] == i and (a["draws"], a["dispatches"]) == work[-2:] and
                                a["transfer_B"] == work[6] + work[7], key)
                        require(a["frame_ns"] >= a["compile_ns"] >= a["partition_ns"] + a["order_ns"] and
                                a["partition_ns"] >= a["publish_ns"] >= 0 and
                                (scene != "explicit" or not a["publish_ns"]), key)
                        if not i:
                            elapsed, cpu = a["window_ns"], a["cpu_ns"]
                        require(0 < elapsed == a["window_ns"] and 0 < cpu == a["cpu_ns"], key)
                        for k in times:
                            samples[k].append(a[k])
                    require(elapsed >= sum(samples["frame_ns"]), key)
                    writer.writerow([*key, round(elapsed / 101), round(cpu / 101),
                                     *(sorted(v)[i] for v in samples.values() for i in (50, 95, 99))])
    require(next(rows, None) is None, "extra timing")


if __name__ == "__main__":
    directory = Path(sys.argv[1])
    audit(directory)
    controls(directory)
    frames(directory)
