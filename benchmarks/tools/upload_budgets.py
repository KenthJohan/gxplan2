"""Check 8.4 demand and slot histories independently of timings."""
import csv
from itertools import product
from pathlib import Path
import sys

from vrx_percentiles import open_samples, percentiles
from vrx_upload_samples import METRICS, summarize

MIB = 1 << 20
POLICIES = ("shared", "fixed", "adaptive")


def workers(folder: Path) -> None:
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["build", "offset", "layout", "order", "policy", "workers", "bytes", "samples",
                     *(f"{m}_{p}" for m in METRICS for p in ("median", "p95", "p99"))])
    with (folder / "positions.csv").open() as source:
        positions = list(csv.DictReader(source))
    builds = list(product(("previous", "current", "known"), range(0, 64, 16)))
    if [(r["build"], int(r["offset"])) for r in positions] != builds:
        raise ValueError("incomplete builds")
    for (arm, offset), pos in zip(builds, positions):
        for name in ("single", "block"):
            if int(pos[name], 16) != int(positions[0][name], 16) + offset:
                raise ValueError(f"{name} moved")
        for layout, order in product(("shared", "mirrored"), (1, 2)):
            path = folder / f"{arm}-{offset}-{layout}-{order}.csv.gz"
            for group in summarize(path, 512 if layout == "mirrored" else 0):
                writer.writerow([arm, offset, layout, order, *group[1:]])


def quotas(folder: Path) -> None:
    times = ("plan_ns", "allocate_ns", "compile_ns", "latency_ns")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["device", "api", "order", "policy", "samples", "rejections", "suffix_failures",
                     "mean_unused_B", "mean_regions", "mean_transfer_B",
                     *(f"{m}_{p}" for m in times for p in ("median", "p95", "p99"))])
    for device, api, order in product(("nvidia", "radeon"), ("sdl", "vulkan"), ("forward", "reverse")):
        path = folder / device / f"{api}-{order}.csv.gz"
        with open_samples(path) as source:
            rows = list(csv.DictReader(source))
        if len(rows) != 3 * 520:
            raise ValueError(f"incomplete {path}")
        slot = 0
        for i, policy in enumerate(POLICIES if order == "forward" else POLICIES[::-1]):
            group = rows[i * 520:(i + 1) * 520]
            for k, row in enumerate(group):
                phase, choice = k % 5, k // 5 % 4
                tables = max(0, 2 - choice)
                records = tables * (1 + k * 37 % 64) * 16
                payload = (3*MIB-4096, 5*MIB//2, 5*MIB//2, 5*MIB//2-4096, 3*MIB//2)[phase]
                rejected = int(policy == "fixed" and phase in (1, 2, 3))
                failed = int(policy == "fixed" and phase == 4 and tables > 0)
                entry = payload if choice < 3 else 0
                copies = 192 if policy == "shared" or rejected or failed else 3
                expected = dict(frame=k, manifest=phase, choice=choice, slot=slot, rejected=rejected,
                                failed=failed, unused_B=3*MIB-payload-records, producer_B=payload,
                                entry_B=entry, records_B=records, regions=copies if entry else 0,
                                transfer_B=entry+records)
                if row["policy"] != policy or any(int(row[key]) != v for key, v in expected.items()):
                    raise ValueError(f"{path} expected {policy} {expected}, got {row}")
                if not 0 <= int(row["allocate_ns"]) <= int(row["compile_ns"]) <= int(row["latency_ns"]):
                    raise ValueError(f"invalid window {row}")
                if choice < 3:
                    slot = (slot+1) % 3
            timed = group[20:]
            totals = [sum(int(r[key]) for r in timed)
                      for key in ("rejected", "failed", "unused_B", "regions", "transfer_B")]
            writer.writerow([device, api, order, policy, len(timed), *totals[:2],
                             *(v / len(timed) for v in totals[2:]),
                             *(v for key in times for v in percentiles([int(r[key]) for r in timed]))])


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] not in ("workers", "quotas"):
        sys.exit("Usage: upload_budgets.py {workers|quotas} DIR")
    (workers if sys.argv[1] == "workers" else quotas)(Path(sys.argv[2]))
