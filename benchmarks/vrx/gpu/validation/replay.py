"""Recheck original timing windows, audit identities and paired sealed walks."""
import csv
import gzip
from pathlib import Path
from statistics import median
import sys

from disabled import comparisons
from integrated import report
from native import RESIDENT, RTX
from samples import WARM, require
import visibility
from run import (CURRENT, FACTORS, HOST, MIXED_CASES, UNIQUE_BUILDS, UNIQUE_CASES,
                 VIEW_BUILDS, binary, direct, owner_cases)

RUNS = ("controls", "ab-16", "ab-48", "ba-48", "ba-16")
WALKS = ("sealed_ns", "self_ns", "fragment_ns")
Frame = dict[str, int]
Window = dict[str, int | str | float]


def read(path: Path) -> bytes:
    return gzip.decompress(path.read_bytes())


def host(path: Path) -> dict[tuple[int, ...], dict[str, int]]:
    trials: dict[tuple[int, ...], dict[str, int]] = {}
    blocks = iter(read(path).decode().split("case=")[1:])
    shapes = [(1, 1, 0, 0), (10000, 1, 0, 0), (10000, 2001, 3, 0)]
    shapes.extend((10000, 10000, shape, alt) for shape in range(4) for alt in (0, 1))
    for r in range(1, 5):
        for page in (0, 1):
            for offset in range(0, 64, 16):
                for name, variant in (HOST if r % 2 else HOST[::-1]):
                    label, *lines = next(blocks).splitlines()
                    require(label == f"{r},{page},{offset},{name},{variant}", label)
                    rows = iter(csv.DictReader(lines))
                    for logical in (0, 1):
                        for shape in shapes:
                            times = []
                            for j in range(31):
                                x = {k: int(v) for k, v in next(rows).items()}
                                require((x["records"], x["inputs"], x["shape"], x["alternate"]) == shape and
                                        (x["logical"], x["workers"], x["sample"]) == (logical, 1, j)
                                        and x["ns"] > 0, label)
                                times.append(x["ns"])
                            key = (offset, page, r, logical, *shape)
                            trials.setdefault(key, {})[name if variant == "full" else variant] = int(median(times))
                    require(next(rows, None) is None, label)
    require(next(blocks, None) is None, "extra host cases")
    return trials


class Audit:
    def __init__(self) -> None:
        self.hashes: dict[tuple[str, int], tuple[int, ...]] = {}
        self.images: dict[tuple[int, int], list[str]] = {}
        self.lengths: dict[tuple[int, ...], int] = {}
        self.streams: dict[tuple[int, ...], int] = {}
        self.image = ""
        self.frames = 0

    def grid_probe(self, lines: list[str], scene: int, n: int, mode: int, name: str) -> None:
        images = [line for line in lines if line.startswith("image=")]
        require(bool(images) and self.images.setdefault((scene, n), images) == images, "grid images changed")
        # Older T2 opcodes and the logical-ID push have different encodings.
        logical = int(mode == RESIDENT and name in FACTORS[2:])
        for line in lines:
            if "digest=" not in line:
                continue
            f = {k: int(v) for k, v in (pair.split("=") for pair in line.split())}
            key = scene, n, mode, f["frame"]
            require(self.lengths.setdefault(key, f["t2_B"]) == f["t2_B"], "grid T2 size changed")
            encoding = (*key, int(name == UNIQUE_BUILDS[0]), logical)
            require(self.streams.setdefault(encoding, f["digest"]) == f["digest"], "grid T2 changed")

    def walk(self, sample: Frame, offset: int, name: str, kind: str, frame: int, audit: bool,
             inputs: int, draws: int, size: int, submit: int, first: int, replay: int) -> None:
        factor = FACTORS.index(name) if name in FACTORS and kind.startswith("owners") else None
        owners = 2 if kind == "views" or factor is not None else 1
        logical = int(kind == "views") if factor is None else factor >> 1
        changes = inputs if factor is not None and factor & 1 else owners
        require((sample["entry"], sample["inputs"], sample["owners"], sample["tables_count"],
                 sample["logical"], sample["table_bytes"]) ==
                (offset, inputs, owners, draws, logical, size), f"work changed {kind}")
        require(all(0 <= sample[k] < 4096 for k in ("records_mod", "selections_mod")), "placement")
        require(min(sample["sealed_ns"], sample["self_ns"]) > 0 and
                (sample["fragment_ns"] > 0) == (binary(name) == CURRENT) and
                first + replay + sum(sample[k] for k in WALKS) <= submit, "walk timings")
        if audit:
            identity = tuple(sample[k] for k in ("words", "frozen", "frame_slot"))
            key = kind if factor is None else name
            require(sample["changes"] == changes and all(identity[:2]) and
                    self.hashes.setdefault((key, frame), identity) == identity, f"selections changed {kind}")
        else:
            require(not (sample["changes"] or sample["words"] or sample["frozen"]), "timed CRC")
        self.frames += 1


