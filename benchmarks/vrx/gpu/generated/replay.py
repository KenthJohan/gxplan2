"""Reconstruct the paired or single-path 10.2 workloads from the scene."""

from collections import Counter
from functools import cache
from itertools import groupby, product
import lzma
from pathlib import Path
from struct import pack
import sys
from typing import Literal, NamedTuple, Protocol

from check import fields

N = 10_000
WORK = ((3, 0), (5, 0), (7, 0), (7, 1))
SUPPORT = Path(__file__).resolve().parents[4] / "docs/data/vrx-10/support"


class Readback(Protocol):
    def read(self, size: int, /) -> bytes: ...


class Case(NamedTuple):
    scene: int
    view: int
    counted: int
    state: int
    diagnostic: int
    swap: int


def matrix(selection: bool) -> set[Case]:
    cases = set()
    for (scene, counted), view, state, diagnostic in product(
            WORK, range(2), range(4) if selection else (0, 2), range(2)):
        swaps = [0]
        if diagnostic and state & 1:
            swaps.append(1)
        if diagnostic and state & 2:
            swaps.extend([2, 3])
        for swap in swaps:
            cases.add(Case(scene, view, counted, state, diagnostic, swap))
    return cases


class Reference(NamedTuple):
    ids: list[int]
    mask: bytes
    raw: bytes
    records: bytes
    slots: list[bytes]


