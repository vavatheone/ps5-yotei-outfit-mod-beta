import unittest

import numpy as np

from torso_patch import pack_direction, unpack_direction, update_frame, jacobian


class FrameTests(unittest.TestCase):
    def test_signed_encoding_and_preserved_high_bits(self):
        for vector in ((1,0,0),(-1,0,0),(.2,-.5,.8)):
            word = pack_direction(vector,0xc0000000)
            self.assertEqual(word>>30,3)
            np.testing.assert_allclose(unpack_direction(word),np.array(vector)/np.linalg.norm(vector),atol=.002)

    def test_transformed_tangent_orthogonal_to_inverse_transpose_normal(self):
        normal = pack_direction((1,0,0),0x80000000)
        tangent = pack_direction((0,1,0),0x40000000)
        n,t = update_frame((13,9,133),normal,tangent,.4)
        self.assertLess(abs(np.dot(unpack_direction(n),unpack_direction(t))),.004)
        self.assertEqual(n>>30,2)
        self.assertEqual(t>>30,1)
        self.assertGreater(np.linalg.det(jacobian((13,9,133),.4)),0)

    def test_rigid_region_frame_unchanged_within_quantization(self):
        n = pack_direction((0,0,1),0)
        t = pack_direction((0,1,0),0)
        self.assertEqual(update_frame((-10,0,100),n,t,.4),(n,t))


if __name__ == "__main__":
    unittest.main()
