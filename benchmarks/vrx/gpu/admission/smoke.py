"""Check both original scan modes and the new traversal on the 360p control."""
import os
from pathlib import Path
import subprocess
import sys

from collect import ROOT, Run
from observations import verify, window
import replay as original
from metrics import DEVICE, archive, check


def probe(build: Path, dest: Path, name: str, args: tuple[int, ...], layer: bool) -> list[original.Row]:
    env = os.environ.copy()
    check(not env.get("VK_INSTANCE_LAYERS"), "unexpected forced layers")
    if layer:
        env.update(VK_ADD_LAYER_PATH=str(build), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
    result = subprocess.run([str(build/"probe"), *map(str, args)], env=env,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    archive(dest/(name+".log.gz"), result.stdout)
    result.check_returncode()
    lines = result.stdout.decode().splitlines()
    if layer:
        check(lines.pop(0) == "timestamp_device="+DEVICE, name)
    return [original.numbers(s) for s in lines[1:]]


def smoke(out: Path) -> None:
    build, dest = out/"build", out/"checks"
    for hierarchical in (0, 1):
        path = ROOT/"docs/data/vrx-9a/strategy/dynamic"/("hierarchy" if hierarchical else "preceding")
        audits = original.verify_audits(path)
        for api in (0, 1):
            case = api, 360, 2, 1
            trial = *case, 0, 1
            rows = probe(build, dest, f"legacy-{api}-{hierarchical}", (*case, 0, 0, hierarchical), True)
            baseline = next(block for key, block in original.groups(path, False) if key == trial)
            cache: dict[original.Case, list[original.Row]] = {}
            for block in (baseline, rows):
                original.window(trial, block, audits[case], cache, bool(hierarchical))
            print("Original scan inputs, T2 digests, work and bytes, 154 frames", api, hierarchical)
    commands = verify(out/"data")
    for api, layer in ((0, 1), (1, 0)):
        case = api, 360, 2, 1
        run = Run(case, 0, 1, layer)
        rows = probe(build, dest, f"pilot-{api}", (*case, 0, 0, 0, 0), bool(layer))
        result = window(run, rows, commands[case, 0])
        print("Profile", api, layer, len(result), "windows, checked all timed commands")


if __name__ == "__main__":
    smoke(Path(sys.argv[1]).resolve())
