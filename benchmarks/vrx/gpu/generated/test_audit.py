"""Reject plausible errors in actual 10.3 captures without submitting bad GPU work."""

import lzma
import sys
import unittest

from audit import audit
from check import fields
from replay import SUPPORT


class ExecutionTest(unittest.TestCase):
    root = SUPPORT.parent / "execution"
    log = (root / "nvidia.log").read_text()
    raw = lzma.decompress((root / "nvidia.bin.xz").read_bytes())
    # Uniform and both geometry banks, then 14 frames per layout and mode.
    header = 16 + 2 * (288 + 72)
    fixed = 28 + 40 + 4 * 48 + 240 + 112 + 4096
    selected = fixed + 16

    def test_command_and_effect_corruption(self) -> None:
        start = self.header + 28 * self.fixed
        tokens = start + 28 + 40
        args = tokens + 4 * 52
        records = args + 240
        image = records + 112
        for label, pos in (
            ("base", 0), ("vertices", 20), ("indices", 592),
            ("request", start), ("counts", start + 28), ("overflow", start + 32),
            ("counts", start + 36), ("overflow", start + 52),
            ("tokens", tokens), ("tokens", tokens + 4), ("tokens", tokens + 12),
            ("tokens", tokens + 20), ("tokens", tokens + 28),
            ("tokens", tokens + 36), ("tokens", tokens + 48),
            ("indexed arguments", args + 8), ("indexed arguments", args + 16),
            ("record IDs", records + 16), ("ordered image", image + 4095),
            # Tail of a zero-sequence frame. No pixel observes this command.
            ("indexed arguments", args + self.selected * 2 + 239),
            # Check every shader-visible field at a live diagonal pixel.
            *(("ordered image", image + 132 * 7 + channel) for channel in range(4)),
        ):
            damaged = bytearray(self.raw)
            damaged[pos] ^= 1
            with self.subTest(pos=pos), self.assertRaisesRegex(AssertionError, label):
                audit("nvidia", self.log, bytes(damaged))

    def test_whole_group_reversal_with_all_ids_intact(self) -> None:
        # Keep the clean stream. Feed only the real reversed image to the
        # normal case, so token checking cannot be what detects this fault.
        clean = self.header + 11 * self.fixed - 4096
        wrong = clean + 2 * self.fixed
        a, b = self.raw[clean:clean+4096], self.raw[wrong:wrong+4096]
        for j in range(24):
            self.assertEqual(a[132*j:132*j+4], b[132*j:132*j+4])
        self.assertEqual(sum(a[i:i+4] != b[i:i+4] for i in range(0, 4096, 4)), 36)
        with self.assertRaisesRegex(AssertionError, "ordered image"):
            audit("nvidia", self.log, self.raw[:clean] + b + self.raw[clean+4096:])

    def test_stale_slot_on_both_empty_transitions(self) -> None:
        for i in (0, 1):
            end = self.header + (i + 1) * self.fixed
            reused = end + 2 * self.fixed
            stale = self.raw[:reused-4096] + self.raw[end-4096:end] + self.raw[reused:]
            with self.assertRaisesRegex(AssertionError, "ordered image"):
                audit("nvidia", self.log, stale)

    def test_bounds_and_dependencies(self) -> None:
        for old, new in (("draws=3 ", "draws=4 "), ("scratch=5033165056", "scratch=738197760"),
                         ("span=192", "span=191"), ("type=0 address", "type=31 address"),
                         ("bytes=33024", "bytes=33023"), ("split=1", "split=0"),
                         ("pending=2", "pending=0"), ("peer=2 ", "peer=0 "),
                         ("after=0x20021", "after=0x21"), ("before=0x40000", "before=0"),
                         ("after=0x41040", "after=0x40")):
            self.assertIn(old, self.log)
            with self.subTest(field=old), self.assertRaises(AssertionError):
                audit("nvidia", self.log.replace(old, new, 1), self.raw)

    def test_overlapping_scratch_and_premature_reuse(self) -> None:
        lines = self.log.splitlines()
        a, b = fields(lines[13]), fields(lines[14])
        self.assertEqual(b["address"], b["buffer"])
        changed = lines[14].replace(b["address"], a["address"])
        with self.assertRaisesRegex(AssertionError, "overlap"):
            audit("nvidia", self.log.replace(lines[14], changed), self.raw)
        i = next(i for i, line in enumerate(lines) if line.startswith("retire serial=1 "))
        lines[i], lines[i+1] = lines[i+1], lines[i]
        with self.assertRaises(AssertionError):
            audit("nvidia", "\n".join(lines), self.raw)


if __name__ == "__main__":
    if not __debug__:
        sys.exit("Run without -O to check assertions")
    unittest.main()
