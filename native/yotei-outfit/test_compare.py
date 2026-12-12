import importlib.util
import tempfile
import unittest
from pathlib import Path

spec = importlib.util.spec_from_file_location("outfit_compare", Path(__file__).with_name("compare.py"))
compare = importlib.util.module_from_spec(spec)
spec.loader.exec_module(compare)


class SnapshotTests(unittest.TestCase):
    def test_missing_region_does_not_shift_next_record(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "memory.snap"
            path.write_bytes(
                compare.HEADER.pack(b"YOUTFIT1", 1, 55, 0x400000, 123)
                + compare.RECORD.pack(0x1000, 4, -1)
                + compare.RECORD.pack(0x2000, 4, 0) + b"abcd"
            )
            identity, timestamp, blocks = compare.read_snapshot(path)
            self.assertEqual(identity, (55, 0x400000))
            self.assertEqual(timestamp, 123)
            self.assertEqual(blocks, {0x2000: b"abcd"})

    def test_truncated_capture_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "memory.snap"
            path.write_bytes(compare.HEADER.pack(b"YOUTFIT1", 1, 1, 0x400000, 0)
                             + compare.RECORD.pack(0x1000, 8, 0) + b"short")
            with self.assertRaises(ValueError):
                compare.read_snapshot(path)

    def test_repeat_filter_removes_background_change(self):
        first = {0x1000: bytes.fromhex("01000000 0a000000 00000000")}
        second = {0x1000: bytes.fromhex("02000000 0b000000 00000000")}
        repeat = {0x1000: bytes.fromhex("01000000 63000000 00000000")}
        common, changed, candidates = compare.compare(first, second, repeat)
        self.assertEqual(common, 12)
        self.assertEqual(changed, 2)
        self.assertEqual(candidates, [(1, 0x1000, 1, 2)])

    def test_return_filter_keeps_only_reverted_values(self):
        first = {0x1000: bytes.fromhex("01000000 0a000000")}
        spring = {0x1000: bytes.fromhex("00000000 14000000")}
        returned = {0x1000: bytes.fromhex("01000000 1e000000")}
        _, _, candidates = compare.compare(first, spring, first, returned)
        self.assertEqual(candidates, [(1, 0x1000, 1, 0)])

    def test_ordinary_change_persists_after_menu_closes(self):
        entries = [(1, 0x1c004, 1, 0), (1, 0x1c008, 5, 0), (1, 0x1c00c, 2, 1)]
        # Real records may begin at 16-KiB boundaries, not 64-KiB boundaries.
        extra = {0x1c000: bytes.fromhex("00000000 03000000 09000000 02000000")}
        stable = {0x1c000: bytes.fromhex("00000000 03000000 00000000 02000000")}
        self.assertEqual(compare.filter_ordinary_change(entries, extra, stable), [(1, 0x1c004, 1, 0)])

    def test_ordinary_return_requires_original_value_and_coverage(self):
        entries = [(1, 0x1c004, 1, 0), (1, 0x1c008, 5, 0), (1, 0x1c00c, 2, 1)]
        extra = {0x1c000: bytes.fromhex("00000000 03000000 09000000 04000000")}
        returned = {0x1c000: bytes.fromhex("00000000 01000000 09000000")}
        self.assertEqual(compare.filter_ordinary_change(entries, extra, extra, returned),
                         [(1, 0x1c004, 1, 0)])


if __name__ == "__main__":
    unittest.main()
