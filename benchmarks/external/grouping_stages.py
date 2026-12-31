"""Locate disabled costs in the existing compiler stage clocks."""
import gzip
from pathlib import Path
from statistics import median
import sys
from integrated import Trial
from samples import N, WARM, numbers, require
from specialization import load, replay

STAGES = ("resolve", "gather", "packet", "partition", "sort", "batch", "instance",
          "allocate", "copy", "emit", "compile", "validation", "replay")
Stages = dict[tuple[Trial, int], dict[str, float]]


def stages(path: Path) -> Stages:
    rows = load(path)
    out: Stages = {}
    with gzip.open(path / "samples.log.gz", "rt") as source:
        for line in source:
            if not line.startswith("case=time-"):
                continue
            _, run, name = line.strip().split("-", 2)
            case, = [c for c, i in rows if i == int(run) and c.name() == name]
            key = case, int(run)
            require(key not in out, "duplicate stage series")
            require(next(source).startswith("timestamp_device="), "missing device")
            setup = numbers(next(source))
            require(setup["window_cpu"] == int(rows[key]["window_cpu"]), "window mismatch")
            frames = [numbers(next(source)) for _ in range(WARM + N)][WARM:]
            out[key] = {field: median(frame[field + "_ns"] for frame in frames) for field in STAGES}
            require(out[key]["compile"] == int(rows[key]["compile_ns_p50"]), "stage alignment")
            out[key]["host"] = float(rows[key]["host"])
    require(out.keys() == rows.keys(), "missing stage series")
    return out


if __name__ == "__main__":
    root = Path(sys.argv[1])
    before, after = root / "stages/before", root / "stages/after"
    trials = root / "stages.txt"
    require(replay(before, "graphs", trials) == replay(after, "graphs", trials), "different probes")
    a, b = stages(before), stages(after)
    print("case", *STAGES, "host (medians in ns or FPS, before/after)")
    for c, i in a:
        if i != 1:
            continue
        keys = [(c, r) for r in range(1, 5)]
        print(c.name(), *("/".join(f"{median(side[k][field] for k in keys):.1f}" for side in (a, b))
                          for field in (*STAGES, "host")))
        print("ratios", *(f"{median(b[k][field] / a[k][field] for k in keys):.3f}" for field in (*STAGES, "host")))
