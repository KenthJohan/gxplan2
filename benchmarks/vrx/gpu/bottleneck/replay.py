"""Check the complete raw matrix and recompute the decision without a GPU."""
import csv
import gzip
import io
from itertools import product
from pathlib import Path
from statistics import median
import sys
from typing import Iterator

Case = tuple[int, int, int, int]
Trial = tuple[int, int, int, int, int, int]
CASES = [(api, height, readers, post)
         for height, readers, post, api in product((1440, 2160), (2, 6), (0, 1), (0, 1))]
CASES += [(api, 360, 2, 1) for api in (0, 1)]
WARM, SAMPLES, PERIOD = 22, 132, 11


def trials(audit: bool) -> Iterator[Trial]:
    for half in range(1 if audit else 2):
        for case in CASES[::1 if half == 0 else -1]:
            for pair in ((0,) if audit else (1 + 2*half, 2 + 2*half)):
                first = int(pair in (2, 3))
                for cost in (first, 1-first):
                    yield (*case, cost, pair)


def label(trial: Trial) -> str:
    return ",".join(map(str, trial))


def check(ok: bool, message: str) -> None:
    if not ok:
        raise ValueError(message)


Row = dict[str, int]
Stats = dict[str, float]
METRICS = ("gpu", "interval", "interval_mean", "host")
PHASES = ("prepare", "begin", "wait", "record", "compile", "hash", "submit")
KEYS = ("api", "height", "readers", "post", "cost", "pair")


def numbers(line: str) -> Row:
    pairs = line.split()
    row = {k: int(v) for k, v in (pair.split("=") for pair in pairs)}
    check(len(row) == len(pairs) and all(v >= 0 for v in row.values()), line)
    return row


def groups(dest: Path, audit: bool, expected_device: str = "") -> Iterator[tuple[Trial, list[Row]]]:
    name = "audit" if audit else "time"
    with gzip.open(dest / (name + ".log.gz"), "rt") as source:
        start, *parts = source.read().split("trial=")
    check(start == "", "unexpected preamble")
    adapter = expected_device
    for trial, part in zip(trials(audit), parts, strict=True):
        tag, *lines = part.splitlines()
        check(tag == label(trial), tag)
        if not audit:
            check(lines[0].startswith("timestamp_device="), "missing timestamp device")
            device = lines.pop(0).removeprefix("timestamp_device=")
            adapter = adapter or device
            check(bool(device) and device == adapter and "=" not in device, tag)
        header = numbers(lines.pop(0))
        check(header.pop("setup") > 0 and header.pop("audit") == int(audit) and
              header == dict(zip(KEYS[:5], trial[:5], strict=True)), tag)
        yield trial, [numbers(line) for line in lines]


