"""Match warm frames to Vulkan timestamps and check equivalent strategies."""
import csv
from collections import defaultdict
import gzip
import io
from pathlib import Path
import sys
from typing import Iterable

from patterns import histogram

Row = dict[str, str]
CONFIG = "scene layout alloc cull sim workers rate grouped scattered incremental reuse".split()
STAGES = "maintain propagate query extract visibility pack record compile submit".split()
TIMES = STAGES + "frame process busy gpu tick".split()
WORK = "entities tables changed migrated replaced ranges longest visible allocations packets draws instances copies requests useful_B transfer_B peak_B t1_B t2_B".split()
SCENES = {"forest": 100000, "asteroids": 50000, "city": 100000, "crowd": 100000,
          "particles": 1000000, "mixed": 100000, "ui": 10000, "churn": 100000}


def save(path: Path, rows: list[Row]) -> None:
    stream = io.StringIO()
    writer = csv.DictWriter(stream, list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    data = stream.getvalue().encode()
    if len(data) >= 100 * 1024:
        path = path.with_suffix(".csv.gz")
        data = gzip.compress(data, mtime=0)
        if gzip.decompress(data) != stream.getvalue().encode():
            raise ValueError(f"Compression mismatch for {path}")
    path.write_bytes(data)


def read(path: Path) -> list[Row]:
    if path.exists():
        with path.open() as stream:
            return list(csv.DictReader(stream))
    with gzip.open(path.with_suffix(".csv.gz"), "rt") as compressed:
        return list(csv.DictReader(compressed))


def require(ok: bool, subject: object) -> None:
    if not ok:
        raise ValueError(str(subject))


def ranks(values: Iterable[int]) -> list[int]:
    ordered = sorted(values)
    return [ordered[(p * len(ordered) + 99) // 100 - 1] for p in (50, 95, 99)]


def fields(row: Row, names: list[str]) -> tuple[str, ...]:
    return tuple(row[k] for k in names)


def parse(path: Path, run: str) -> list[Row]:
    frames: list[Row] = []
    device = ""
    gpu: dict[int, Row] = {}
    checks: dict[int, str] = {}
    for line in (path / (run + ".log")).read_text().splitlines():
        if line.startswith("timestamp_device="):
            device = line.split("=", 1)[1]
            continue
        row = dict(item.split("=", 1) for item in line.split())
        if "verified" in row:
            checks[int(row["verified"])] = row["crc"]
        elif "gpu_frame" in row:
            number = int(row["gpu_frame"])
            require(number == len(gpu) + 1, row)
            gpu[number] = row
        else:
            frames.append(row)
    limited = run == "limited"
    size, measured = (7, 1) if limited else (119, 112)
    require(bool(device) and len(frames) == measured * 75 and len(gpu) == size * 75, run)
    require(len(checks) == 75 * (2 if limited else 3), checks)
    results = []
    for index, frame in enumerate(frames):
        group, trial = divmod(index, measured)
        start = size * group
        number = start + 6 + trial + int(trial >= 101)
        require(int(frame["frame"]) == number and int(frame["sample"]) == trial, frame)
        verified = checks[start + 1] if trial == 0 else ""
        if number in checks:
            verified += "-" + checks[number]
        results.append(dict(run=run, device=device, **frame, **gpu[number], crc=verified))
    return results


def validate(r: Row) -> None:
    n = SCENES[r["scene"]]
    city = r["scene"] == "city"
    visible = 120000 if city else n
    instances = 200000 if city and r["cull"] == "all" else visible
    meshes = {"asteroids": 1000, "mixed": 16}.get(r["scene"], 1)
    expected = dict(entities=n, visible=visible, instances=instances, native_instances=instances,
                    native_draws=int(r["draws"]), requests=int(r["allocations"]) + int(r["draws"]) + 2,
                    useful_B=80*instances + 66*meshes, t1_B=int(r["packets"])*80, copies=3, regions=3,
                    step=5 + int(r["sample"]))
    expected["transfer_B"] = expected["bytes"] = (expected["useful_B"] + 3) & ~3
    if r["scene"] == "churn":
        changed = 1000 * int(r["rate"])
        hist = histogram(int(r["step"]), int(r["rate"]), r["scattered"] == "1")
        expected.update(changed=changed, migrated=changed//100, replaced=changed//100,
                        ranges=sum(hist.values()), longest=max(hist, default=0))
    if r["grouped"] == "0":
        expected["packets"] = instances
    require(all(int(r[key]) == val for key, val in expected.items()), (r, expected))
    require(sum(int(r[t + "_ns"]) for t in STAGES) <= int(r["frame_ns"]), r)
    require(min(int(r[t]) for t in ("process_ns", "gpu_ns", "end_interval_ns", "busy_ns")) > 0, r)
    require((int(r["tick_ns"]) > 0) == (r["sim"] != "idle"), r)
    require((int(r["latency_ns"]) >= int(r["frame_ns"])) == (int(r["sample"]) >= 101), r)


def summarize(rows: list[Row]) -> Row:
    first = rows[0]
    result = {k: first[k] for k in ["run", *CONFIG]}
    steady, latency = rows[:101], rows[101:]
    result["samples"] = str(len(steady))
    for k in WORK:
        result[k] = str(ranks(int(r[k]) for r in steady)[0])
    for key in TIMES:
        values = ranks(int(r[key + "_ns"]) for r in steady)
        for label, value in zip(("median", "p95", "p99"), values, strict=True):
            result[f"{key}_{label}_ns"] = str(value) if key != "tick" or value else "NA"
    result["latency_median_ns"] = str(ranks(int(r["latency_ns"]) for r in latency)[0])
    for name, interval in (("completed_fps", "end_interval_ns"), ("ticks_s", "tick_interval_ns")):
        total = sum(int(r[interval]) for r in steady)
        result[name] = f"{101e9 / total:.3f}" if total else "NA"
    for label, a, b in (("packets_per_visible", "packets", "visible"), ("draws_per_visible", "draws", "visible"),
                        ("instances_per_draw", "instances", "draws"), ("mean_table", "entities", "tables"),
                        ("migration_rate", "migrated", "entities"), ("utilization", "busy_ns", "frame_ns")):
        scale = (8 if first["sim"] == "split" else int(first["workers"])) if label == "utilization" else 1
        result[label] = f"{sum(int(r[a]) for r in steady) / sum(int(r[b]) for r in steady) / scale:.7f}"
    return result


def matrix(path: Path, images: dict[tuple[str, ...], str],
           signatures: dict[tuple[str, ...], tuple[str, ...]]) -> list[Row]:
    fresh = (path / "forward.log").exists()
    data = [r for run in ("forward", "reverse", "limited") for r in parse(path, run)] if fresh else read(path / "samples.csv")
    groups: dict[tuple[str, ...], list[Row]] = defaultdict(list)
    for r in data:
        validate(r)
        cfg = fields(r, CONFIG)
        groups[r["run"], *cfg].append(r)
        # Reversing the suite or changing counter publication cannot change work.
        key = (r["sample"], *cfg)
        work = fields(r, ["device", *WORK])
        require(signatures.setdefault(key, work) == work, (key, work, signatures[key]))
        # Compare checksums across layouts, recording strategies, culling,
        # allocation, pool variants and both extraction strategies.
        if r["crc"]:
            image = (r["scene"], r["rate"], r["scattered"], str(r["sim"] != "idle"),
                     r["sample"], str(r["run"] == "limited"))
            require(images.setdefault(image, r["crc"]) == r["crc"], (image, r["crc"], images[image]))
    order = [[k[1:] for k in groups if k[0] == run] for run in ("forward", "reverse", "limited")]
    require(len(order[0]) == 75 and order[0] == order[1][::-1] == order[2], path)
    result = []
    for key, rows in groups.items():
        size = 1 if key[0] == "limited" else 112
        require([int(r["sample"]) for r in rows] == list(range(size)), key)
        if size > 1:
            result.append(summarize(rows))
    if fresh:
        save(path / "samples.csv", data)
    return result


def controls(root: Path) -> list[Row]:
    result: list[Row] = []
    grid: dict[tuple[str, str], list[int]] = defaultdict(list)
    for row in read(root / "grid.csv"):
        grid[row["mode"], row["run"]].append(int(row["ns"]))
    require(len(grid) == 14, grid.keys())
    for (mode, run), values in sorted(grid.items()):
        require(len(values) == 101, mode)
        result.append(dict(mode=mode, cpu="NA", run=run, stage="grid",
                           **dict(zip(("median_ns", "p95_ns", "p99_ns"), map(str, ranks(values)), strict=True))))
    for pool in ("old", "padded", "current"):
        for cpu in ("2", "3", "10"):
            for run in ("1", "2"):
                rows = read(root / f"{pool}-{cpu}-{run}.csv")
                require([int(r["sample"]) for r in rows] == list(range(101)), pool)
                require(all(fields(r, ["scene", "workers", "result", "draws", "transfer_B", "t2_B", "peak_B"]) ==
                            ("unique", "1", "ok", "100000", "8000000", "6800124", "29725252") for r in rows), pool)
                for stage in ("record", "sync", "serial", "cpu"):
                    times = ranks(int(r[stage + "_ns"]) for r in rows)
                    result.append(dict(mode=pool, cpu=cpu, run=run, stage=stage,
                                       **dict(zip(("median_ns", "p95_ns", "p99_ns"), map(str, times), strict=True))))
    return result


def dirty_ranges(root: Path) -> list[Row]:
    """Retain the complete distribution, including runs split at slot zero."""
    result = []
    for r in read(root / "published" / "samples.csv"):
        if (r["run"], r["scene"], r["incremental"]) != ("forward", "churn", "1"):
            continue
        rate, step = int(r["rate"]), int(r["step"])
        hist = histogram(step, rate, r["scattered"] == "1")
        require(sum(size * n for size, n in hist.items()) == int(r["changed"]), r)
        lengths = " ".join(f"{size}x{n}" for size, n in sorted(hist.items()))
        result.append(dict(step=r["step"], rate=r["rate"], scattered=r["scattered"],
                           ranges=r["ranges"], lengths=lengths, dirty_matrix_B=str(rate * 1000 * 64),
                           useful_B=r["useful_B"], transfer_B=r["transfer_B"], copies=r["copies"]))
    require(len(result) == 112 * 14, len(result))
    return result


def main(root: Path) -> None:
    images: dict[tuple[str, ...], str] = {}
    signatures: dict[tuple[str, ...], tuple[str, ...]] = {}
    outputs = {"controls": controls(root / "controls")}
    for label in ("control", "published"):
        outputs[label] = matrix(root / label, images, signatures)
    tables = {root / directory / "percentiles.csv": rows for directory, rows in outputs.items()}
    tables[root / "ranges.csv"] = dirty_ranges(root)
    for path, rows in tables.items():
        if path.exists() or path.with_suffix(".csv.gz").exists():
            require(read(path) == rows, path)
        else:
            save(path, rows)
    print(f"Checked {len(signatures)} distinct case/sample pairs and {len(images)} image groups")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
