"""Recompute 10.4 per-run distributions and per-case decisions, without Vulkan."""

from collections import Counter
import csv
import gzip
from io import StringIO
from pathlib import Path
from statistics import median
import sys
from typing import Iterator, Sequence

from check import fields
from costs import audit, cases, profile
from replay import Case

FRAMES = 1024
PAIRS = ("GD", "GG", "DD", "DG", "GD", "DD", "GG", "DG")
ORDER = "".join(PAIRS)
COLUMNS = "run frame request replay recorded submitted wait complete top generated prepared end".split()
Row = dict[str, str | int | float]


def decide(order: str, rates: Sequence[float]) -> tuple[list[float], list[float], str]:
    assert order == ORDER and len(rates) == len(order) and all(fps > 0 for fps in rates)
    matched, controls = [], []
    for i, pair in enumerate(PAIRS):
        a, b = rates[2*i:2*i+2]
        delta = 200 * (b - a) / (b + a)
        if pair[0] == pair[1]:
            controls.append(abs(delta))
        else:
            matched.append(delta if pair == "GD" else -delta)
    noise = max(controls)
    result = "gain" if min(matched) > noise else "loss" if max(matched) < -noise else "open"
    return matched, controls, result


def durations(data: Iterator[list[str]], run: int, elapsed: int, bits: int, period: float,
              generated: bool) -> dict[str, float]:
    # Host stamps are relative to the first request. The waiter retires
    # i after submitting i+1, before starting i+2, and drains in order.
    names = ("record", "replay", "submit", "wait", "latency", "generation", "preprocess", "execution", "gpu")
    samples: dict[str, list[float]] = {k: [] for k in names}
    last_submit = last_complete = prior_complete = last_wait = 0
    for i in range(FRAMES):
        row = next(data)
        assert len(row) == len(COLUMNS) and row[:2] == [str(run), str(i)]
        request, replay, recorded, submitted, wait, complete = map(int, row[2:8])
        assert max(last_submit, prior_complete) <= request <= replay <= recorded <= submitted <= wait <= complete
        assert request == 0 if i == 0 else request > 0
        if i:
            assert submitted <= last_wait and last_complete <= wait
        prior_complete, last_complete = last_complete, complete
        last_submit, last_wait = submitted, wait
        samples["record"].append(recorded - request)
        samples["replay"].append(recorded - replay)
        samples["submit"].append(submitted - recorded)
        samples["wait"].append(complete - wait)
        samples["latency"].append(complete - request)
        if i % 8 != (i // 8) % 2:
            assert row[8:] == [""] * 4
            continue
        ticks = list(map(int, row[8:]))
        gen, prep, draw = [((b - a) % (1 << bits)) * period for a, b in zip(ticks, ticks[1:])]
        total = gen + prep + draw
        assert 0 < total <= complete - request
        samples["generation"].append(gen)
        # G's two adjacent stamps are a marker cost, with no preprocessing.
        samples["preprocess"].append(prep if generated else 0)
        samples["execution"].append(draw if generated else prep + draw)
        samples["gpu"].append(total)
    assert last_complete == elapsed and len(samples["gpu"]) == 128
    result = {}
    for key, values in samples.items():
        values.sort()
        for p in (50, 95, 99):
            result[f"{key}{p}_us"] = values[(p * len(values) - 1) // 100] / 1000
    return result


def identity(icd: str, c: Case) -> Row:
    return dict(device=icd, scene=c.scene, view=c.view, counted=c.counted, state=c.state)


def summarize(icd: str, case: Case, runs: list[Row]) -> Row:
    matched, controls, result = decide("".join(str(r["path"]) for r in runs),
                                       [float(r["fps"]) for r in runs])
    summary = identity(icd, case)
    summary.update({f"delta{i+1}_pct": x for i, x in enumerate(matched)})
    summary.update({f"control{i+1}_pct": x for i, x in enumerate(controls)})
    summary.update(noise_pct=max(controls), result=result)
    for path in "GD":
        chosen = [r for i, r in enumerate(runs) if PAIRS[i//2] in ("GD", "DG") and r["path"] == path]
        assert len(chosen) == 4
        for key in ("fps", "cpu_us", "group_ns", "record50_us", "replay50_us", "submit50_us",
                    "wait50_us", "generation50_us", "preprocess50_us", "execution50_us", "gpu50_us",
                    "latency50_us", "latency95_us", "latency99_us", "allocated_B", "list_B", "scratch_B", "tokens_B"):
            summary[f"{path}_{key}"] = median(float(r[key]) for r in chosen)
    return summary


def reduce_device(root: Path, icd: str, summaries: list[Row], runs: list[Row]) -> None:
    scratch = audit(root, icd)
    lines = (root / f"{icd}-time.log").read_text().splitlines()
    bits, period = profile(lines, icd, True)
    assert lines[10] == (root / f"{icd}-audit.log").read_text().splitlines()[10]
    rows = iter(lines[11:-1])
    run = previous_end = 0
    with gzip.open(root / f"{icd}.csv.gz", "rt") as source:
        data = csv.reader(source)
        assert next(data) == COLUMNS
        for case in cases(icd):
            common = set()
            for path in ORDER:
                run += 1
                r = {k: int(v) for k, v in fields(next(rows)).items()}
                generated = path == "D"
                assert r["run"] == run and r["generated"] == int(generated)
                assert [r[k] for k in Case._fields[:4]] == list(case[:4])
                assert r["start"] > previous_end and r["cpu"] > 0 and r["elapsed"] > 0
                previous_end = r["start"] + r["elapsed"]
                groups = (1, 40, 20, 40)[case.state]
                assert r["groups"] == groups
                assert r["draws"] == (10000, 256, 512, 256)[case.state] // (1 if case.scene == 7 else 8)
                if generated:
                    assert r["tokens"] == groups * (16, 20, 48, 52)[case.state]
                    assert r["grouping"] == r["list"] == 0 and r["scratch"] == scratch[case]
                    assert r["scratchAlloc"] >= r["scratch"] and r["tokenAlloc"] >= r["tokens"]
                else:
                    assert r["tokens"] == r["tokenAlloc"] == r["scratch"] == r["scratchAlloc"] == 0
                    assert r["list"] == groups * 16
                common.add((r["type"], r["allocated"] - 2 * (r["scratchAlloc"] + r["tokenAlloc"])))
                stats = durations(data, run, r["elapsed"], bits, period, generated)
                summary = identity(icd, case)
                summary.update(run=run, path=path, pair=PAIRS[((run-1) % 16)//2],
                            fps=FRAMES * 1e9 / r["elapsed"], cpu_us=r["cpu"] / FRAMES / 1000,
                            group_ns=r["grouping"], allocated_B=r["allocated"], list_B=r["list"],
                            tokens_B=r["tokens"], scratch_B=r["scratch"])
                summary.update(stats)
                runs.append(summary)
            assert len(common) == 1
            summaries.append(summarize(icd, case, runs[-len(ORDER):]))
        assert next(rows, None) is None and next(data, None) is None
    print(f"{icd} {run} runs, {run * FRAMES} frames, {run * 128} stamped")


def table(path: Path, rows: list[Row]) -> None:
    out = StringIO()
    writer = csv.DictWriter(out, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    for row in rows:
        writer.writerow({k: round(v, 6) if isinstance(v, float) else v for k, v in row.items()})
    raw = out.getvalue().encode()
    if len(raw) >= 100 * 1024:
        path = path.with_suffix(".csv.gz")
        packed = gzip.compress(raw, mtime=0)
        assert gzip.decompress(packed) == raw
        raw = packed
    # Replaying retained evidence must never overwrite the originals.
    if path.exists():
        saved = path.read_bytes()
        assert (gzip.decompress(saved) == gzip.decompress(raw) if path.suffix == ".gz" else saved == raw)
    else:
        with path.open("xb") as dest:
            dest.write(raw)


def main(root: Path) -> None:
    summaries: list[Row] = []
    runs: list[Row] = []
    assert (root / "checks/validation.log").stat().st_size == 0
    status = (root / "checks/status.txt").read_text().splitlines()
    assert all(line.endswith(" 0") for line in status)
    for icd in ("nvidia", "radeon"):
        assert status.count(f"{icd}-time 0") == 1
        reduce_device(root, icd, summaries, runs)
    table(root / "runs.csv", runs)
    table(root / "cases.csv", summaries)
    print(dict(Counter(row["result"] for row in summaries)))


if __name__ == "__main__":
    if not __debug__:
        sys.exit("Run without -O to check assertions")
    main(Path(sys.argv[1]))
