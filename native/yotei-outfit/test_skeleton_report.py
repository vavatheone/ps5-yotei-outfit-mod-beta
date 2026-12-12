import struct
import unittest

from skeleton_report import covered_bytes, parse_parents


class SkeletonReportTests(unittest.TestCase):
    def test_reads_span_page_boundary(self):
        self.assertEqual(covered_bytes({0x1000: b"abcd", 0x1004: b"efgh"}, 0x1002, 4), b"cdef")

    def test_does_not_invent_missing_bytes(self):
        with self.assertRaises(ValueError):
            covered_bytes({0x1000: b"abcd", 0x1005: b"efgh"}, 0x1002, 4)

    def test_duplicate_flags_preserve_parent(self):
        raw = struct.pack("<8H", 0, 0x7fff, 1, 0x8000, 1, 0, 2, 0x8001)
        self.assertEqual(parse_parents(raw, 3), [-1, 0, 1])

    def test_rejects_bad_topology(self):
        streams = ((0, 1, 1, 0), (0, 0x7fff), (0, 0x7fff, 1, 3),
                   (0, 0x7fff, 1, 0, 1, 0x7fff))
        for values in streams:
            with self.subTest(values=values), self.assertRaises(ValueError):
                parse_parents(struct.pack("<" + "H" * len(values), *values), 2)


if __name__ == "__main__":
    unittest.main()
