import io
import unittest

from timeline import BLOCK, FRAME, HEADER, PAGE, RECORD, Replay, frames, read_header


def trace_frame(sequence, watched, records=()):
    data = FRAME.pack(1000 + sequence, sequence, len(watched), len(records))
    data += b"".join(address.to_bytes(8, "little") for address in watched)
    for address, size, rc, content in records:
        data += RECORD.pack(address, size, rc)
        if rc == 0:
            data += content
    return data


class TimelineTests(unittest.TestCase):
    def test_removed_watch_does_not_reuse_stale_bytes(self):
        header = dict(start_ns=1000, page_limit=128)
        block = (7).to_bytes(4, "little") + bytes(BLOCK - 4)
        stream = io.BytesIO(trace_frame(0, [0x10000], [(0x10000, BLOCK, 0, block)])
                            + trace_frame(1, [0x10000]) + trace_frame(2, [])
                            + trace_frame(3, [0x10000]))
        replay = Replay()
        results = []
        for frame in frames(stream, header):
            replay.apply(frame)
            results.append(replay.read(0x10000, 4))
        self.assertEqual(results, [7, 7, None, None])

    def test_failed_page_read_invalidates_previous_bytes(self):
        stream = io.BytesIO(trace_frame(0, [0x10000], [(0x10000, BLOCK, 0, bytes(BLOCK))])
                            + trace_frame(1, [0x10000], [(0x10000, PAGE, -1, None)]))
        replay = Replay()
        for frame in frames(stream, dict(start_ns=1000, page_limit=128)):
            replay.apply(frame)
        self.assertIsNone(replay.read(0x10000, 8))

    def test_truncated_frame_data_is_rejected(self):
        data = trace_frame(0, [0x10000], [(0x10000, BLOCK, 0, bytes(BLOCK))])[:-1]
        with self.assertRaisesRegex(ValueError, "truncated"):
            list(frames(io.BytesIO(data), dict(start_ns=1000, page_limit=128)))

    def test_records_must_belong_to_current_watch_set(self):
        data = trace_frame(0, [0x10000], [(0x14000, BLOCK, 0, bytes(BLOCK))])
        with self.assertRaisesRegex(ValueError, "outside watched"):
            list(frames(io.BytesIO(data), dict(start_ns=1000, page_limit=128)))

    def test_header_layout_matches_native(self):
        raw = HEADER.pack(b"YOTRACE1", 1, 114, 0x400000, 1000, 100, 300, 128, BLOCK)
        self.assertEqual(len(raw), 48)
        self.assertEqual(read_header(io.BytesIO(raw))["pid"], 114)


if __name__ == "__main__":
    unittest.main()
