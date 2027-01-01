"""Place the 14.2 release compiler at each rotated arm's function offsets."""
import argparse
from collections import defaultdict
from hashlib import sha256
from pathlib import Path
import re
import subprocess
from typing import Iterator, NamedTuple

from samples import require

# docs/data/vrx-14.2/checks/pair.log.gz, gate-rotated
ROTATED = {
    "base": "a9818d39e1eb98b472bdb990e4499e75f6fb9dbe1c41f66fea02a2c6d7c7a1fd",
    "choice": "6b1a639d2556064c80aa9635187c5a2264993223f94898678af70d63f323620a",
}
SRC = Path("vendor/vrx/src")
START = 0x20000
END = 0x80000
Key = tuple[str, str]  # translation unit and symbol, including local helpers


class Function(NamedTuple):
    offset: int
    address: int
    size: int


def symbols(*files: Path) -> Iterator[tuple[Path, int, int, str, str]]:
    lines = subprocess.check_output(["nm", "-AnS", "--defined-only", *files], text=True)
    for path, pos, size, kind, name in re.findall(r"^(.+?):(\w+) (\w+) ([Tt]) (\S+)$", lines, re.M):
        yield Path(path), int(pos, 16), int(size, 16), kind, name


def original(root: Path) -> dict[Key, Function]:
    exe = root / "gate-rotated/compare"
    require(sha256(exe.read_bytes()).hexdigest() == ROTATED[root.name], f"release changed: {exe}")
    entries = list(symbols(exe))
    linked = {(n, p, s) for _, p, s, _, n in entries}
    public = {n: p for _, p, _, kind, n in entries if kind == "T"}
    units = sorted(p for p in (root / SRC).rglob("*.c.o") if p.relative_to(root / SRC).parts[0] != "backend")
    functions = list(symbols(*units))
    starts = {f: public[n] - p for f, p, _, kind, n in functions if kind == "T"}
    result = {}
    for f, p, size, _, name in functions:
        if name.endswith(".cold"):
            continue  # separate .text.unlikely, outside successful compilation
        addr = starts[f] + p
        require((name, addr, size) in linked, f"unmapped release function {f} {name}")
        result[str(f.relative_to(root / SRC))[:-2], name] = Function(p, addr, size)
    return result


Functions = dict[Key, Function]
Groups = dict[Key, list[Key]]


def blocks(current: Functions, other: Functions) -> Groups:
    # Keep contiguous functions together until their relative offsets diverge.
    groups: dict[Key, list[Key]] = {}
    previous = None
    for key, fn in current.items():
        delta = fn.offset - other[key].offset if key in other else None
        if (key[0], delta) != previous:
            first = key
            groups[first] = []
            previous = key[0], delta
        groups[first].append(key)
    return groups


def assemble(root: Path, functions: Functions, names: dict[Key, str]) -> None:
    # Preserve the assembler's original loop alignment within each block.
    # SUBALIGN at link time moves the finished bytes, never reassembles them.
    by_unit: dict[str, dict[str, str]] = defaultdict(dict)
    for (unit, symbol), section in names.items():
        by_unit[unit][symbol] = section
    for unit, splits in by_unit.items():
        source = root / SRC / unit
        lines = []
        text = ".text"
        for line in Path(f"{source}.s").read_text().splitlines():
            match = re.match(r"\s*\.type\s+(\S+), @function$", line)
            if match and match[1] in splits:
                text = f'.section {splits[match[1]]},"ax",@progbits'
                lines.append(text)
                pad = functions[unit, match[1]].offset % 64
                if pad:
                    lines.append(f".space {pad}, 0x90")
            lines.append(text if line.strip() == ".text" else line)
        subprocess.run(["cc", "-c", "-x", "assembler", "-", "-o", f"{source}.placed.o"],
                       input="\n".join(lines) + "\n", text=True, check=True)


def code(exe: Path, section: str) -> bytes:
    # Index by image address. The file offset of .vrx differs from its VMA.
    headers = subprocess.check_output(["objdump", "-h", exe], text=True)
    row = next(line.split() for line in headers.splitlines() if line.split()[1:2] == [section])
    size, address, _, start = (int(field, 16) for field in row[2:6])
    return bytes(address) + exe.read_bytes()[start:start + size]


def relocations(root: Path) -> dict[str, list[int]]:
    records = subprocess.check_output(["objdump", "-r", *(root / SRC).rglob("*.placed.o")], text=True)
    result: dict[str, list[int]] = defaultdict(list)
    for section, rows in re.findall(r"RELOCATION RECORDS FOR \[(\.vrx\d+)\]:\n(.*?)\n\n", records, re.S):
        for line in rows.splitlines()[1:]:
            offset, kind, _ = line.split()
            require(kind in ("R_X86_64_PC32", "R_X86_64_PLT32", "R_X86_64_TPOFF32"), kind)
            result[section].append(int(offset, 16))
    return result


