import tempfile
import unittest
from pathlib import Path

from arena_compare import analyze
from compare import HEADER, RECORD


class ArenaTests(unittest.TestCase):
    def test_dual_repeat_and_return_filter(self):
        with tempfile.TemporaryDirectory() as directory:
            paths = []
            for number, values in enumerate(((1, 2, 3, 4), (1, 9, 3, 4),
                                              (5, 6, 7, 8), (5, 6, 9, 8), (1, 2, 3, 0))):
                path = Path(directory) / str(number)
                data = b"".join(value.to_bytes(4, "little") for value in values)
                path.write_bytes(HEADER.pack(b"YOUTFIT1", 1, 114, 0x400000, number)
                                 + RECORD.pack(0x1000000000, len(data), 0) + data)
                paths.append(path)
            result = analyze(paths[:4])
            self.assertEqual(result["totals"]["both_stable_changes"], 2)
            returned = analyze(paths)
            self.assertEqual(returned["totals"]["both_stable_changes"], 1)
            self.assertEqual(returned["ranked_small_scalars"][0]["address"], "0x1000000000")

    def test_layout_mismatch_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            paths = []
            for number in range(4):
                path = Path(directory) / str(number)
                path.write_bytes(HEADER.pack(b"YOUTFIT1", 1, 114, 0x400000, number)
                                 + RECORD.pack(0x1000 + (number == 3) * 4, 4, 0) + b"\0" * 4)
                paths.append(path)
            with self.assertRaisesRegex(ValueError, "layouts differ"):
                analyze(paths)


if __name__ == "__main__":
    unittest.main()
