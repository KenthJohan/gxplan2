"""Fixed workloads for both backends. IDs refer to the driven probes."""
from typing import Iterator, NamedTuple

TABLES = {
    # Pattern, edit percentage, allowed policies.
    "static": (0, 0, ("repack", "copy", "resident")),
    "cluster10": (0, 10, ("repack", "copy", "exact", "page64")),
    "cluster50": (0, 50, ("repack", "page64")),
    "scattered10": (1, 10, ("repack", "page64")),
    "rewrite": (0, 100, ("repack", "page64")),
}
TABLE_IDS = dict(repack=0, copy=1, resident=2, exact=3, page64=5)
VIEWS = {
    # Scene, samples in each of the continuous and drained windows, strategies.
    "populated": (0, 257, ("plan", "single", "single-h")),
    "sparse": (1, 257, ("plan", "single", "single-h")),
    "known": (2, 257, ("plan", "single", "single-h")),
    "repeated": (6, 257, ("plan", "single", "fixed")),
    "mixed": (8, 257, ("plan", "individual", "fixed", "fixed-h", "padded", "counted")),
    "sparse-mixed": (5, 997, ("plan", "individual", "fixed", "fixed-h", "padded", "counted", "counted-h")),
    "sparse-unique": (7, 997, ("plan", "individual", "fixed", "fixed-h", "padded", "counted", "counted-h")),
}
VIEW_IDS = dict(plan=9, single=3, individual=4, fixed=5, counted=6, padded=8)
WARM = 6


class Case(NamedTuple):
    workload: str
    api: int
    arm: str
    pair: int

    @property
    def table(self) -> bool:
        return self.workload in TABLES

    @property
    def strategy(self) -> int:
        return (TABLE_IDS if self.table else VIEW_IDS)[self.arm.removesuffix("-h")]

    @property
    def hierarchy(self) -> int:
        return int(self.arm.endswith("-h"))

    @property
    def n(self) -> int:
        return 129 if self.table else VIEWS[self.workload][1]

    @property
    def label(self) -> str:
        return ",".join(map(str, self))


def arms(name: str, api: int) -> list[str]:
    options = TABLES[name][2] if name in TABLES else VIEWS[name][2]
    return [a for a in options if api or not a.startswith("counted")]


def trials(phase: str) -> Iterator[Case]:
    order = [(name, api) for name in (*TABLES, *VIEWS) for api in (0, 1)]
    for pair in (range(1, 5) if phase == "time" else [0]):
        for name, api in order[::(-1 if pair >= 3 else 1)]:
            for arm in arms(name, api)[::(-1 if pair in (2, 3) else 1)]:
                # The detailed 9.5 layer marks exactly four dispatches.
                if phase != "detail" or (name in VIEWS and not arm.endswith("-h")):
                    yield Case(name, api, arm, pair)