def write_script(path: Path, functions: Functions, names: dict[Key, str], targets: dict[Key, int]) -> None:
    script = [f"SECTIONS {{ .vrx {START:#x} : SUBALIGN(1) {{"]
    for key in sorted(names, key=targets.__getitem__):
        offset = targets[key] - START - functions[key].offset % 64
        script.append(f"  . = {offset:#x}; *({names[key]})")
    script.append(f"  . = {END - START:#x}; }} }} INSERT BEFORE .text;")
    path.write_text("\n".join(script) + "\n")


def check_code(exe: Path, functions: Functions, groups: Groups, names: dict[Key, str],
               targets: dict[Key, int]) -> dict[Key, int]:
    path = exe.parents[1]
    release = code(path / "gate-rotated/compare", ".text")
    reloc = relocations(path)
    actual = {(n, p, s) for _, p, s, _, n in symbols(exe)}
    placed = code(exe, ".vrx")
    offsets = {}
    for first, members in groups.items():
        start = targets[first]
        # Check all instruction bytes except the linker's four-byte
        # relocation fields, including branch widths and loop padding.
        pad = functions[first].offset % 64
        skip = {p + i - pad for p in reloc[names[first]] for i in range(4)}
        for key in members:
            fn = functions[key]
            addr = start + fn.offset - functions[first].offset
            require((key[1], addr, fn.size) in actual, f"{exe}: {key} {addr:#x} size {fn.size:#x}")
            expected = release[fn.address:fn.address + fn.size]
            current = placed[addr:addr + fn.size]
            require(len(current) == len(expected) == fn.size and
                    all(a == b or addr - start + i in skip for i, (a, b) in enumerate(zip(expected, current))),
                    f"changed release instructions in {key}")
            offsets[key] = addr
    require(offsets.keys() == functions.keys(), "missing functions")
    print(path.parent.name, path.name, exe.parent.name, sha256(exe.read_bytes()).hexdigest(),
          len(functions), "functions checked")
    return offsets


def plan(root: Path, verify: bool) -> None:
    arms = [original(root / arm) for arm in ROTATED]
    groups = [blocks(arms[0], arms[1]), blocks(arms[1], arms[0])]
    shared = arms[0].keys() & arms[1].keys()
    require(len(shared) == 250, "unexpected release symbol coverage")
    for group in groups:
        require(all(groups[0][k] == groups[1][k] for k in group if k in shared), "block mismatch")
    keys = sorted(groups[0].keys() | groups[1].keys())
    names = {k: f".vrx{i}" for i, k in enumerate(keys)}
    # Reserve the larger extent in both arms. Spill overlapping blocks by
    # whole pages, never changing the historical page offset of any entry.
    spans = {}
    for k in keys:
        left = max(a[k].offset % 64 for a in arms if k in a)
        right = 0
        for functions, group in zip(arms, groups):
            if k in group:
                last = functions[group[k][-1]]
                right = max(right, last.address + last.size - functions[k].address)
        spans[k] = left, (right + 15) & -16
    targets: list[dict[Key, int]] = []
    for arm, other in zip(arms, reversed(arms)):
        used: list[tuple[int, int]] = []
        addresses = {}
        for k in sorted(keys, key=lambda k: (k not in shared, -spans[k][1], k)):
            left, right = spans[k]
            pos = arm[k].address if k in arm else other[k].address
            while any(pos - left < end and start < pos + right for start, end in used):
                pos += 4096
            require(START <= pos - left and pos + right <= END, f"slot overflow {k}")
            used.append((pos - left, pos + right))
            addresses[k] = pos
        targets.append(addresses)

    if not verify:
        builds = list(zip(ROTATED, arms, groups))
        if root.name == "ba":
            builds.reverse()
        for label, functions, group in builds:
            path = root / label
            sections = {k: names[k] for k in group}
            assemble(path, functions, sections)
            for dest, layout in zip(ROTATED, targets):
                write_script(path / f"{dest}.ld", functions, sections, layout)
        return

    offsets: dict[tuple[str, Key], int] = {}
    for label, functions, group in zip(ROTATED, arms, groups):
        for dest, layout, historical in zip(ROTATED, targets, arms):
            exe = root / label / dest / "compare"
            checked = check_code(exe, functions, group, names, layout)
            for key in shared:
                addr = checked[key]
                require(addr % 4096 == historical[key].address % 4096, f"page offset {key}")
                require(offsets.setdefault((dest, key), addr) == addr, f"arm mismatch {key}")

    print(f"{len(shared)} shared entries. Original and placed offsets, then sizes (hex)")
    for k in keys:
        if k in shared:
            for key in groups[0][k]:
                a, b = [arm[key] for arm in arms]
                x, y = [offsets[dest, key] for dest in ROTATED]
                print(*key, *(f"{v:x}" for v in (a.address, b.address, x, y, a.size, b.size)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("action", choices=("build", "verify"))
    args = parser.parse_args()
    plan(args.root, args.action == "verify")
