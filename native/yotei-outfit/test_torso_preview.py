import math
import unittest

from torso_preview import enlarge, quantize, check_faces


class TorsoPreviewTests(unittest.TestCase):
    def test_seams_back_and_lower_torso_untouched(self):
        for vertex in ((12,7.5,122.5), (12,7.5,142.5), (6,7.5,132.5),
                       (-10,7.5,132.5), (14,0,132.5), (14,19,132.5), (14,7.5,100)):
            self.assertEqual(enlarge(vertex, .4), vertex)

    def test_bilateral_symmetry(self):
        for y in (1,5,7.5,10,14):
            left, right = enlarge((14,y,132),.4), enlarge((14,-y,132),.4)
            self.assertEqual(left, (right[0],-right[1],right[2]))

    def test_invalid_strength_and_zero(self):
        vertex = (14,7.5,132.5)
        self.assertEqual(enlarge(vertex, 0), vertex)
        for amount in (-1, 1, math.nan, math.inf):
            with self.assertRaises(ValueError):
                enlarge(vertex, amount)

    def test_quantization_rejects_overflow_instead_of_clamping(self):
        with self.assertRaises(ValueError):
            quantize([(2,0,0)], (0,0,0,1))

    def test_inverted_and_collapsed_faces_detected(self):
        before = [(0,0,0),(1,0,0),(0,1,0)]
        self.assertEqual(check_faces(before,before,[(0,1,2)]),0)
        self.assertEqual(check_faces(before,[before[0],before[2],before[1]],[(0,1,2)]),1)
        self.assertEqual(check_faces(before,[before[0]]*3,[(0,1,2)]),1)


if __name__ == "__main__":
    unittest.main()
