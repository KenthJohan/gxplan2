"""Report paired recording results from verified compact.py summaries."""
import csv
import gzip
from pathlib import Path
from statistics import median
import sys

from samples import require

Row = dict[str, str]
Series = dict[tuple[int, str], Row]


def read(path: Path, fields: str) -> dict[tuple[str, ...], Series]:
    groups: dict[tuple[str, ...], Series] = {}
    file = path / "summary.csv"
    with file.open() if file.exists() else gzip.open(path / "summary.csv.gz", "rt") as stream:
        for row in csv.DictReader(stream):
            key = tuple(row[name] for name in fields.split())
            series = groups.setdefault(key, {})
            arm = int(row["run"]), row["arm"]
            require(arm not in series, f"duplicate {key} {arm}")
            series[arm] = row
    return groups


def compare(series: Series, control: str, candidate: str, fields: str, fixed: str) -> None:
    pairs = [(series[i, control], series[i, candidate]) for i in range(1, 5)]
    for a, b in pairs:
        for field in ("inputs regions bytes draws_p50 draws_p95 draws_p99 t2_B_p50 t2_B_p95 t2_B_p99 " + fixed).split():
            require(a[field] == b[field], f"{field} changed in {a['scene']} {candidate} run {a['run']}")
    print(f"  {candidate} / {control}")
    for field in fields.split():
        first = [float(a[field]) for a, _ in pairs]
        second = [float(b[field]) for _, b in pairs]
        unit = 1000 if "_ns" in field else 1
        print(f"    {field:<21} {median(first)/unit:12.2f} {median(second)/unit:12.2f}", end="")
        if min(first) > 0:
            ratios = [y / x for x, y in zip(first, second)]
            print(f"  {median(ratios):.4f} [{min(ratios):.4f}, {max(ratios):.4f}]  {sum(r > 1 for r in ratios)}/4 > 1", end="")
        print()


def recheck(root: Path, probe: str, repeat: str, field: str) -> None:
    """Keep the original and selected repeat separate above. Compare signs within each layout."""
    for layout in ("normal", "rotated"):
        first, second = [read(root / f"{name}-{layout}", "scene api mode variant") for name in (probe, repeat)]
        for key, series in second.items():
            groups = (first[key], series)
            samples = [[int(group[i, arm][field]) for arm in ("before", "after", "self1", "self2")]
                       for group in groups for i in range(1, 5)]
            change = [b / a for a, b, _, _ in samples]
            baseline = [d / c for _, _, c, d in samples]
            delta = [(b - a) / 1000 for a, b, _, _ in samples]
            print("combined", layout, *key, field)
            print(f"  candidate {median(change):.4f} ({sum(x > 1 for x in change)}/8 up), "
                  f"self {median(baseline):.4f} ({sum(x > 1 for x in baseline)}/8 up), "
                  f"{sum(x > y for x, y in zip(change, baseline))}/8 above paired self, "
                  f"delta us {median(delta):.2f} [{min(delta):.2f}, {max(delta):.2f}]")


def report(root: Path) -> None:
    print("Medians (time in us), then paired ratio median, range and count above one")
    whole = (root / "choice").is_dir()
    probes = ["gate", "stages"]
    if (root / "confirm-normal").is_dir():
        probes.extend(("confirm", "resolve"))
    for probe in probes:
        fields = "compile_ns_p50 validation_ns_p50 host_fps fps gpu_ns_p50 latency_ns_p99"
        if whole:
            fields += " begin_ns_p50 record_ns_p50 submit_ns_p50 latency_ns_p95 cpu_ns_p50 process_ns"
        if probe in ("stages", "resolve"):
            fields += " resolve_ns_p50 gather_ns_p50 packet_ns_p50 partition_ns_p50 sort_ns_p50 batch_ns_p50 allocate_ns_p50"
        for layout in ("normal", "rotated"):
            rows = read(root / f"{probe}-{layout}", "scene api mode variant")
            require(len(rows) == (2 if probe in ("confirm", "resolve") else 5), "incomplete disputed matrix")
            for key, series in rows.items():
                print(probe, layout, *key)
                if whole:
                    for row in series.values():
                        row["process_ns"] = str(int(row["window_cpu"]) // int(row["n"]))
                for a, b in (("before", "after"), ("self1", "self2")):
                    compare(series, a, b, fields, "placement t1_B_p50 peak_B_p50 vk_pipeline vk_sets vk_vertex vk_index")
    if "confirm" in probes:
        recheck(root, "gate", "confirm", "compile_ns_p50")
        recheck(root, "stages", "resolve", "resolve_ns_p50")
    rows = read(root / ("choice" if whole else "active"), "scene order variant workers cap" + (" api" if whole else ""))
    require(len(rows) == (22 if whole else 11), "incomplete active matrix")
    for key, series in rows.items():
        print("active", *key)
        fields = ("produce_ns_p50 compile_ns_p50 front_ns_p50 process_ns gpu_ns_p50 drained_ns_p95 drained_ns_p99 "
                  "host_fps fps packets_p50 t1_B_p50 peak_B_p50 retained_B_p50 scratch_B_p50 count_ns_p50 "
                  "scatter_ns_p50 record_ns_p50 resolve_ns_p50 gather_ns_p50 packet_check_ns_p50 partition_ns_p50 "
                  "sort_ns_p50 batch_ns_p50 allocate_ns_p50 instance_ns_p50 copy_ns_p50 emit_ns_p50 validation_ns_p50")
        if whole:
            fields += " begin_ns_p50 pack_ns_p50 drained_ns_p50"
        fixed = "requests_p50 selections_p50 geometry_B"
        arm = "compact" if key[1] == "hash" else "linear"
        compare(series, "ordinary", arm, fields, fixed)
        if (1, "singleton") in series:
            compare(series, "singleton", arm, fields, fixed)


if __name__ == "__main__":
    report(Path(sys.argv[1]))
