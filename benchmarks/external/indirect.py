"""Match packed resident scenes, CPU arguments and native command counters."""
import csv
import gzip
import io
import itertools
from pathlib import Path
import re
import sys
import tempfile
from integrated import NATIVE, Trial, collect, save, percentiles
from native import MATCHED, VRX, VULKAN
from samples import N, TOTAL, WARM, numbers, pair_frames, require

SCENES = (0, 5, 1)
VRX_FIELDS = ("compile_ns", "emit_ns", "validation_ns", "replay_ns", "t1_B", "t2_B", "peak_B")
TRIALS = [Trial(scene, 10000, api, variant=v)
          for scene, api, v in itertools.product(SCENES, (VULKAN, VRX, NATIVE), ("single", "instanced", "indirect"))]


def cases(phase: str) -> list[tuple[int, Trial]]:
    if phase == "audit":
        refs = [Trial(scene, 10000, VRX, MATCHED) for scene in SCENES]
        return [(0, trial) for trial in refs + TRIALS]
    require(phase in ("time", "light"), "unknown phase")
    return [(repeat, t) for repeat, seq in enumerate((TRIALS, TRIALS[::-1]), 1) for t in seq]


def label(repeat: int, trial: Trial) -> str:
    return f"case={repeat}-{trial.name()}" if repeat else f"case={trial.name()}"


def summary(data: bytes, phase: str = "time") -> str:
    rows = []
    lines = iter(data.decode().splitlines())
    device = ""
    images: dict[tuple[int, int], str] = {}
    for repeat, t in cases(phase):
        name = label(repeat, t)
        require(next(lines, "") == name, name)
        adapter = next(lines)
        device = device or adapter
        require(device.startswith("timestamp_device=") and adapter == device, name)
        if not repeat:
            for k in (1, 4):
                image = next(lines)
                require(re.fullmatch(rf"image={k} crc=[0-9a-f]{{8}}", image) is not None and
                        images.setdefault((t.scene, k), image) == image, f"image mismatch {name}")
        setup = numbers(next(lines))
        frames = pair_frames(lines, name, TOTAL if repeat else 4)
        n = t.inputs if t.variant == "single" else t.draws(1)
        indirect = t.variant == "indirect"
        size = 80 * t.inputs + (t.geometry() if t.mode == MATCHED else 0) + 20 * n * indirect
        # The VRX generated index table starts on a 16-byte boundary.
        gap = indirect and t.api != VULKAN and (20 * n) % 16 != 0
        regions = 3 if t.mode == MATCHED else 1 + gap
        for f in frames:
            require(f["draws"] == n and f["passes"] == 1, f"draws {name}")
            require((f["regions"], f["bytes"]) == (regions, size), f"uploads {name}")
            require(f["record_ns"] > 0 and f["submit_ns"] > 0, f"CPU stages {name}")
            if t.api == VULKAN:
                require(all(f.get(key) == 0 for key in VRX_FIELDS), f"reference stages {name}")
            else:
                require(all(key in f and f[key] > 0 for key in VRX_FIELDS) and
                        f["emit_ns"] <= f["compile_ns"] and
                        f["validation_ns"] + f["replay_ns"] <= f["submit_ns"], f"VRX stages {name}")
            require(("argument_ns" in f) == indirect and
                    (not indirect or 0 < f["argument_ns"] <= f["pack_ns"]), f"generation {name}")
            if phase == "light":
                require(not {"native_draws", "native_instances", "indirect_calls"}.intersection(f), name)
            else:
                require(f["native_draws"] == n and f.get("indirect_calls", 0) == n * indirect and
                        f["native_instances"] == (0 if indirect else t.inputs), f"native counts {name}")
        if not repeat:
            continue
        require(0 < setup["window_start"] < setup["window_end"] and setup["window_cpu"] > 0, name)
        row: dict[str, int | str] = dict(scene=t.scene, api=t.api, strategy=t.variant, repeat=repeat,
                                        fps=str(round(N*1e9/(setup["window_end"]-setup["window_start"]), 2)),
                                        process_ns=setup["window_cpu"]//N, setup_ns=setup["setup_ns"],
                                        peak_vk=setup["vk_peak_B"], rss=setup["rss_B"])
        for field in ("draws", "indirect_calls", "bytes", "regions", "t1_B", "t2_B", "peak_B",
                      "argument_ns", "pack_ns", "record_ns", "compile_ns", "emit_ns",
                      "validation_ns", "replay_ns", "submit_ns", "wall_ns", "gpu_ns"):
            if field == "indirect_calls" and phase == "light":
                row[field] = "NA"
            elif field in ("argument_ns", "indirect_calls") and not indirect:
                row[field] = 0
            else:
                row[field] = sorted(f[field] for f in frames[WARM:WARM+N])[N//2]
        percentiles(row, "latency_ns", [f["latency_ns"] for f in frames[WARM+N:]])
        rows.append(row)
    require(next(lines, None) is None, "extra records")
    if phase == "audit":
        return ""
    stream = io.StringIO()
    writer = csv.DictWriter(stream, list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    return stream.getvalue()


def run(build: Path, dest: Path, phase: str) -> None:
    dest.mkdir()
    data = bytearray()
    with tempfile.TemporaryDirectory() as tmp:
        for repeat, t in cases(phase):
            name = label(repeat, t)
            print(name, flush=True)
            data += f"{name}\n".encode() + collect(build, Path(tmp), "validate" if not repeat else phase, t)
    raw = bytes(data)
    save(dest/("audit.log.gz" if phase == "audit" else "samples.log.gz"), raw)
    report = summary(raw, phase)
    if report:
        (dest/"summary.csv").write_text(report)


if __name__ == "__main__":
    if len(sys.argv) == 4:
        run(Path(sys.argv[2]).resolve(), Path(sys.argv[3]), sys.argv[1])
    else:
        phase = sys.argv[1] if len(sys.argv) == 3 else "time"
        print(summary(gzip.decompress(Path(sys.argv[-1]).read_bytes()), phase), end="")
