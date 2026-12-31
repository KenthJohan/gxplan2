"""Check the same external workload in two builds and summarize paired ratios."""
import argparse
import csv
import gzip
import io
from pathlib import Path
from statistics import median

from integrated import APIS, MODES, SCENES, Trial, VRX_PATHS, report
from native import BGFX, ROCKS
from paired_graphs import trials
from samples import require

Row = dict[str, str]
Rows = dict[tuple[Trial, int], Row]
FIXED = ("budget", "n", "regions", "bytes", "resident_geometry_B", "placement", "breakdown",
         "vk_pipeline", "vk_sets", "vk_index", "addresses",
         *(f"{field}_p{p}" for field in ("draws", "t1_B", "t2_B", "peak_B") for p in (50, 95, 99)))
METRICS = ("compile_ns_p50", "validation_ns_p50", "process", "gpu_ns_p50", "fps", "host",
           "latency_ns_p50", "latency_ns_p95", "latency_ns_p99")


def load(path: Path) -> Rows:
    file, = path.glob("summary.csv*")
    data = file.read_bytes()
    if file.suffix == ".gz":
        data = gzip.decompress(data)
    rows: Rows = {}
    for row in csv.DictReader(io.StringIO(data.decode())):
        case = Trial(SCENES.index(row["scene"]), int(row["inputs"]), APIS.index(row["api"]),
                     MODES.index(row["mode"]), row["binary"], row["variant"], int(row["workers"]),
                     int(row["render_thread"]), int(row["busy"]))
        key = case, int(row["run"])
        require(row["phase"] == "time" and key not in rows, f"unexpected row {key}")
        row["process"] = str(int(row["window_cpu"]) / int(row["n"]))
        row["host"] = str(1e9 * int(row["n"]) / (int(row["window_end"]) - int(row["window_start"])))
        rows[key] = row
    require(bool(rows), f"empty summary in {path}")
    return rows


def replay(path: Path, group: str, recheck: Path | None) -> list[bytes]:
    data = gzip.decompress((path / "samples.log.gz").read_bytes())
    summary = report(group, data, trials(recheck, group))
    file, = path.glob("summary.csv*")
    saved = file.read_bytes()
    require(summary == (gzip.decompress(saved) if file.suffix == ".gz" else saved), f"replay {path}")
    # Probes are ordered by the matrix. Match the actual images, capacities
    # and T2 digests across builds, independently of timing and setup costs.
    checks = []
    for line in io.BytesIO(data):
        if line.startswith((b"case=probe", b"timestamp_device=", b"image=", b"unsupported ")):
            checks.append(line)
        if b" digest=" in line:
            checks.append(line.split(b" digest=")[1].split()[0])
    return checks


def compare(before: Rows, after: Rows) -> None:
    require(before.keys() == after.keys(), "different trials")
    groups: dict[str, list[tuple[Row, Row]]] = {}
    variable = 0
    for key, a in before.items():
        b = after[key]
        for field in FIXED:
            require(a[field] == b[field], f"{key} {field} {a[field]} vs {b[field]}")
        if a["vk_vertex"] != b["vk_vertex"]:
            # Concurrent bgfx encoders can interleave opaque mesh spans.
            # integrated.check_bindings checks their bounds on replay.
            case, _ = key
            require(case.api == BGFX and case.scene == ROCKS and case.workers > 1, f"{key} vertex binds")
            variable += 1
            continue
        if a["placement"] == "matched":
            label = a["api"] + ("-" + a["variant"] if key[0].api in VRX_PATHS else "")
            groups.setdefault(label, []).append((a, b))
    print(len(before), "rows,", variable, "variable bindings,", sum(map(len, groups.values())), "matched pairs")
    print("path pairs", *METRICS)
    for name, pairs in sorted(groups.items()):
        results = []
        for field in METRICS:
            ratios = [float(b[field]) / float(a[field]) for a, b in pairs
                      if a[field] not in ("NA", "0") and b[field] != "NA"]
            results.append(f"{median(ratios):.3f}" if ratios else "-")
        print(name, len(pairs), *results)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("group", choices=("graphs", "threads", "core", "scale"))
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("--replay", action="store_true", help="recompute summaries and check probe digests")
    parser.add_argument("--recheck", type=Path, help="trial list used with paired_graphs.py")
    args = parser.parse_args()
    if args.replay:
        require(replay(args.before, args.group, args.recheck) == replay(args.after, args.group, args.recheck),
                "different probe outputs")
    compare(load(args.before), load(args.after))