def timings(samples: list[Frame], warm: int) -> Window:
    return {k: int(median(s[k] for s in samples[warm:warm + 101])) for k in WALKS} if samples else {}


def grid(base: Path, group: str, name: str, offset: int, audit: Audit) -> list[Window]:
    tests = UNIQUE_CASES if group == "unique" else MIXED_CASES
    if name in FACTORS:
        cases = owner_cases(group[:2])
    else:
        cases = comparisons(False) if group == "load" else direct(tests, 4 if not offset and group == "unique" else 2)
    folder = base / group / name
    raw = read(folder / "samples.log.gz")
    summary = report("scale", raw, iter(cases))
    require(summary == (folder / "summary.csv").read_bytes(), "grid summary changed")
    rows = iter(csv.DictReader(summary.decode().splitlines()))
    result: list[Window] = []
    for (phase, r, trial), block in zip(cases, raw.decode().split("case=")[1:], strict=True):
        lines = block.splitlines()
        require(lines[1] == RTX, "device")
        if not r:
            audit.grid_probe(lines, trial.scene, trial.inputs, trial.mode, name)
        samples = visibility.numbers(lines, "sealed_ns")
        require(len(samples) == ((207 if r else 4) if offset else 0), "grid probes")
        kind = f"{group}-{trial.mode}"
        if name in FACTORS:
            kind = f"owners-{trial.scene}" if trial.mode == RESIDENT else f"strict-{trial.scene}"
        inputs = 2001 if group == "mixed" and trial.mode == RESIDENT else 10000
        for i, f in enumerate(samples):
            audit.walk(f, offset, name, kind, i, not r, inputs, trial.draws(i + 1), 160000,
                       f["submit_ns"], f["validation_ns"], f["replay_ns"])
            require(f["t1_B"] == 80 * inputs, "wrong input population")
        if r:
            row = next(rows)
            require(row["placement"] == "matched", "unmatched transfer")
            run = group if name in FACTORS or group == "load" else base.name
            result.append(dict(run=run, kind=kind, n=trial.inputs, api=trial.api, name=name,
                               busy=trial.busy, counter=phase, repeat=r, validate=int(row["validation_ns_p50"]),
                               compile=int(row["compile_ns_p50"]), replay=int(row["replay_ns_p50"]),
                               gpu=int(row["gpu_ns_p50"]), cpu=int(row["window_cpu"]) // 101,
                               wall=int(row["wall_ns_p50"]), tick=row["tick_ns_p50"],
                               latency99=int(row["latency_ns_p99"]), **timings(samples, WARM)))
    return result


