"""Match integrated summaries to archived controls before comparing times."""

import csv
from pathlib import Path
import sys

from vrx_percentiles import open_samples


def rows(path: Path) -> list[dict[str, str]]:
    with open_samples(path if path.exists() else path.with_suffix(".csv.gz")) as stream:
        return list(csv.DictReader(stream))


def compare(old: Path, new: Path, output: Path, count: int) -> None:
    before, after = rows(old), rows(new)
    if len(before) != count or len(after) != count:
        raise ValueError(f"Incomplete series {new}")
    times = [k for k in before[0] if k.endswith(("_ns", "_fps", "_GB_s")) or k == "spikes_2x"]
    work = [k for k in before[0] if k not in times]
    with output.open("w") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow([*work, *(k + "_delta" for k in times)])
        for a, b in zip(before, after, strict=True):
            for k in work:
                if a[k] != b[k]:
                    raise ValueError(f"{new} changed {k} in {a}")
            writer.writerow([*(a[k] for k in work),
                             *("NA" if a[k] == b[k] == "NA" else round(float(b[k])-float(a[k]), 6)
                               for k in times)])


def standard(directory: Path) -> None:
    current = rows(directory / "base.csv")
    keys = ("scene", "workers", "mode", "input")
    fields = ("draws", "requests", "copies", "useful_B", "transfer_B", "peak_B", "t2_B",
              "record_ns", "compile_ns", "cpu_ns")
    with (directory / "standard.csv").open("w") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(["version", *keys, *fields])
        for version, path in (("1", Path("docs/vrx-baseline.csv")), ("5", Path("docs/vrx-milestone-5.csv")),
                              ("6G.6", directory / "base.csv")):
            for r in rows(path):
                key = tuple(r[k] for k in keys)
                if any(tuple(c[k] for k in keys) == key for c in current):
                    writer.writerow([version, *key, *(r.get(k, "NA") for k in fields)])


def demo(directory: Path) -> None:
    lines = (directory / "demo.out").read_text().splitlines()
    frames, stamps = [[dict(item.split("=") for item in line.split())
                       for line in lines if line.startswith(prefix)]
                      for prefix in ("frame=", "gpu_frame=")]
    reference, optimized, *frames = frames
    if (reference["draws"], optimized["draws"]) != ("3", "2"):
        raise ValueError("Unexpected demo verification pair")
    with (directory / "demo.csv").open("w") as stream:
        writer = csv.DictWriter(stream, [*frames[0], *stamps[0]], lineterminator="\n")
        writer.writeheader()
        for i, cpu, gpu in zip(range(1, 13), frames, stamps, strict=True):
            if cpu["frame"] != str(i) or gpu["gpu_frame"] != str(i):
                raise ValueError(f"Unpaired demo frame {i}")
            writer.writerow({**cpu, **gpu})


if __name__ == "__main__":
    root = Path(sys.argv[1])
    for baseline, suite, size in (("6g1/scaling", "gpu-scaling", 80),
                                  ("6g2/rtx", "gpu-staging", 420),
                                  ("6g2/control", "gpu-staging", 420),
                                  ("6g2/amd", "amd", 420)):
        compare(Path(f"docs/vrx-{baseline}/percentiles.csv"), root / suite / "percentiles.csv",
                root / (baseline.split("/")[1] + "-delta.csv"), size)
    standard(root)
    demo(root)
