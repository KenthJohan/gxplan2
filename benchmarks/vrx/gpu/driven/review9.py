"""Independent review of milestone 9. Read raw logs only, with assertions enabled."""
from collections.abc import Callable, Iterator, Sequence
import csv
import gzip
import re
import sys
from pathlib import Path
from statistics import median

if not __debug__:
    sys.exit("Run the review with assertions enabled")
Key = tuple[int, ...]
Metrics = tuple[float, ...]
Series = dict[Key, Metrics]

root = Path(sys.argv[1])
review = Path(sys.argv[2]) if len(sys.argv) > 2 else root / "review"


def records(path: Path) -> Iterator[tuple[str, str]]:
    key = ""
    block: list[str] = []
    with gzip.open(path / "samples.log.gz", "rt") as log:
        for line in log:
            if line.startswith(("case=", "load=")):
                if key:
                    yield key, "".join(block)
                key, block = line[5:].strip(), []
            else:
                block.append(line)
    yield key, "".join(block)


def values(block: str, field: str) -> list[int]:
    return list(map(int, re.findall(r"\b" + field + r"=(\d+)", block)))


def stats(path: Path) -> Series:
    rows: Series = {}
    for key, block in records(path):
        k = tuple(map(int, key.split(",")))
        assert k not in rows
        api = k[int(path.name in ("runs", "runs-light", "compete") or path.parent.name == "paired94")]
        radv = "native-scan" in path.name
        assert ("RADV RAPHAEL" if radv else "NVIDIA GeForce RTX 5080") in block
        if path.name not in ("tables", "updates") and path.parent.name != "paired94":
            assert ("vendor=4098 device=5710 driver=109060100" if radv else
                    "vendor=4318 device=11266 driver=2601861248") in block
            assert f"multi=1 first=1 count={int(api != 0)}" in block
        if path.name == "runs" and k[0] in (5, 7) and k[2] in (4, 5, 6, 8):
            cap = 2500 if k[0] == 5 else 20000
            for field, expected in (("native_draws", cap), ("indirect_calls", cap if k[2] == 4 else 2),
                                    ("counted_calls", 2 if k[2] == 6 else 0)):
                assert values(block, field)[-208:] == [expected] * 208, (key, field)
        n = 31 if path.name == "updates" else 101
        assert values(block, "drained") == [0, 1]
        continuous, serial = values(block, "elapsed")
        assert min(continuous, serial) > 0
        wall = values(block, "wall")
        gpu = values(block, "gpu_ns")
        assert len(wall) == 2*n + (0 if path.name in ("tables", "updates") else 6)
        assert len(gpu) == 2*n + 6 + (0 if api else 2)
        assert values(block, "gpu_frame") == list(range(1, len(gpu)+1))
        tail = sorted(wall[-n:])
        rows[k] = (1e9*n/continuous, values(block, "cpu")[0]/n, median(gpu[-2*n:-n]),
                   *(tail[n*p//100] for p in (50, 95, 99)),
                   median(values(block, "validate")[-2*n:-n] or [0]))
    return rows


def ratios(title: str, pairs: Sequence[tuple[Metrics, Metrics]]) -> None:
    # Direct Vulkan has no VRX validation interval. Omit that column for mixed cohorts.
    width = min(len(y) - int(y[-1] == 0) for x, y in pairs)
    rows = [tuple(a/b for a, b in zip(x[:width], y[:width], strict=True)) for x, y in pairs]
    print(title, f"{sum(x[0] > 1 for x in rows)}/{len(rows)}",
          *(f"{median(col):.4f}" for col in zip(*rows, strict=True)))


def compare(data: Series, name: str, index: int, new: int, old: int, match: Callable[[Key], bool]) -> None:
    pairs = []
    for k, row in data.items():
        if k[index] == new and match(k):
            other = list(k)
            other[index] = old
            pairs.append((row, data[tuple(other)]))
    assert pairs
    ratios(name, pairs)


print("wins, FPS, CPU, GPU, P50, P95, P99, validation if present")
for base in [root, root / "confirm", review]:
    print("review" if base == review else base.name)
    for phase in (["light"] if base == review else ["light", "detail"]):
        print(phase)
        plans = stats(base / ("plans-" + phase))
        assert len(plans) == 60
        for scene in range(3):
            compare(plans, f"plan {scene}", 1, 3, 9, lambda k: k[2] == scene)
        if base == review:
            continue
        runs = stats(base / ("runs" if phase == "detail" else "runs-light"))
        assert len(runs) == 242
        compare(runs, "grouping", 2, 5, 4, lambda k: 3 <= k[0] <= 9)
        for scene, a, b in [(6, 5, 3), (5, 6, 5), (7, 6, 5), (7, 6, 8),
                            (10, 7, 3), (11, 7, 3), (12, 7, 3), (13, 7, 3)]:
            compare(runs, f"scene {scene} {a}/{b}", 2, a, b, lambda k: k[0] == scene and (scene != 6 or k[1] != 2))
        for name in ("scan", "native-scan"):
            scans = stats(base / (name + "-" + phase))
            for n in (1024, 131075, 262141):
                for single in (True, False):
                    compare(scans, f"{name} {n} single={single}", 11, 1, 0,
                            lambda k: k[3] == n and k[4] == 1024 and (k[1] == 3) == single)
    if base != review:
        load = stats(base / "compete")
        for scene in range(3):
            compare(load, f"busy {scene}", 2, 3, 9, lambda k: k[3] == scene and k[0] == 1)
        changes = stats(base / "updates")
        compare(changes, "pages", 1, 5, 0, lambda k: k[3:5] == (0, 10))
        tables = stats(base / "tables")
        for t in (1, 2):
            compare(tables, f"resident {t}", 1, t, 0, lambda k: k[2] == 100000)

for name, count in (("audit", 121), ("plans-audit", 30), ("scan-audit", 90),
                    ("density-audit", 187), ("native-scan-audit", 54)):
    hashes: dict[str, tuple[str, list[str]]] = {}
    for series in (root, root / "confirm", review):
        seen = set()
        for key, block in records(series / name):
            assert key not in seen
            seen.add(key)
            assert values(block, "step") == list(range(12))
            digest, = re.findall(r"^images=([0-9a-f]{64})$", block, re.M)
            audit = re.findall(r"^audit_step=.*$", block, re.M)
            assert hashes.setdefault(key, (digest, audit)) == (digest, audit)
            if name == "audit" and key in ("5,1,6,0", "7,1,6,0"):
                assert values(block, "nonempty") == [156 if key[0] == "5" else 1248] * 24
                assert values(block, "visible") == [1248] * 24
        assert len(hashes) == len(seen) == count
    print(name, count, "matched")

for mode in ("light", "counted"):
    before, after = [stats(root / "paired94" / (build + "-" + mode)) for build in ("previous", "selected")]
    keys = [k for k in before if k[0] == 0 and k[2] == 1]
    assert len(keys) == 4 and all(after[k][-1] > before[k][-1] for k in keys)
    print("populated validation ns", mode, [(before[k][-1], after[k][-1]) for k in keys])


def external(path: Path) -> Iterator[tuple[str, str]]:
    for key, block in records(path):
        if not key.startswith(("time-", "light-")):
            continue
        if "unsupported" in block:
            assert path.name == "scale" and "limit=65535" in block and key.split("-")[4] == "2"
            continue
        assert values(block, "frame") == list(range(1, 208))
        assert values(block, "gpu_frame") == list(range(1, 208))
        assert len(values(block, "latency_ns")) == 207
        yield key, block


for name, count in (("core", 142), ("graphs", 226), ("threads", 88), ("scale", 114)):
    windows = dict(external(root / name))
    assert len(windows) == count
    for key, previous in external(root.parent / "runs" / name):
        block = windows.pop(key)
        for field in ("draws", "t1_B", "t2_B"):
            assert values(previous, field) == values(block, field), (key, field)
    assert not windows
    print(name, count, "matched")


def traversal(path: Path) -> dict[str, Metrics]:
    result: dict[str, Metrics] = {}
    for key, block in external(path):
        if "-100000-" in key:
            elapsed = values(block, "window_end")[0] - values(block, "window_start")[0]
            clocks = sum(values(block, "end_interval_ns")[5:106])
            result[key] = (101e9 / elapsed, 101e9 / clocks, median(values(block, "compile_ns")[5:106]))
    assert len(result) == 16
    return result


for trial in ("stride-pairs", "stride-second"):
    old, new = [traversal(root / trial / build) for build in ("selected", "stride")]
    for device in ("0", "6"):
        ratios(trial + " host FPS, device FPS, compile " + device,
               [(new[k], old[k]) for k in old if k.split("-")[4] == device])

samples: dict[tuple[str, ...], list[int]] = {}
with gzip.open(root / "host/probe.csv.gz", "rt") as source:
    for line in source:
        filename, *inputs, ns = line.strip().split(",")
        match = re.fullmatch(r"host/(register|stack)-(\d+)-(\d)\.csv", filename)
        if match and inputs[:6] in (["10000", "1", "1", "1", "0", "0"],
                                   ["10000", "10000", "1", "1", "1", "1"]):
            samples.setdefault((*match.groups(), inputs[4]), []).append(int(ns))
for switches in ("0", "1"):
    for offset in ("0", "16", "32", "48"):
        paired = []
        for i in range(1, 7):
            reg, stack = [samples[(variant, offset, str(i), switches)] for variant in ("register", "stack")]
            assert len(reg) == len(stack) == 31
            paired.append(median(reg)/median(stack))
        print("register/stack", switches, offset, round(median(paired), 4), "slower", sum(r > 1 for r in paired))

print("disabled direct paths, host FPS, compile, validation, replay, P50, P99")


def direct(path: Path) -> dict[str, Metrics]:
    data: dict[str, Metrics] = {}
    for key, block in external(path):
        start, end = (values(block, k)[0] for k in ("window_start", "window_end"))
        times = sorted(values(block, "latency_ns")[106:])
        data[key] = (101e9 / (end-start),
                     *(median(values(block, k)[5:106]) for k in ("compile_ns", "validation_ns", "replay_ns")),
                     times[50], times[99])
    return data


for test, revision, suffix in (("repeated", "537d503", "1-10000-6-1-compare-slices-0-0-0"),
                               ("indirect-pairs", "56a0bcb", "1-50000-0-0-compare-slices-1-0-1"),
                               ("indirect-pairs", "56a0bcb", "1-50000-6-0-compare-slices-1-0-1")):
    current, old = [direct(root / test / label) for label in ("selected", revision)]
    pairs = [(current[k], old[k]) for k in current if k.endswith("-" + suffix)]
    assert len(pairs) == 8
    ratios(revision + " " + suffix, pairs)

isolated = {}
for key, block in records(root / "grid"):
    suite, mode, r = key.split(",")
    if r != "0":
        assert values(block, "step") == list(range(208))
        isolated[suite, mode, r] = (101e9/values(block, "elapsed")[0], median(values(block, "gpu")[6:107]))
for suite, mode in (("binding", "2"), ("meshlets", "3")):
    ratios(suite + " FPS, GPU", [(isolated[suite, mode, r], isolated[suite, "1", r]) for r in "1234"])

with gzip.open(root / "host/controls.csv.gz", "rt") as source:
    costs = {}
    for entry in csv.DictReader(source):
        if entry["scene"] != "interleaved":
            continue
        match = re.fullmatch(r"(host-first|host)/(base|d729bb7)-(\d)\.csv", entry["file"])
        if match and (match[1] == "host-first") == (match[3] == "1"):
            costs[entry["mode"], match[2], match[3]] = tuple(int(entry[field]) for field in ("cpu_ns", "record_ns"))
for mode in ("reference", "optimized"):
    ratios("interleaved CPU, recording " + mode,
           [(costs[mode, "base", i], costs[mode, "d729bb7", i]) for i in "123456"])
