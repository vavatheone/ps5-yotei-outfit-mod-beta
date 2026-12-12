import unittest

from joint_names import name_id, short_name, prefixed_names


class JointNameTests(unittest.TestCase):
    def test_ids_match_independently_observed_live_joints(self):
        observed = {"c_root": 0xf496ef4dce, "c_spine1": 0x261254ddfb78ea,
                    "c_spine2": 0x261254ddfb78eb, "l_arm": 0x2a3c30a8f,
                    "r_arm": 0x2c8fa0e35, "l_leg": 0x2a3c4bbbb, "r_leg": 0x2c8fbbf61}
        for name, identifier in observed.items():
            self.assertEqual(name_id(name), identifier)

    def test_short_inverse_roundtrips(self):
        for name in ("c_root", "c_spine3", "l_arm", "r_leg", "l_palm_ik"):
            self.assertEqual(short_name(name_id(name)), name)

    def test_long_identifier_has_64_bit_wrap(self):
        self.assertLess(name_id("l_breast_additional_physics_joint"), 1 << 64)
        self.assertIsNone(short_name(0xffffffffffffffff))

    def test_prefixed_inverse_handles_wrapped_names(self):
        for name in ("l_armroll1", "r_breast_joint", "c_spine2_volume"):
            self.assertIn(name, prefixed_names(name_id(name)))


if __name__ == "__main__":
    unittest.main()
