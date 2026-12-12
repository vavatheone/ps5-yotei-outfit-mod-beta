import struct
import unittest

from mesh_skin import decode_mesh


def fixture():
    header = bytearray(0xd0)
    struct.pack_into("<4f", header, 0x38, 0,0,0,1)
    struct.pack_into("<Q", header, 0x58, 0x5000)
    struct.pack_into("<Q", header, 0x60, 0x2000)
    struct.pack_into("<H", header, 0x70, 3)
    struct.pack_into("<I", header, 0x74, 3)
    attrs = b"".join(struct.pack("<Q4I", *values) for values in
                     ((0x6000,66,940,8,3),(0x7000,70,4012,8,3),(0x8000,56,4012,4,3)))
    streams = {0x5000: struct.pack("<3H",0,1,2),
               0x6000: b"".join(struct.pack("<4h",*values) for values in
                                ((0,0,0,0),(32767,0,0,0),(0,32767,0,0))),
               0x7000: struct.pack("<4h",0,1,-1,-1)*3,
               0x8000: bytes((128,127,0,0))*3}
    return {0x1000: header, 0x2000: attrs}, streams


class MeshSkinTests(unittest.TestCase):
    def test_direct_weights_not_shifted_or_reconstructed(self):
        metadata, streams = fixture()
        report, vertices, faces, influences = decode_mesh(metadata,streams,0x1000,2)
        self.assertEqual(vertices,[(0,0,0),(1,0,0),(0,1,0)])
        self.assertEqual(faces,[(0,1,2)])
        self.assertEqual(influences[0],[(0,128),(1,127)])
        self.assertEqual(report["bone_usage"][0]["total_weight_byte_units"],384)

    def test_invalid_weight_encoding_rejected(self):
        metadata, streams = fixture()
        streams[0x8000] = bytes((0,127,0,0))*3
        with self.assertRaises(ValueError):
            decode_mesh(metadata,streams,0x1000,2)

    def test_weighted_sentinel_and_out_of_range_indices_rejected(self):
        for key, raw in ((0x7000,struct.pack("<4h",0,-1,-1,-1)*3),
                         (0x5000,struct.pack("<3H",0,1,3))):
            metadata, streams = fixture()
            streams[key] = raw
            with self.assertRaises(ValueError):
                decode_mesh(metadata,streams,0x1000,2)


if __name__ == "__main__":
    unittest.main()
