"""Measure or recheck all raw 8C frames, including separate image replays."""
import csv
import gzip
import io
import os
from pathlib import Path
import subprocess
import sys
from typing import TypeAlias

Row: TypeAlias = dict[str, int]
POLICIES = ("full", "interval", "rotation", "priority", "cpu", "gpu", "both")
WARM, SAMPLES = 32, 512
COSTS = ("cpu", "gpu", "wall")


def fields(line: str) -> Row:
    return {k: int(v) for k, v in (pair.split("=") for pair in line.split())}


def collect(folder: Path, build: Path | None, backend: str, scenario: str,
            policy: str, repeat: int, inputs: list[int]) -> list[Row]:
    stage = "train" if scenario == "train" else "time" if repeat else "audit"
    name = f"{backend}-{scenario}-{policy}-{repeat}"
    path = folder / (name + ".log.gz")
    count = 48 + 64 * 12 if stage == "train" else WARM + SAMPLES
    params = " ".join(map(str, inputs))
    if build:
        print(name, flush=True)
        cmd = [str(build / "replay"), backend, stage, str(count),
               str(int(scenario == "burst")), str(min(3, POLICIES.index(policy)))]
        env = os.environ.copy()
        if stage == "audit":
            env["VK_LAYER_VALIDATE_SYNC"] = "1"
        else:
            env.update(VK_ADD_LAYER_PATH=str(build), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
        result = subprocess.run(cmd, text=True, input=params, env=env, capture_output=True)
        if result.returncode or any(s in result.stderr + result.stdout
                                    for s in ("Validation Error", "VUID-", "SYNC-HAZARD", "ERROR / SPEC")):
            raise RuntimeError(result.stderr[-4000:] + result.stdout[-2000:])
        raw = (params + "\n" + result.stdout).encode()
        with path.open("xb") as stream:
            stream.write(gzip.compress(raw, mtime=0))
        assert gzip.decompress(path.read_bytes()) == raw
    lines = gzip.decompress(path.read_bytes()).decode().splitlines()
    assert lines[0] == params
    frames = [fields(line) for line in lines if line.startswith("frame=")]
    gpu = [fields(line) for line in lines if line.startswith("gpu_frame=")]
    storage, = [fields(line) for line in lines if line.startswith("storage=")]
    assert len(frames) == count and storage["maps"] == 4 * 512 * 24
    setup = int(backend == "sdl")
    if stage != "audit":
        assert len(gpu) == count + setup
        if setup:
            assert gpu[0]["native_passes"] == 1 and not gpu[0]["regions"]
    pending = latest = due = 0
    for f, row in enumerate(frames, 1):
        fresh, overlay = row["refresh"], row["effect"]
        level = ((f-1)//4) % 3 if stage == "train" else (
            int((f-1) % 16 < 4) + int((f-1) % 16 < 10) if scenario == "burst" else 1)
        assert row["frame"] == f and row["level"] == level
        assert fresh in (0, 1) and overlay in (0, 1)
        assert row["superseded"] == pending
        if not pending:
            due = f + 2
        # Reconstruct the feasible subsets from the input trace and cost
        # table, independent of the C candidate's admission loop.
        if stage != "train":
            forced = not latest or f-latest > 2 or f == due
            assert forced == row["forced"]
            prices = inputs[level*6:level*6+6]

            def cost(mask: int) -> list[int]:
                return [prices[k] + (prices[k+2] if mask & 1 else 0)
                        + (prices[k+4] if mask & 2 else 0) for k in (0, 1)]

            def fits(mask: int) -> bool:
                return all(v <= budget for v, budget in zip(cost(mask), inputs[-2:]))

            chosen = fresh + 2*overlay
            assert cost(chosen) == [row["predicted_cpu"], row["predicted_gpu"]]
            assert row["over"] == int(not fits(chosen))
            row["mandatory_over"] = int(not fits(int(forced)))
            if policy not in ("full", "interval"):
                map_first = (f % 2 == 0 if policy == "rotation"
                             else due < f+2 or f % 63 == 0)
                options = (3, 1, 2, 0) if map_first else (3, 2, 1, 0)
                legal = [m for m in options if (not forced or m & 1) and fits(m)]
                assert chosen == (legal[0] if legal else int(forced))
        if fresh:
            latest = f
        pending = 1 - fresh
        assert row["deadline"] == due and row["pending"] == pending
        assert row["source"] == latest and latest and f-latest <= 2
        assert f < due or fresh
        assert row["draws"] == 2 * ((8, 48, 128)[level] + 1) + 48 * overlay
        assert row["transferred"] == row["useful"] == 48 + fresh * 24576
        assert row["copies"] == 2 + fresh and row["requested"] == 2 + 2 * fresh
        if stage == "train":
            assert (fresh, overlay) == (int(f % 4 < 2), int(f % 2 == 0))
        elif policy == "full":
            assert fresh and overlay
        elif policy == "interval":
            assert (fresh, overlay) == (f % 2, 1 - f % 2)
        if stage != "audit":
            stamp = gpu[f-1+setup]
            assert stamp["gpu_frame"] == f + setup and stamp["native_passes"] == row["passes"]
            assert stamp["regions"] == row["copies"] and stamp["bytes"] == row["transferred"]
            row["gpu"] = stamp["gpu_ns"]
        row["age"] = f - latest
        row["retained"] = sum(storage.values()) + row["transient"]
        row["late"] = int(f > due or (f == due and pending))
    return frames[48 if stage == "train" else WARM:]


def percentile(values: list[int], p: int) -> int:
    return sorted(values)[(len(values)*p + 99)//100 - 1]


def calibrate(rows: list[Row]) -> tuple[list[Row], Row]:
    estimates = []
    limit: Row = {}
    for level in range(3):
        work = [r for r in rows if r["level"] == level]
        samples = []
        for mask in range(4):
            group = [r for r in work if r["refresh"] + 2*r["effect"] == mask]
            assert len(group) == 64
            samples.append({k: percentile([r[k] for r in group], 50) for k in COSTS})
        if level == 1:
            limit = {k: max(samples[1][k], samples[2][k]) for k in COSTS}
        estimates.extend([samples[0], *({k: max(0, s[k]-samples[0][k]) for k in COSTS}
                                       for s in samples[1:3])])
    return estimates, limit


def parameters(policy: str, estimates: list[Row], limit: Row) -> list[int]:
    nominal = (1, 1, 1, 2, 1, 1, 3, 1, 1, 3)
    return [cost[k] if policy in (k, "both") else nominal[i]
            for i, cost in enumerate([*estimates, limit]) for k in ("cpu", "gpu")]


def summary(rows: list[Row], audit: list[Row], limit: Row) -> Row:
    for frame, check in zip(rows, audit, strict=True):
        assert all(frame[k] == check[k] for k in (
            "source", "effect", "refresh", "deadline", "pending", "draws", "transferred", "t1", "t2"))
        frame["error"] = check["error"]
        assert not (frame["refresh"] and frame["effect"]) or not frame["error"]
    result = {"n": len(rows), "start_pending": rows[0]["superseded"],
              "end_pending": rows[-1]["pending"], "required_views": 2*len(rows),
              "markers": len(rows), "skipped": sum(1-r["effect"] for r in rows)}
    for k in ("refresh", "effect", "superseded", "pending", "forced", "late", "over", "mandatory_over", "error"):
        result[k] = sum(r[k] for r in rows)
    assert result["refresh"] + result["superseded"] + result["end_pending"] == len(rows) + result["start_pending"]
    for k in ("age", "pending", "error", "retained", "peak"):
        result[k+"_max"] = max(r[k] for r in rows)
    for age in range(3):
        result[f"age{age}"] = sum(r["age"] == age for r in rows)
    for k in COSTS:
        result[k+"_limit"] = limit[k]
        result[k+"_miss"] = sum(r[k] > limit[k] for r in rows)
        result[k+"_total"] = sum(r[k] for r in rows)
    for k in (*COSTS, "scheduler", "record", "compile", "wait", "draws", "error", "age"):
        for p in (50, 95, 99):
            result[f"{k}_p{p}"] = percentile([r[k] for r in rows], p)
    return result


def run(folder: Path, build: Path | None) -> None:
    table = []
    for backend in ("sdl", "vulkan"):
        train = collect(folder, build, backend, "train", "priority", 1, [1]*20)
        costs, limits = calibrate(train)
        for scenario in ("burst", "sustained"):
            inputs = {p: parameters(p, costs, limits) for p in POLICIES}
            audit = {p: collect(folder, build, backend, scenario, p, 0, inputs[p]) for p in POLICIES}
            for repeat in range(1, 5):
                for policy in POLICIES[::1 if repeat % 2 else -1]:
                    rows = collect(folder, build, backend, scenario, policy, repeat, inputs[policy])
                    table.append(dict(backend=backend, scenario=scenario, policy=policy,
                                      repeat=repeat, **summary(rows, audit[policy], limits)))
    buf = io.StringIO()
    writer = csv.DictWriter(buf, fieldnames=list(table[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(table)
    output = folder / "summary.csv"
    raw = buf.getvalue().encode()
    assert len(raw) < 100 * 1024
    if build:
        output.write_bytes(raw)
    else:
        assert output.read_bytes() == raw
    print(f"Verified {len(table)} windows and {len(table)*SAMPLES} timed frames")


if __name__ == "__main__":
    run(Path(sys.argv[1]), Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else None)
