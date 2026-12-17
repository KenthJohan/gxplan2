"""Regenerate the 6H sorted destination runs for 8B, in logical slots."""
from collections import Counter
from functools import cache
from itertools import groupby
import sys
from typing import Iterator


def ranges(step: int, rate: int, scattered: bool) -> Iterator[tuple[int, int]]:
    """Return (start, length). A step is one-based and includes warm-ups."""
    stride = 7919 if scattered else 1
    # Invert the permutation rather than scan for membership as in C.
    inverse = pow(stride, -1, 100000)
    slots = sorted((i - step * 137) * inverse % 100000 for i in range(rate * 1000))
    for _, group in groupby(enumerate(slots), key=lambda x: x[1] - x[0]):
        first = next(group)[1]
        yield first, 1 + sum(1 for _ in group)


@cache
def histogram(step: int, rate: int, scattered: bool) -> Counter[int]:
    return Counter(size for _, size in ranges(step, rate, scattered))


if __name__ == "__main__":
    step_arg, rate_arg, kind = sys.argv[1:]
    if kind not in ("scattered", "clustered"):
        raise ValueError(kind)
    print("first,count")
    for start, count in ranges(int(step_arg), int(rate_arg), kind == "scattered"):
        print(start, count, sep=",")
