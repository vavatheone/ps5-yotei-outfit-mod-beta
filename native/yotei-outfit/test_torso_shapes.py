import unittest

import numpy as np

from torso_patch import jacobian
from torso_preview import enlarge
from torso_shapes import deform


class ShapeTests(unittest.TestCase):
    def test_original_and_size1_are_preserved(self):
        for point in ((14,8,132),(13,-6,136),(8,12,124),(-10,0,120)):
            self.assertEqual(deform(point,.4,0),point)
            self.assertEqual(deform(point,.4,1),enlarge(point,.4))

    def test_size2_has_lateral_and_top_bottom_fullness(self):
        for z in (128,136):
            point=(13,11,z)
            old,new=deform(point,.4,1),deform(point,.4,2)
            self.assertGreater(new[1],old[1])
            self.assertGreater(abs(new[2]-132),abs(old[2]-132))

    def test_size2_bilateral_symmetry_and_intact_seams(self):
        for y in (1,3,8,12,16):
            left,right=deform((13,y,132),.4,2),deform((13,-y,132),.4,2)
            self.assertEqual(left,(right[0],-right[1],right[2]))
        for point in ((-10,8,132),(6,8,132),(14,0,132),(14,8,110),(14,8,150)):
            self.assertEqual(deform(point,.4,2),point)

    def test_round_surface_keeps_depth_derivative_for_frames(self):
        for point in ((14,8,132),(13,11,128),(13,2.4,134)):
            self.assertGreater(np.linalg.det(jacobian(point,.4,2)),.1)

    def test_size2_moves_both_lobes_inward_without_changing_depth_or_height(self):
        for side in (-1,1):
            point=(14,side*8,132)
            previous=deform(point,.4,2,inward=0)
            current=deform(point,.4,2)
            self.assertAlmostEqual(abs(previous[1])-abs(current[1]),.85)
            self.assertEqual((previous[0],previous[2]),(current[0],current[2]))
            self.assertGreater(side*current[1],0)

    def test_inward_blend_does_not_cross_central_seam(self):
        for y in (.5,.6,1,2,3,5,8,12,16):
            self.assertGreater(deform((14,y,132),.4,2)[1],0)
            self.assertLess(deform((14,-y,132),.4,2)[1],0)


if __name__=="__main__": unittest.main()