def views(base: Path, name: str, offset: int, audit: Audit, logs: dict[str, bytes]) -> list[Window]:
    result: list[Window] = []
    for api in (0, 1):
        for r, counter in [(0, "audit")] + [(i, s) for i in (1, 2) for s in ("views", "light")]:
            raw = logs.pop(f"{name}-{counter}-{api}-{r}")
            lines = raw.decode().splitlines()
            frames = visibility.numbers(lines, "step")
            samples = visibility.numbers(lines, "sealed_ns")
            require(len(frames) == (208 if r else 12) and len(samples) == (len(frames) if offset else 0),
                    "view probes")
            for i, s in enumerate(samples):
                f = frames[i]
                audit.walk(s, offset, name, "views", i, not r, 2, 2, f["tables"],
                           f["submit"], f["validate"], f["replay"])
                require((f["t1"], f["t2"]) == (160, 416), "view plan")
            if not r:
                digest, = [line for line in lines if line.startswith("images=")]
                audit.image = audit.image or digest
                require(digest == audit.image, "view images")
                continue
            require([line for line in lines if line.startswith("timestamp_device=")] == [RTX], "view device")
            data = f"case=0,{api},1,{r}\n".encode() + raw
            summary = visibility.summary(data, counter == "light", [(0, api, 1, r)])
            row, = csv.DictReader(summary.decode().splitlines())
            steady = frames[visibility.WARM:visibility.WARM + 101]
            sizes = {f"view_{n}": int(median(f["validate"] for f in steady if f["tables"] == 16 * n))
                     for n in (8704, 9729, 12000, 14192)}
            result.append(dict(run=base.name, kind="views", n=10000, api=6 * api, name=name, busy=0,
                               counter="time" if counter == "views" else counter, repeat=r,
                               validate=int(row["validate"]), compile=int(row["compile"]), replay=int(row["replay"]),
                               gpu=int(row["gpu_ns"]), cpu=int(row["cpu"]), wall=int(row["wall"]), tick="NA",
                               latency99=int(row["latency99"]), **timings(samples, visibility.WARM), **sizes))
    return result


def replay(root: Path) -> list[Window]:
    windows = []
    audit = Audit()
    for name in (CURRENT, "self"):
        windows.extend(grid(root, "load", name, 0, audit))
    for run in RUNS:
        offset = 0 if run == "controls" else int(run[-2:])
        extra = ["self"] if offset else []
        for name in UNIQUE_BUILDS + extra:
            windows.extend(grid(root / run, "unique", name, offset, audit))
        for name in [CURRENT] + extra:
            windows.extend(grid(root / run, "mixed", name, offset, audit))
        logs = {}
        for block in read(root / run / "views/samples.log.gz").split(b"case=")[1:]:
            label, body = block.split(b"\n", 1)
            require(label.decode() not in logs, "duplicate view case")
            logs[label.decode()] = body
        for name in VIEW_BUILDS + extra:
            windows.extend(views(root / run, name, offset, audit, logs))
        require(not logs, "extra view cases")
        if offset:
            for name in FACTORS:
                windows.extend(grid(root / "owners", run, name, offset, audit))
    print(len(windows), "windows,", audit.frames, "paired mappings,", audit.image, file=sys.stderr)
    return windows


if __name__ == "__main__":
    root = Path(sys.argv[1])
    if sys.argv[2:] == ["--host"]:
        trials = host(root / "host/host.log.gz")
        print(len(trials), "host cases", file=sys.stderr)
        table = csv.writer(sys.stdout, lineterminator="\n")
        columns = [name if variant == "full" else variant for name, variant in HOST]
        table.writerow(["offset", "page", "repeat", "logical", "records", "inputs", "shape", "alternate", *columns])
        for key, values in sorted(trials.items()):
            table.writerow([*key, *(values[name] for name in columns)])
    else:
        require(not sys.argv[2:], "expected data directory and optional --host")
        windows = replay(root)
        writer = csv.DictWriter(sys.stdout, list(dict.fromkeys(k for row in windows for k in row)), lineterminator="\n")
        writer.writeheader()
        writer.writerows(windows)