@cache
def reference(scene: int, view: int, counted: int) -> Reference:
    # Invert the mixed permutation on the tangent-inclusive view interval.
    # No planes, block scan, token or device count supplies a visible ID.
    start = (24, 8728)[view]
    interval = range(start, start + 1248)
    ids = sorted(8 * (x % 1250) + x // 1250 for x in interval) if scene == 3 else list(interval)
    visible = set(ids)
    base = (1, 1_000_000)[view]
    records = b"".join(pack("<4I", i * 64, base, rank, 0) for rank, i in enumerate(ids))
    width, meshes = (1, N) if scene == 7 else (8, 125)
    slots: list[bytes] = []
    rows = bytearray()
    blocks = bytearray()
    rank = 0
    for block in range(0, N, 128):
        occupied = local = 0
        for first in range(block, min(block + 128, N), width):
            before = local
            for i in range(first, first + width):
                local += i in visible
                emit = i == first + width - 1 and (not counted or local > before)
                occupied += emit
                rows.extend(pack("<4I", local if i in visible else 0,
                                 occupied if emit else 0, before, local - before))
            size = local - before
            mesh = (first // width) % meshes
            slots.append(pack("<5I", 3, size, mesh * 3, 0, rank) if size else bytes(20))
            rank += size
        blocks.extend(pack("<2I", local, occupied))
    assert rank == 1248
    mask = pack("<4I", 0, base, width, meshes) + blocks + rows
    commands = [slot for slot in slots if slot != bytes(20)]
    assert len(commands) == {3: 1248, 5: 156, 7: 1248}[scene]
    if not counted:
        commands = slots
    raw = pack("<2I", len(commands), rank) + b"".join(commands).ljust(20 * len(slots), b"\0")
    return Reference(ids, mask, raw, records, slots)


def tag(state: int, i: int) -> int:
    # Bits for pipeline, vertex and index. These are source object IDs,
    # independent of visibility rank, token order and pipeline handles.
    return (state & 1 if i & 256 else 0) | (6 if state & 2 and i & 512 else 0)


def image(c: Case, ids: list[int]) -> tuple[bytes, bytes, int]:
    cpu = bytearray(b"\x00\x00\xff\xff" * 65536)
    other = cpu.copy()
    changes = [0, 0]
    boundary = 9216 if c.view else 256 if c.swap == 1 else 512
    radius = 256 if c.state & 1 else 512
    for rank, i in enumerate(ids):
        row, x = divmod(i, 256)
        pos = 4 * (256 * (255 - 128 * c.view - row) + x)
        if c.diagnostic:
            rgba = pack("<HBB", i, tag(c.state, i), 255)
        else:
            mesh = i if c.scene == 7 else (i // 8) % 125
            seq = (1, 1_000_000)[c.view] + rank + 13 * mesh
            rgba = bytes([255, 1 + (seq * 17 + i) % 254, 0, 255])
        cpu[pos:pos+4] = rgba
        other[pos:pos+4] = rgba
        if c.swap and boundary - radius <= i < boundary + radius:
            changes[int(i >= boundary)] += 1
            other[pos + 2] ^= 1 << (c.swap - 1)
    assert bool(c.swap) == all(changes)
    return bytes(cpu), bytes(other), sum(changes)


def expect(data: Readback, label: str, expected: bytes | bytearray) -> None:
    actual = data.read(len(expected))
    if actual != expected:
        first = next((i for i, pair in enumerate(zip(actual, expected)) if pair[0] != pair[1]), len(actual))
        raise AssertionError(f"{label} mismatch at byte {first}")


def verify(c: Case, row: dict[str, int], data: Readback,
           arm: Literal["pair", "grouped", "generated"] = "pair") -> None:
    ref = reference(c.scene, c.view, c.counted)
    cpu, generated, changed = image(c, ref.ids)
    assert row["records"] == len(ref.ids)
    if arm == "pair":
        assert row["changed"] == changed
    else:
        assert c.swap == 0
    # Rebuild maximal contiguous intervals by comparing each adjacent
    # source batch. Empty batches remain in the declared ordered domain.
    width = N // len(ref.slots)
    runs = [list(group) for _, group in groupby(range(len(ref.slots)), lambda j: tag(c.state, j * width))]
    counts: list[int] = []
    grouped = bytearray()
    selected = [tag(c.state, run[0] * width) for run in runs]
    mesh_count = 125 if c.scene != 7 else N
    vb, ib = mesh_count * 24, mesh_count * 6
    assert row["args"] > 0 and row["args"] % 4 == 0
    assert row["vb"] > 0 and row["vb"] % 4 == 0 and row["ib"] > 0 and row["ib"] % 2 == 0
    assert bool(row["counter"]) == bool(c.counted) and row["counter"] % 4 == 0
    for j, run in enumerate(runs):
        bank = selected[j] >> 2
        call = pack("<4Q2I", row["args"] + 20 * run[0], row["counter"] + 4 * j if c.counted else 0,
                    row["vb"] + bank * vb, row["ib"] + bank * ib, selected[j] & 1, len(run))
        if arm != "generated":
            expect(data, f"CPU group {j}", call)
    expect(data, "ranks and block totals", ref.mask)
    expect(data, "counts and commands", ref.raw)
    expect(data, "overflow", bytes(8))
    expect(data, "records", ref.records)

    if c.swap:
        boundary = 9216 if c.view else 256 if c.swap == 1 else 512
        right = next(k for k, run in enumerate(runs) if run[0] * width == boundary)
        bit = 1 << (c.swap - 1)
        assert (selected[right-1] ^ selected[right]) & bit
        selected[right-1] ^= bit
        selected[right] ^= bit
    stream = bytearray()
    for run, code in zip(runs, selected):
        if c.counted:
            live = [ref.slots[j] for j in run if ref.slots[j] != bytes(20)]
            grouped.extend(b"".join(live).ljust(20 * len(run), b"\0"))
            counts.append(len(live))
        else:
            counts.append(len(run))
        if c.state & 1:
            stream.extend(pack("<I", code & 1))
        if c.state & 2:
            stream.extend(pack("<QII", row["vb"] + vb * ((code >> 1) & 1), vb, 8))
            stream.extend(pack("<QII", row["ib"] + ib * ((code >> 2) & 1), ib, 0))
        stream.extend(pack("<QII", row["args"] + 20 * run[0], 20, counts[-1]))
    assert row["commands"] == sum(counts)
    assert row["groups"] == len(runs) and row["draws"] == max(map(len, runs))
    assert row["groups"] * row["draws"] < 2**24
    assert row["stride"] * len(runs) == len(stream)
    if arm == "grouped":
        assert all(row[k] == 0 for k in ("scratch", "bytes", "types", "alignment", "address"))
    else:
        assert row["scratch"] == row["bytes"] > 0 and row["types"] > 0
        assert row["alignment"] > 0 and row["address"] > 0 and row["address"] % row["alignment"] == 0
    if c.counted and len(runs) > 1:
        expect(data, "per-group counts", pack(f"<{len(runs)}I", *counts))
        expect(data, "grouped commands", grouped)
    if arm != "grouped":
        expect(data, "generated stream", stream)
    if arm != "generated":
        expect(data, "CPU-grouped image", cpu)
    if arm != "grouped":
        expect(data, "generated image", generated)


def replay(root: Path, driver: str) -> None:
    lines = (root / f"{driver}.log").read_text().splitlines()
    profile = (SUPPORT / f"{driver}.log").read_text().splitlines()
    assert lines[:10] == profile[:10] and lines[-1] == "validationErrors=0"
    selection = driver == "nvidia"
    assert lines[10] == f"graphicsSet={int(selection)} uniformBase=4 dynamicStride=8"
    pending = matrix(selection)
    totals: Counter[int] = Counter()
    changes: list[int] = []
    with lzma.open(root / f"{driver}.bin.xz", "rb") as data:
        for line in lines[11:-1]:
            row = {k: int(v, 0) for k, v in fields(line).items()}
            case = Case(*(row[key] for key in Case._fields))
            assert case in pending, case
            pending.remove(case)
            verify(case, row, data)
            totals[case.swap] += 1
            if case.swap:
                changes.append(row["changed"])
        assert not pending and not data.read(1)
    print(f"{driver} verified {totals[0]} clean pairs, pipeline/vertex/index swaps "
          f"{totals[1]}/{totals[2]}/{totals[3]}, {min(changes)}..{max(changes)} changed pixels")


if __name__ == "__main__":
    if not __debug__:
        sys.exit("Run without -O to check assertions")
    for icd in ("nvidia", "radeon"):
        replay(Path(sys.argv[1]), icd)
