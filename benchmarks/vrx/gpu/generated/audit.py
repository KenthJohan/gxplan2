"""Reconstruct the generated-only scene and verify the two-slot execution trace."""

from collections.abc import Iterator
from io import BytesIO
import lzma
from pathlib import Path
from struct import pack
import sys
from typing import NamedTuple

from check import fields
from replay import SUPPORT, expect

MAX = 2**32 - 1
FULL = (3, 3, 3, 3)


class Case(NamedTuple):
    sequences: int
    draws: tuple[int, int, int, int]
    epoch: int = 0
    reverse: bool = False


CASES = (
    Case(4, FULL), Case(4, FULL, 1),
    Case(0, FULL), Case(4, (0, 0, 0, 0), 1),
    Case(5, FULL), Case(4, (4, 4, 4, 4), 1),
    Case(2, FULL), Case(4, (0, 1, 2, 4), 1),
    Case(3, (1, 0, 3, 2), 1), Case(MAX, (MAX, 1, 0, 3)),
    Case(4, FULL, 2), Case(4, FULL, 3),
    Case(4, FULL, 2, True), Case(4, FULL, 3, True),
)
Row = dict[str, int]


def geometry(data: BytesIO) -> None:
    expect(data, "base", pack("<4I", 4, 0, 0, 0))
    for bank in range(2):
        for mesh in range(12):
            y = (2 * mesh + bank) / 32 - 1
            expect(data, "vertices", pack("<6f", -1, y, 3, y, -1, y + 4))
    for bank in range(2):
        cycle = (1, 2, 0) if bank else (0, 1, 2)
        for mesh in range(12):
            expect(data, "indices", pack("<3H", *(mesh * 3 + k for k in cycle)))


def logical(i: int, epoch: int) -> int:
    return 1 + (17 * i + 29 * epoch) % 251


