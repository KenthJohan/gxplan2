"""Fresh processes only. Use taskset -c 4 for host and 4-7 for submissions."""
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from integrated import MIXED, NATIVE, Trial, collect, report, save
from native import AUTOMATIC, MATCHED, RESIDENT, UNIQUE, VRX
from samples import require

CURRENT = "9af4e82"
SELECTED = "678ff78"
UNIQUE_BUILDS = ["537d503", SELECTED, CURRENT]
VIEW_BUILDS = ["d729bb7", SELECTED, CURRENT]
UNIQUE_CASES = [Trial(UNIQUE, 10000, a) for a in (VRX, NATIVE)]
MIXED_CASES = [Trial(MIXED, 10000, a, m) for a in (VRX, NATIVE) for m in (RESIDENT, AUTOMATIC)]
OWNER_CASES = [Trial(s, 10000, a) for a in (VRX, NATIVE) for s in (0, MIXED, UNIQUE)]
FACTORS = ["blocks", "alternate", "ids", "alternate-ids"]
HOST = [("537d503", "full"), ("d729bb7", "full"), (SELECTED, "full"),
        (CURRENT, "full"), (CURRENT, "candidate"), ("self", "full")]


def binary(name: str) -> str:
    return CURRENT if name == "self" or name in FACTORS else name


def direct(tests: list[Trial], repeats: int) -> list[tuple[str, int, Trial]]:
    probes = dict.fromkeys([Trial(t.scene, t.inputs, VRX, MATCHED) for t in tests] + tests)
    cases = [('probe', 0, t) for t in probes]
    for r in range(1, repeats + 1):
        for t in (tests if r % 2 else tests[::-1]):
            for phase in (('time', 'light') if r % 2 else ('light', 'time')):
                cases.append((phase, r, t))
    return cases


def owner_cases(order: str) -> list[tuple[str, int, Trial]]:
    return [case for case in direct(OWNER_CASES, 2) if case[1] in (0, 1 if order == "ab" else 2)]


def grid(root: Path, dest: Path, builds: list[str], cases: list[tuple[str, int, Trial]]) -> None:
    samples = {name: bytearray() for name in builds}
    dest.mkdir()
    with tempfile.TemporaryDirectory() as work:
        for phase, repeat, trial in cases:
            print(dest, phase, repeat, trial.name(), flush=True)
            if repeat:
                os.environ.pop("VRX_WALK_AUDIT", None)
            else:
                os.environ["VRX_WALK_AUDIT"] = "1"
            reference: list[bytes] = []
            for name in builds if repeat % 2 else builds[::-1]:
                if name in FACTORS:
                    os.environ["VRX_WALK_CASE"] = str(FACTORS.index(name))
                data = collect(root / binary(name), Path(work), phase, trial)
                identity = [s for s in data.splitlines() if s.startswith((b"timestamp_device=", b"image="))]
                reference = reference or identity
                require(identity == reference, "device or image changed")
                samples[name] += f"case={phase}-{repeat}-{trial.name()}\n".encode() + data
    for name in builds:
        folder = dest / name
        folder.mkdir()
        data = bytes(samples[name])
        save(folder / "samples.log.gz", data)
        (folder / "summary.csv").write_bytes(report("scale", data, iter(cases)))


def save_views(dest: Path, logs: dict[str, bytes]) -> None:
    data = b"".join(f"case={key}\n".encode() + logs[key] for key in sorted(logs))
    save(dest / "samples.log.gz", data)


def views(root: Path, dest: Path, builds: list[str], repeats: int) -> None:
    dest.mkdir()
    reference = b""
    logs = {}
    with tempfile.TemporaryDirectory() as work:
        image = Path(work) / 'images'
        for r in range(repeats + 1):
            for api in ((0, 1) if r % 2 else (1, 0)):
                for phase in (['audit'] if not r else (['views', 'light'] if r % 2 else ['light', 'views'])):
                    for name in (builds if r % 2 else builds[::-1]):
                        print(dest, name, r, api, phase, flush=True)
                        build = root / (binary(name) + '-' + ('views' if not r else phase))
                        args = [str(build / 'visibility'), str(api), '1', '0']
                        env = os.environ.copy()
                        if not r:
                            args.append(str(image))
                            env.update(VK_LAYER_VALIDATE_SYNC="1", VRX_WALK_AUDIT="1")
                        else:
                            env.update(VK_ADD_LAYER_PATH=str(build), VK_INSTANCE_LAYERS='VK_LAYER_VRX_timing')
                        log = subprocess.check_output(args, stderr=subprocess.STDOUT, env=env)
                        require(not any(t in log for t in (b'VUID-', b'Validation Error', b'SYNC-HAZARD',
                                                           b'ERROR / SPEC')), log.decode())
                        if not r:
                            pixels = image.read_bytes()
                            reference = reference or pixels
                            require(len(pixels) == 12 * 256 * 256 * 4 and reference == pixels, "view images")
                            log += f"images={hashlib.sha256(pixels).hexdigest()}\n".encode()
                        logs[f"{name}-{phase}-{api}-{r}"] = log
    save_views(dest, logs)


def host(root: Path, dest: Path) -> None:
    data = bytearray()
    for r in range(1, 5):
        for page in (0, 1):
            env = os.environ.copy()
            env.pop("VRX_PROBE_PAGES", None)
            if page:
                env["VRX_PROBE_PAGES"] = "1"
            for offset in range(0, 64, 16):
                directory = root / ("ab" if r <= 2 else "ba") / str(offset)
                for name, variant in (HOST if r % 2 else HOST[::-1]):
                    print(r, page, offset, name, variant, flush=True)
                    data += f"case={r},{page},{offset},{name},{variant}\n".encode()
                    data += subprocess.check_output([directory / binary(name) / variant, "--validation"], env=env)
    save(dest / "host.log.gz", data)


def placed(root: Path, dest: Path, order: str, offset: int) -> None:
    # Change the position of the self control as well as reversing each pair.
    def arms(names: list[str]) -> list[str]:
        return names + ["self"] if order == "ab" else ["self"] + names

    root = root / order / str(offset)
    grid(root, dest / 'unique', arms(UNIQUE_BUILDS), direct(UNIQUE_CASES, 2))
    views(root, dest / 'views', arms(VIEW_BUILDS), 2)
    grid(root, dest / 'mixed', arms([CURRENT]), direct(MIXED_CASES, 2))


if __name__ == '__main__':
    mode = sys.argv[1]
    root, dest = (Path(s).resolve() for s in sys.argv[2:4])
    dest.mkdir()
    if mode == "controls":
        grid(root, dest / 'unique', UNIQUE_BUILDS, direct(UNIQUE_CASES, 4))
        views(root, dest / 'views', VIEW_BUILDS, 2)
        grid(root, dest / 'mixed', [CURRENT], direct(MIXED_CASES, 2))
    elif mode == "host":
        host(root, dest)
    elif mode == "owners":
        for order, offset in (("ab", "16"), ("ab", "48"), ("ba", "48"), ("ba", "16")):
            grid(root / order / offset, dest / f"{order}-{offset}", FACTORS, owner_cases(order))
    else:
        require(mode in ("ab", "ba") and sys.argv[4] in ("16", "48"), "expected order and offset")
        placed(root, dest, mode, int(sys.argv[4]))
