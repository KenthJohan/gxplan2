"""Compare verified 6L trials by scene, device, residency and run order."""
import argparse
import csv
import gzip
import io
from pathlib import Path
import sys
from typing import Iterator

from integrated import PLACEMENT_MATRIX, report
from samples import require

Row = dict[str, str]


def comparisons(root: Path) -> Iterator[dict[str, int | str]]:
    device = ""
    for group in PLACEMENT_MATRIX:
        raw = gzip.decompress((root / group / "samples.log.gz").read_bytes())
        rows = list(csv.DictReader(io.StringIO(report(group, raw).decode())))
        current = rows[0]["device"]
        device = device or current
        require(current == device, "different devices across placement groups")
        for scene in dict.fromkeys(r["scene"] for r in rows):
            for run in ("1", "2"):
                trials = {(r["api"], r["binary"], r["variant"], r["phase"]): r
                          for r in rows if r["scene"] == scene and r["run"] == run}

                def native(variant: str, phase: str = "time", binary: str = "compare") -> Row:
                    return trials["vrx-vulkan", binary, variant, phase]

                def gpu(r: Row) -> int:
                    return int(r["gpu_ns_p50"])

                regular = native("slices")
                local = native("bulk-local")
                direct = trials["vulkan", "compare", "local-slices", "time"]
                bgfx = trials["bgfx", "compare", "ordered-slices" if group == "fixed" else "slices", "time"]
                for key in ("inputs", "draws_p50", "regions", "bytes", "breakdown"):
                    require(local[key] == direct[key] == bgfx[key], f"unmatched work: {key}")
                result: dict[str, int | str] = dict(
                    device=device, scene=scene, mode="matched" if group == "dynamic" else "resident", run=run,
                    draws=local["draws_p50"], regions=local["regions"], bytes=local["bytes"],
                    local_gpu_ns=gpu(local), direct_gpu_ns=gpu(direct), bgfx_gpu_ns=gpu(bgfx),
                    gap_direct_ns=gpu(local) - gpu(direct), gap_bgfx_ns=gpu(local) - gpu(bgfx),
                    range_validation_ns=native("slices", binary="range")["validation_ns_p50"],
                    validation_ns=regular["validation_ns_p50"])
                for change in ("shader", "push", "broad"):
                    case = trials["vulkan", "compare", "local-slices-" + change, "time"]
                    result[change + "_delta_ns"] = gpu(case) - gpu(direct)
                for variant in ("slices", "matrix-local", "bulk-local", "matrix-direct", "bulk-direct"):
                    whole, split = native(variant), native(variant, "split")
                    prefix = variant.replace("-", "_") + "_"
                    result[prefix + "fps"] = whole["fps"]
                    result[prefix + "cpu_ns"] = round(int(whole["window_cpu"]) / int(whole["n"]))
                    result[prefix + "wall_ns"] = whole["wall_ns_p50"]
                    result[prefix + "latency_ns"] = whole["latency_ns_p50"]
                    result[prefix + "latency_p99_ns"] = whole["latency_ns_p99"]
                    result[prefix + "peak_vk_B"] = whole["vk_peak_B"]
                    result[prefix + "gpu_ns"] = gpu(whole)
                    result[prefix + "pre_ns"] = split["pre_ns_p50"]
                    result[prefix + "render_ns"] = split["render_ns_p50"]
                    result[prefix + "probe_delta_ns"] = gpu(split) - gpu(whole)
                yield result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("device", type=Path)
    data = list(comparisons(parser.parse_args().device))
    writer = csv.DictWriter(sys.stdout, fieldnames=list(data[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(data)
