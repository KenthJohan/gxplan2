"""Independently predict traffic from the union of three 8B permutation windows."""
from functools import cache
import gzip
from pathlib import Path
import sys
from run import number

N = 100000


@cache
def layout(pattern: int, rate: int, step: int) -> dict[int, tuple[int, int]]:
    # At t, t-1, t-2 the starts in permutation space are 137 apart.
    length = min(N, rate * 1000 + 274) if rate else 0
    stride = 7919 if pattern else 1
    mask = bytearray(N)
    origin = -137 * step
    if length:
        # Sort the inverse permutation by writing into destination order.
        inverse = pow(stride, -1, N)
        for k in range(origin, origin + length):
            mask[k * inverse % N] = 1
    pages = {}
    for size in (1, 8, 64):
        flags = mask if size == 1 else bytearray(
            1 in mask[i:i+size] for i in range(0, N, size))
        records = min(len(flags)*size, N) - flags.count(0)*size
        if not flags[-1]:
            records += (-N) % size
        pages[size] = (records, flags.count(b"\x00\x01") + flags[0])
    return pages


def check(log: Path) -> None:
    seen: set[tuple[int, ...]] = set()
    for block in gzip.decompress(log.read_bytes()).decode().split("case=")[1:]:
        key, *lines = block.splitlines()
        case = tuple(map(int, key.split(",")))
        api, strategy, span, pattern, rate, repeat = case
        assert api in (0, 1) and pattern in (0, 1) and repeat in (1, 2)
        assert rate in (0, 1, 5, 10, 15, 20, 25, 50, 100) and span == N
        assert case not in seen and strategy in (0, 1, 3, 4, 5, 6)
        seen.add(case)
        frames = [number(line) for line in lines if line.startswith("frame=")]
        assert len(frames) == 62
        for step, frame in enumerate(frames, 7):
            pages = layout(pattern, rate, step)
            changed, exact = pages[1]
            assert frame["useful"] == changed * 64
            if pattern and rate == 10:
                # A circular run splits at slot zero once the last slot enters.
                assert exact == 7919 + (step * 137 >= 7919)
            if strategy in (0, 1):
                volume, regions = (8000000, 1) if not strategy else (14400000, 2)
            elif strategy == 6:
                volume, regions = N * 16 + changed * 68, 1 + bool(changed % 4)
            else:
                records, runs = pages[{3: 1, 4: 8, 5: 64}[strategy]]
                volume, regions = N * 16 + records * 128, runs + 1
            assert (frame["bytes"], frame["copies"]) == (volume, regions), (
                case, step, volume, regions, frame)
    assert len(seen) == 432
    print(len(seen) * 62, "timed frames match predicted edits, transfers and regions")


if __name__ == "__main__":
    check(Path(sys.argv[1]))