def image(c: Case, select: int) -> bytes:
    # Decide each pixel's last writer from source instance order alone.
    # No ranks, arguments, tokens, generated counts or GPU image as inputs.
    pixels = bytearray(b"\x00\x00\xff\xff" * 1024)
    colors: dict[int, bytes] = {}
    order = (0, 2, 1, 3) if c.reverse else (0, 1, 2, 3)
    for i in range(24):
        group, local = divmod(i, 6)
        draw = local // 2
        if group >= c.sequences or draw >= c.draws[group]:
            continue
        mesh = (i // 2 + c.epoch) % 12
        vertex_bank = (group ^ c.epoch) & 1
        first = 3 * mesh + (((group >> 1) ^ c.epoch) & 1)
        pipeline = (group ^ (c.epoch >> 1)) & select
        alpha = (mesh << 4) | (vertex_bank << 3) | (draw << 1) | pipeline
        colors[i] = bytes([logical(i, c.epoch), i, first, alpha])
    for y in range(24):
        for x in range(y + 1):
            writers = [i for i in (x, y) if i in colors]
            if writers:
                last = max(writers, key=lambda i: (order.index(i // 6), i))
                pos = (32 * y + x) * 4
                pixels[pos:pos+4] = colors[last]
    return bytes(pixels)


def frame(data: BytesIO, plan: Row, slot: Row, c: Case) -> bytes:
    expect(data, "request", pack("<7I", c.sequences, *c.draws, c.reverse, c.epoch))
    counts = [min(n, 3) for n in c.draws]
    expect(data, "counts and overflow", pack("<10I", min(c.sequences, 4), c.sequences > 4,
                                             *counts, *(n > 3 for n in c.draws)))
    tokens = []
    for group, n in enumerate(counts):
        v = (0, 1, 0, 1)[group] ^ (c.epoch & 1)
        i = (0, 0, 1, 1)[group] ^ (c.epoch & 1)
        token = pack("<I", (group & 1) ^ (c.epoch >> 1)) if plan["select"] else b""
        token += pack("<QII", plan["vb"] + 288 * v, 288, 8)
        token += pack("<QII", plan["ib"] + 72 * i, 72, 0)
        token += pack("<QII", slot["args"] + 60 * group, 20, n)
        tokens.append(token)
    if c.reverse:
        tokens[1], tokens[2] = tokens[2], tokens[1]
    expect(data, "tokens", b"".join(tokens))
    for draw in range(12):
        mesh = (draw + c.epoch) % 12
        expect(data, "indexed arguments", pack("<5I", 3, 2, 3 * mesh, 0, 2 * draw))
    expect(data, "record IDs", bytes(16) + pack("<24I", *(logical(i, c.epoch) for i in range(24))))
    start = data.tell()
    expect(data, "ordered image", image(c, plan["select"]))
    return data.getvalue()[start:data.tell()]


def event(lines: Iterator[str], name: str) -> Row:
    line = next(lines)
    assert line.startswith(name + " "), (name, line)
    return {k: int(v, 0) for k, v in fields(line).items()}


def allocations(lines: Iterator[str], plan: Row) -> list[Row]:
    live: list[tuple[int, int]] = []

    def reserve(start: int, size: int) -> None:
        end = start + size
        assert start > 0 and start % 4 == 0 and start < end <= 2**64
        assert all(end <= lo or start >= hi for lo, hi in live), "overlap"
        live.append((start, end))

    reserve(plan["vb"], 576)
    reserve(plan["ib"], 144)
    slots = []
    for i in range(2):
        s = event(lines, "slot")
        assert s["id"] == i and s["span"] == plan["stride"] * 4
        size, align = plan["scratch"], plan["alignment"]
        assert s["bytes"] == size and s["size"] == size + align - 1
        assert s["address"] == (s["buffer"] + align - 1) // align * align
        assert s["address"] + size <= s["buffer"] + s["size"]
        assert 0 <= s["type"] < 32 and plan["types"] & (1 << s["type"])
        for key, length in (("buffer", s["size"]), ("counter", 40), ("stream", s["span"]),
                            ("args", 240), ("records", 112)):
            reserve(s[key], length)
        slots.append(s)
    return slots


def dependencies(lines: Iterator[str], reuse: bool, explicit: int) -> None:
    # Vulkan stage and access masks recorded at the actual barrier calls.
    masks = []
    if reuse:
        masks.append((0x2180A, 0x41040, 0x21800, 0x41040))
    masks.append((0x800, 0x40, 0x2000A, 0x20021))
    if explicit:
        masks.append((0x20000, 0x40000, 0x2, 0x1))
    masks.append((0x1800, 0x1040, 0x4000, 0x2000))
    for src, before, dst, after in masks:
        assert event(lines, "barrier") == dict(src=src, before=before, dst=dst, after=after)


def series(data: BytesIO, lines: Iterator[str], driver: str, select: int, explicit: int) -> None:
    plan = event(lines, "plan")
    assert plan["select"] == select and plan["explicit"] == explicit
    assert (plan["groups"], plan["draws"], plan["stride"]) == (4, 3, 48 + 4 * select)
    assert plan["groups"] * plan["draws"] < 2**24
    # Pinned physical driver profiles at these exact capacities.
    scratch = (33024, 303360)[select] if driver == "nvidia" else 1024
    assert (plan["scratch"], plan["alignment"], plan["types"]) == (
        scratch, 256, 0xf if driver == "nvidia" else 0x52)
    slots = allocations(lines, plan)

    def submit(serial: int) -> None:
        slot = (serial - 1) % 2
        assert event(lines, "submit") == dict(
            serial=serial, slot=slot, address=slots[slot]["address"], split=int(serial <= 2))
        dependencies(lines, serial > 2, explicit)

    submit(1)
    submit(2)
    for serial in (1, 2):
        assert event(lines, "prepared") == dict(serial=serial, pending=serial)
    images: list[bytes] = []
    for index, c in enumerate(CASES):
        s = slots[index % 2]
        peer = index + 2 if index + 1 < len(CASES) else 0
        assert event(lines, "retire") == dict(serial=index+1, peer=peer, address=s["address"])
        actual = frame(data, plan, s, c)
        if c.reverse:
            normal = images[index-2]
            changed = {divmod(i // 4, 32) for i in range(0, 4096, 4)
                       if normal[i:i+4] != actual[i:i+4]}
            assert changed == {(y, x) for y in range(12, 18) for x in range(6, 12)}
        images.append(actual)
        if index + 2 < len(CASES):
            submit(index + 3)


def audit(driver: str, log: str, raw: bytes) -> None:
    data = BytesIO(raw)
    geometry(data)
    rows = log.splitlines()
    assert rows[:10] == (SUPPORT / f"{driver}.log").read_text().splitlines()[:10]
    assert rows[10] == "drawParameters=1 timeline=1"
    assert rows[11] == "lastProduct=16777215 rejectedProduct=16777216 rejectedWrap=1"
    lines = iter(rows[12:])
    for select in range(2 if driver == "nvidia" else 1):
        if select:
            maximum = event(lines, "maximum")
            assert maximum == dict(sequences=4194303, stride=56, scratch=5033165056,
                                   alignment=256, padded=5033165311)
        for explicit in (0, 1):
            series(data, lines, driver, select, explicit)
    assert list(lines) == ["validationErrors=0"] and not data.read(1)


if __name__ == "__main__":
    if not __debug__:
        sys.exit("Run without -O to check assertions")
    root = Path(sys.argv[1])
    for icd, plans in (("nvidia", 4), ("radeon", 2)):
        audit(icd, (root / f"{icd}.log").read_text(), lzma.decompress((root / f"{icd}.bin.xz").read_bytes()))
        print(f"{icd} verified {plans * len(CASES)} generated images, {plans * 2} whole-group reversals "
              f"(36 pixels each), {plans * (len(CASES) - 2)} fenced reuses")
