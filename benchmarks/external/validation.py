"""Pair validation controls and diagnostic passes from a checked summary."""
import argparse
import csv
import gzip
import sys
from pathlib import Path
from statistics import median
from typing import Iterator

from integrated import VALIDATION_BUILDS
from samples import require


def pairs(summary: Path) -> Iterator[dict[str, str | int]]:
    with gzip.open(summary, "rt") as source:
        rows = list(csv.DictReader(source))
    indexed = {(r["api"], r["phase"], r["run"], r["binary"]): r for r in rows}
    require(len(indexed) == len(rows) == 160, "incomplete or duplicate comparison")
    for r in rows:
        phase = r["phase"]
        if phase not in ("time", "light"):
            continue
        api, run, binary = r["api"], r["run"], r["binary"]
        previous = VALIDATION_BUILDS[max(0, VALIDATION_BUILDS.index(binary) - 1)]
        base = indexed[api, phase, run, "6l"]
        prior = indexed[api, phase, run, previous]
        probe = indexed[api, "stages" if phase == "time" else "stages-light", run, binary]
        whole = int(r["validation_ns_p50"])
        full = int(probe["full_ns_p50"])
        yield dict(api=api, counter=phase, run=run, binary=binary, validation_ns=whole,
                   vs_6l_ns=whole - int(base["validation_ns_p50"]),
                   vs_prior_ns=whole - int(prior["validation_ns_p50"]),
                   replay_ns=r["replay_ns_p50"], decode_ns=probe["decode_ns_p50"],
                   repeat_ns=full, registry_delta_ns=full - int(probe["no_registry_ns_p50"]),
                   draw_delta_ns=full - int(probe["no_draw_ns_p50"]),
                   mask_delta_ns=full - int(probe["no_mask_ns_p50"]),
                   first_delta_ns=int(probe["validation_ns_p50"]) - whole,
                   probes_ns=probe["probes_ns_p50"],
                   wall_delta_ns=int(probe["wall_ns_p50"]) - int(r["wall_ns_p50"]))


def layout(summary: Path) -> Iterator[dict[str, str | int]]:
    """Compare the same four entry positions by backend and revision."""
    with gzip.open(summary, "rt") as source:
        rows = list(csv.DictReader(source))
    for api in ("vrx-sdl", "vrx-vulkan"):
        for b in VALIDATION_BUILDS:
            for offset in (0, 16, 32, 48):
                part = [r for r in rows if r["api"] == api and r["binary"] == f"{b}-{offset}"]
                require(len(part) == 4, "incomplete layout group")
                full = [int(r["full_ns_p50"]) for r in part]
                result: dict[str, str | int] = dict(api=api, binary=b, offset=offset,
                                                    repeat_ns=round(median(full)))
                for key in ("registry", "draw", "mask"):
                    result[key + "_delta_ns"] = round(median(
                        t - int(r[f"no_{key}_ns_p50"]) for t, r in zip(full, part)))
                yield result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("summary", type=Path)
    parser.add_argument("--layout", action="store_true")
    args = parser.parse_args()
    results = list(layout(args.summary) if args.layout else pairs(args.summary))
    writer = csv.DictWriter(sys.stdout, fieldnames=list(results[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(results)
