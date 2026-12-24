"""Paired setup recovery estimates from a checked --reuse summary on stdin."""
import csv
from math import ceil
from pathlib import Path
import sys

from paired import KEY, expected, require


def recover(cost: int, saving: float) -> int | str:
    return ceil(cost / saving) if saving > 0 else "NA"


def report(root: Path) -> None:
    with (root / "windows.csv").open() as source:
        windows = list(csv.DictReader(source))
    with (root / "memory.csv").open() as source:
        storage = {(r["api"], r["scene"]): r["plan_B"] for r in csv.DictReader(source) if r["stage"] == "setup"}
    runs: dict[tuple[str, ...], dict[str, tuple[int, int, int]]] = {}
    for w, row in zip(windows, csv.DictReader(sys.stdin), strict=True):
        key = tuple(w[k] for k in KEY)
        require(key == tuple(row[k] for k in KEY), key)
        group = runs.setdefault(key[:-1], {})
        require(key[-1] not in group, key)
        group[key[-1]] = int(row["frame_ns_p50"]), int(w["elapsed_ns"]), int(w["build_ns"])
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow([*KEY[:-1], "build_ns", "plan_B", "cpu_saved_ns", "cpu_frames",
                     "completed_saved_ns", "completed_frames", "fps_change_pct"])
    for (run, api, scene), arms in runs.items():
        if scene == "explicit":
            continue
        n = expected(scene)[0]
        fresh_cpu, fresh_window, _ = arms["fresh"]
        plan_cpu, plan_window, build = arms["plan"]
        cpu = fresh_cpu - plan_cpu
        completed = (fresh_window - plan_window) / n
        writer.writerow([run, api, scene, build, storage[api, scene], cpu, recover(build, cpu),
                         round(completed, 2), recover(build, completed), round(100*(fresh_window/plan_window-1), 3)])


if __name__ == "__main__":
    report(Path(sys.argv[1]))
