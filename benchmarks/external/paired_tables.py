"""Pair two or more external --controls builds, reversing order on even rounds."""
import gzip
from pathlib import Path
import sys
import tempfile
from integrated import Trial, NATIVE, collect, report, save
from native import MATCHED, UNIQUE, VRX
from samples import require

Case = tuple[str, int, Trial]


def cases(indirect: bool) -> list[Case]:
    if indirect:
        # Direct-only controls for the additional packet and replay choices.
        tests = [Trial(UNIQUE, 10000, api, variant=variant)
                 for api in (VRX, NATIVE) for variant in ("slices", "fresh")]
        tests += [Trial(UNIQUE, 50000, api, MATCHED, workers=1, busy=1) for api in (VRX, NATIVE)]
    else:
        tests = [Trial(scene, 10000, api) for api in (VRX, NATIVE) for scene in (0, 1)]
    probes = dict.fromkeys(c for t in tests for c in (Trial(t.scene, t.inputs, VRX, MATCHED), t._replace(busy=0)))
    result = [('probe', 0, c) for c in probes]
    for i in range(1, 5):
        phases = ('light', 'time') if indirect and i % 2 == 0 else ('time', 'light')
        result.extend((phase, i, t) for t in tests for phase in phases)
    return result


def measure(out: Path, dest: Path, builds: list[str], trials: list[Case]) -> None:
    samples = {name: bytearray() for name in builds}
    dest.mkdir()
    with tempfile.TemporaryDirectory() as tmp:
        for phase, repeat, trial in trials:
            print(phase, repeat, trial.name(), flush=True)
            control: list[bytes] = []
            for name in builds if repeat % 2 else builds[::-1]:
                data = collect(out/name, Path(tmp), phase, trial)
                identity = [line for line in data.splitlines() if line.startswith((b"timestamp_device=", b"image="))]
                control = control or identity
                require(identity == control, "device or image changed")
                samples[name] += f"case={phase}-{repeat}-{trial.name()}\n".encode() + data
    for name in builds:
        root = dest/name
        root.mkdir()
        data = bytes(samples[name])
        save(root/'samples.log.gz', data)
        (root/'summary.csv').write_bytes(report('scale', data, iter(trials)))


if __name__ == "__main__":
    indirect = sys.argv[1] == "--indirect"
    args = sys.argv[2:] if indirect else sys.argv[1:]
    if len(args) == 1:
        log = Path(args[0]) / 'samples.log.gz'
        sys.stdout.buffer.write(report('scale', gzip.decompress(log.read_bytes()), iter(cases(indirect))))
    else:
        require(len(args) >= 4, "PARENT DEST BUILD1 BUILD2 ...")
        measure(Path(args[0]).resolve(), Path(args[1]), args[2:], cases(indirect))
