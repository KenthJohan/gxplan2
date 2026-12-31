"""Audit the two independent consumers and reduce the fixed 10.4 schedule."""

from itertools import product
import lzma
from pathlib import Path
import sys

from check import fields
from replay import Case, SUPPORT, WORK, verify


def cases(icd: str, diagnostic: int = 0) -> list[Case]:
    states = range(4) if icd == "nvidia" else (0, 2)
    return [Case(scene, view, counted, state, diagnostic, 0)
            for state, (scene, counted), view in product(states, WORK, range(2))]


def profile(lines: list[str], icd: str, timed: bool) -> tuple[int, float]:
    original = (SUPPORT / f"{icd}.log").read_text().splitlines()[:10]
    if timed:
        original[0] = original[0].replace("VK_LAYER_KHRONOS_validation", "off")
    assert lines[:10] == original and lines[-1] == "validationErrors=0"
    settings = fields(lines[10])
    bits = int(settings.pop("bits"))
    period = float(settings.pop("nsPerTick"))
    assert 0 < bits <= 64 and period > 0
    assert settings == dict(graphicsSet=str(int(icd == "nvidia")), uniformBase="4",
                            dynamicStride="8", slots="2", warm="64", frames="1024", interval="8")
    return bits, period


def audit(root: Path, icd: str) -> dict[Case, int]:
    lines = (root / f"{icd}-audit.log").read_text().splitlines()
    profile(lines, icd, False)
    rows = iter(lines[11:-1])
    scratch = {}
    with lzma.open(root / f"{icd}.bin.xz", "rb") as data:
        for case, generated in product(cases(icd) + cases(icd, 1), range(2)):
            slots = []
            for frame in range(4):
                row = {k: int(v, 0) for k, v in fields(next(rows)).items()}
                assert Case(*(row[key] for key in Case._fields)) == case
                assert (row["frame"], row["generated"]) == (frame, generated)
                verify(case, row, data, "generated" if generated else "grouped")
                if frame < 2:
                    slots.append(row)
                else:
                    assert row | {"frame": frame - 2} == slots[frame - 2]
            assert slots[0]["args"] != slots[1]["args"]
            if generated:
                assert abs(slots[0]["address"] - slots[1]["address"]) >= row["scratch"]
                assert slots[0]["scratch"] == slots[1]["scratch"]
                if not case.diagnostic:
                    scratch[case] = row["scratch"]
        assert next(rows, None) is None and not data.read(1)
    print(f"{icd} verified {len(scratch)} cases, {len(scratch)*16} independent images and "
          f"producer outputs, {len(scratch)*4} generated scratch reuses")
    return scratch


if __name__ == "__main__":
    if not __debug__:
        sys.exit("Run without -O to check assertions")
    for driver in ("nvidia", "radeon"):
        audit(Path(sys.argv[1]), driver)
