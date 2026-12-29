"""Pair two or more external --controls builds, reversing order on even rounds."""
import gzip
from pathlib import Path
import sys
import tempfile
from integrated import Trial, VRX, NATIVE, MATCHED, collect, report, save

tests = [Trial(scene, 10000, api) for api in (VRX, NATIVE) for scene in (0, 1)]
probes = dict.fromkeys(c for t in tests for c in (Trial(t.scene, t.inputs, VRX, MATCHED), t))
cases = [('probe', 0, c) for c in probes]
cases += [(phase, i, t) for i in range(1, 5) for t in tests for phase in ('time', 'light')]


def measure(out: Path, dest: Path, builds: list[str]) -> None:
    samples = {name: bytearray() for name in builds}
    dest.mkdir()
    with tempfile.TemporaryDirectory() as tmp:
        for phase, repeat, trial in cases:
            for name in builds if repeat % 2 else builds[::-1]:
                data = collect(out/name, Path(tmp), phase, trial)
                samples[name] += f"case={phase}-{repeat}-{trial.name()}\n".encode() + data
    for name in builds:
        root = dest/name
        root.mkdir()
        data = bytes(samples[name])
        save(root/'samples.log.gz', data)
        (root/'summary.csv').write_bytes(report('scale', data, iter(cases)))


if __name__ == "__main__":
    if len(sys.argv) == 2:
        log = Path(sys.argv[1]) / 'samples.log.gz'
        sys.stdout.buffer.write(report('scale', gzip.decompress(log.read_bytes()), iter(cases)))
    else:
        measure(Path(sys.argv[1]).resolve(), Path(sys.argv[2]), sys.argv[3:])