def verify_audits(dest: Path) -> dict[Case, list[Row]]:
    results: dict[Case, list[Row]] = {}
    pixels: dict[tuple[int, int, int], dict[str, int]] = {}
    for trial, rows in groups(dest, True):
        api, height, readers, post, _, _ = trial
        case = (api, height, readers, post)
        check(len(rows) == 3*PERIOD and results.setdefault(case, rows) == rows, label(trial))
        check(results[0, height, readers, post] == rows, "backends differ")
        for i, row in enumerate(rows):
            step = i % PERIOD
            check(row["step"] == step and row["slot"] == i % 3, label(trial))
            check(len(row) == 14 + 3*(6//readers), "audit width")
            for p in range(6//readers):
                check(row[f"count{p}"] == (4608 if readers == 2 else 7040), "visibility changed")
                check(row[f"mask{p}"] != 0 and row[f"records{p}"] != 0, "missing prefix")
            steady = {k: v for k, v in row.items() if k not in ("slot", "commands")}
            check(steady == {k: rows[step][k] for k in steady}, "slot-dependent data")
            views = {k: v for k, v in steady.items() if k.startswith("image")}
            check(len(set(views.values())) == 6 and
                  pixels.setdefault((height, post, step), views) == views, "reader images differ")
        for field in ("input", "maps", "table", "terrain", "lit", *(f"image{i}" for i in range(6))):
            check(len({row[field] for row in rows}) == PERIOD, f"static {field}")
    for height in (1440, 2160):
        for step in range(PERIOD):
            check(pixels[height, 0, step] != pixels[height, 1, step], "invisible filter")
    return results


def window(trial: Trial, rows: list[Row], audit: list[Row], controls: dict[Case, list[Row]],
           hierarchical: bool = False) -> Stats:
    api, height, readers, post, _, _ = trial
    case = (api, height, readers, post)
    name = label(trial)
    n = WARM+SAMPLES
    check(len(rows) == 1+2*n, f"missing samples {name}")
    total, frames, device = rows[0], rows[1:n+1], rows[n+1:]
    producers = 6//readers
    dispatch = 3+post+(2+hierarchical)*producers
    transferred = 32768+112*producers
    commands = []
    for i, (host, gpu) in enumerate(zip(frames, device, strict=True)):
        check((host["frame"], host["step"], host["slot"], gpu["gpu_frame"]) ==
              (i, i % PERIOD, i % 3, i+1), f"misaligned {name} frame {i}")
        check(host["input"] == audit[i % PERIOD]["input"] and
              (i >= len(audit) or host["commands"] == audit[i]["commands"]), f"unaudited {name}")
        check(host["wall"] == sum(host[k] for k in PHASES) and
              (host["wait"] > 0) == (i >= 3) and
              min(host[k] for k in ("prepare", "record", "compile", "submit")) > 0, "host clocks")
        check(host["draws"] == gpu["indirect_calls"] == gpu["native_draws"] == gpu["passes"] == 6 and
              gpu["native_instances"] == 0 and host["dispatch"] == gpu["dispatches"] == dispatch and
              host["live"] == 6+dispatch and host["requests"] == 1+producers and
              host["copies"] == gpu["regions"] == 1 and host["bytes"] == gpu["bytes"] == transferred and
              host["t1"] == 720 and host["t2"] > 0 and host["peak"] >= transferred and
              host["retained"] == min(i+1, 3)*height*(height*16//9)*9, f"work changed {name}")
        check(0 < gpu["generation_ns"] <= gpu["pre_ns"] and gpu["render_ns"] > 0 and
              abs(gpu["pre_ns"]+gpu["render_ns"]-gpu["gpu_ns"]) <= 1 and
              (i == 0 or gpu["end_interval_ns"] > 0), "device clocks")
        commands.append({k: host[k] for k in ("input", "commands", "t2", "peak")})
    check(controls.setdefault(case, commands) == commands, f"changed commands {name}")
    steady = frames[WARM:]
    check(total["drain"] > 0 and total["cpu"] > 0 and
          sum(f["wall"] for f in steady)+total["drain"] <= total["elapsed"], "window boundary")
    stats: Stats = dict(zip(KEYS, trial, strict=True))
    stats.update(host=total["elapsed"]/SAMPLES, cpu=total["cpu"]/SAMPLES, drain=total["drain"],
                 fps=SAMPLES*1e9/total["elapsed"], t2=steady[0]["t2"], peak=steady[0]["peak"])
    for k in PHASES:
        stats[k] = median(f[k] for f in steady)
    stamps = device[WARM:]
    for key in ("pre_ns", "render_ns", "gpu_ns"):
        stats[key[:-3]] = median(row[key] for row in stamps)
    intervals = sorted(row["end_interval_ns"] for row in stamps)
    stats.update(interval=median(intervals), interval_mean=sum(intervals)/SAMPLES,
                 interval95=intervals[(95*SAMPLES-1)//100], interval99=intervals[(99*SAMPLES-1)//100])
    return stats


def evaluate(case: Case, windows: list[Stats]) -> Stats:
    result: Stats = dict(zip(KEYS[:4], case, strict=True))
    matched = sorted(windows, key=lambda w: (w["pair"], w["cost"]))
    a, b = matched[::2], matched[1::2]
    check([(w["pair"], w["cost"]) for w in matched] == list(product(range(1, 5), (0, 1))),
          "incomplete pairs")
    responses = []
    for key in METRICS:
        x, y = [w[key] for w in a], [w[key] for w in b]
        spread = max(max(x)-min(x), max(y)-min(y))
        delta = min(v-u for u, v in zip(x, y, strict=True))
        result[key+"_a"] = median(x)
        result[key+"_b"] = median(y)
        result[key+"_range"] = spread
        result[key+"_min_delta"] = delta
        responses.append(delta > spread)
    result["gpu_bound"] = int(all(responses))
    result["cpu_bound"] = int(responses[0] and not any(responses[1:]) and
                              all(w["prepare"] > max(0.75*w["host"], w["gpu"]) for w in windows))
    return result


def table(rows: list[Stats]) -> bytes:
    stream = io.StringIO()
    writer = csv.DictWriter(stream, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    for row in rows:
        writer.writerow({k: round(v, 3) for k, v in row.items()})
    return stream.getvalue().encode()


def analyze(dest: Path) -> tuple[bytes, bytes, bool]:
    audits = verify_audits(dest)
    controls: dict[Case, list[Row]] = {}
    windows = []
    by_case: dict[Case, list[Stats]] = {case: [] for case in CASES}
    for trial, samples in groups(dest, False):
        case = trial[:4]
        stats = window(trial, samples, audits[case], controls)
        windows.append(stats)
        by_case[case].append(stats)
    decisions = [evaluate(case, rows) for case, rows in by_case.items()]
    passed = all(d["cpu_bound" if d["height"] == 360 else "gpu_bound"] for d in decisions)
    return table(windows), table(decisions), passed


if __name__ == "__main__":
    path = Path(sys.argv[1])
    summary, verdict, ok = analyze(path)
    for filename, data in (("windows.csv", summary), ("decision.csv", verdict)):
        output = path/filename
        if output.exists():
            check(output.read_bytes() == data, f"stale {filename}")
        else:
            output.write_bytes(data)
    print(verdict.decode(), end="")
    check(ok, "not all cases passed")
