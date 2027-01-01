"""Run or replay the single fresh Vulkan input at the two rotated placements."""
import argparse
import csv
import gzip
import io
import os
from pathlib import Path
from statistics import median
from tempfile import TemporaryDirectory
from typing import Iterator

from compact import Run, ordinary
from compact_layout import ROTATED, plan
from compact_summary import Series, compare, read
from integrated import Checks, NATIVE, Result, Trial, collect, save
from native import BINNED, MATCHED, ROCKS, RTX, VRX
from samples import N, TOTAL, numbers, require

BINS = Trial(ROCKS, 50000, NATIVE, BINNED, variant="fresh")
LAYOUTS = tuple(ROTATED)


def schedule() -> Iterator[tuple[str, Run]]:
    # One untimed strict reference supplies both full images for all four probes.
    yield "gate-rotated", Run("base", 0, "probe", Trial(ROCKS, 50000, VRX, MATCHED))
    cases = [run for run in ordinary("confirm") if run.trial == BINS]
    for repeat in range(5):
        for layout in LAYOUTS if repeat % 2 else LAYOUTS[::-1]:
            for run in cases:
                if run.repeat == repeat:
                    yield layout, run


def inspect(checks: Checks, run: Run, data: bytes) -> Result | None:
    row = checks.check(run.phase, run.repeat, run.trial, data)
    require(checks.device == RTX, "wrong timestamp device")
    if run.trial == BINS:
        frames = [numbers(s) for s in data.decode().splitlines() if s.startswith("instance_ns=")]
        require(len(frames) == (TOTAL if run.repeat else 4), "missing CPU frames")
        for frame in frames:
            require((frame["t1_B"], frame["t2_B"], frame["peak_B"]) == (80000, 68360, 4414288),
                    "14.2 packet, command or peak bytes changed")
        require(checks.bindings[BINS]["placement"] == "matched", "transfer placement changed")
    return row


def execute(out: Path, pair: Path | None) -> None:
    raw = out / "samples.log.gz"
    if pair:
        require(os.sched_getaffinity(0) == set(range(8)), "expected CPUs 0-7")
        for order in ("ab", "ba"):
            plan(pair / order, verify=True)
        for arm in ROTATED:
            for layout in LAYOUTS:
                exe = Path(arm) / layout / "compare"
                require((pair / "ab" / exe).read_bytes() == (pair / "ba" / exe).read_bytes(), "rebuild mismatch")
        out.mkdir()
    checks = Checks()
    # Seed image and stream checks from the historical untimed probe, never
    # pooling its observations with this series.
    old = Path("docs/data/vrx-14.2/confirm-rotated/ordinary.log.gz")
    probe = gzip.decompress(old.read_bytes()).split(f"case=base-0-probe--{BINS.name()}\n".encode())[1]
    inspect(checks, Run("base", 0, "probe", BINS), probe.split(b"case=")[0])
    rows = []
    partial = out / "partial.log"
    probes: set[tuple[str, str]] = set()
    with TemporaryDirectory() as work:
        blocks = iter([b""] if pair else gzip.decompress(raw.read_bytes()).split(b"case="))
        require(next(blocks) == b"", "unexpected sample header")
        for layout, run in schedule():
            order = "ab" if run.repeat <= 2 else "ba"
            arm = "choice" if run.arm in ("linked", "after") else "base"
            label = f"{layout}-{order}-{run.arm}-{run.repeat}-{run.phase}-{run.trial.name()}\n".encode()
            if run.repeat:
                require(len(probes) == 4, "incomplete preflight")
            if pair:
                print("case=" + label.decode().strip(), flush=True)
                build = (pair / order / arm / layout).resolve()
                data = collect(build, Path(work), run.phase, run.trial)
                # Retain each completed process even if a later check fails.
                with partial.open("ab") as progress:
                    progress.write(b"case=" + label + data)
            else:
                block = next(blocks, b"")
                require(block.startswith(label), f"out of order {label!r}")
                data = block[len(label):]
            row = inspect(checks, run, data)
            if not run.repeat and run.trial == BINS:
                probes.add((arm, layout))
            if row:
                elapsed = int(row["window_end"]) - int(row["window_start"])
                row.update(layout=layout, arm=run.arm, host_fps=f"{1e9 * N / elapsed:.3f}")
                rows.append(row)
        require(next(blocks, None) is None and len(rows) == 32, "unexpected sample count")
        if pair:
            save(raw, partial.read_bytes())
            partial.unlink()
    stream = io.StringIO()
    writer = csv.DictWriter(stream, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    summary = out / "summary.csv"
    if pair:
        summary.write_text(stream.getvalue())
    require(summary.read_text() == stream.getvalue(), "summary changed")
    print(checks.device, "strict reference, four matched probes, 32 timings")
    report(out)


def ratios(series: Series, x: str, y: str) -> list[float]:
    return [int(series[i, y]["compile_ns_p50"]) / int(series[i, x]["compile_ns_p50"]) for i in range(1, 5)]


def report(out: Path) -> None:
    groups = read(out, "layout")
    fields = ("compile_ns_p50 compile_ns_p95 compile_ns_p99 validation_ns_p50 host_fps fps "
              "gpu_ns_p50 latency_ns_p95 latency_ns_p99")
    fixed = "placement t1_B_p50 peak_B_p50 vk_pipeline vk_sets vk_vertex vk_index"
    recovered = True
    self_max = 1.0
    for (layout,), series in groups.items():
        print("At", layout, "offsets")
        for x, y in (("before", "after"), ("self1", "self2")):
            compare(series, x, y, fields, fixed)
            print("  compile ratios", *(f"{r:.5f}" for r in ratios(series, x, y)))
        ab = ratios(series, "before", "after")
        aa = ratios(series, "self1", "self2")
        within = min(aa) <= median(ab) <= max(aa)
        recovered &= within
        self_max = max(self_max, *aa)
        print("  median within self", within,
              "above paired self", sum(r > s for r, s in zip(ab, aa)))
    follows = True
    for arm in ("before", "after", "self1", "self2"):
        paired = {(i, layout): groups[layout,][i, arm] for i in range(1, 5) for layout in LAYOUTS}
        print("Fixed", arm)
        compare(paired, "base", "choice", "compile_ns_p50", fixed)
        changes = ratios(paired, "base", "choice")
        print("  compile ratios", *(f"{r:.5f}" for r in changes))
        if arm in ("before", "after"):
            first, second = median(changes[:2]), median(changes[2:])
            print(f"  by build order {first:.5f} {second:.5f}")
            follows &= min(first, second) > 1 and median(changes) > self_max
    print(f"Both within self: {recovered}. Loss follows placement: {follows}. Largest self ratio: {self_max:.5f}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    parser.add_argument("pair", type=Path, nargs="?")
    args = parser.parse_args()
    execute(args.out, args.pair)
