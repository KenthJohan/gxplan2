"""Integrated direct-only controls with independent worker, residency and load axes."""
import gzip
from pathlib import Path
import sys
from integrated import Trial, NATIVE, report
from native import AUTOMATIC, MATCHED, RESIDENT, UNIQUE, VRX
from paired_tables import Case, measure


def comparisons(stride: bool) -> list[Case]:
    if stride:
        tests = [Trial(scene, n, api, AUTOMATIC if workers else RESIDENT, workers=workers)
                 for api in (VRX, NATIVE)
                 for scene, n, workers in ((0, 100000, 4), (0, 10000, 0), (UNIQUE, 10000, 0))]
    else:
        tests = [Trial(UNIQUE, n, api, mode, workers=1, busy=busy)
                 for api in (VRX, NATIVE) for busy in (0, 1)
                 for n, mode in ((10000, RESIDENT), (50000, RESIDENT), (50000, MATCHED))]
    reference = [Trial(t.scene, t.inputs, VRX, MATCHED) for t in tests]
    probes = dict.fromkeys(reference + [t._replace(busy=0) for t in tests])
    result = [('probe', 0, c) for c in probes]
    for i in range(1, 5 if stride else 3):
        phases = ('time', 'light') if i % 2 else ('light', 'time')
        result.extend((phase, i, t) for t in (tests if i % 2 else tests[::-1]) for phase in phases)
    return result


if __name__ == "__main__":
    experiment = sys.argv[1] == "--stride"
    args = sys.argv[2:] if experiment else sys.argv[1:]
    if len(args) == 1:
        data = gzip.decompress((Path(args[0])/'samples.log.gz').read_bytes())
        sys.stdout.buffer.write(report('scale', data, iter(comparisons(experiment))))
    else:
        parent, dest, control, candidate = args
        measure(Path(parent).resolve(), Path(dest), [control, candidate], comparisons(experiment))
