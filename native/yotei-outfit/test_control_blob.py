import struct
import unittest

from validate_control_hook import validate, validate_native_filter


class BlobTests(unittest.TestCase):
    def setUp(self):
        self.marker = b"\x48\xb8" + struct.pack("<Q", 0x1122334455667788)

    def test_self_contained_blob(self):
        self.assertEqual(validate(self.marker + b"\xc3"), 2)

    def test_folded_field_address_is_rejected(self):
        folded = b"\x48\xb9" + struct.pack("<Q", 0x1122334455667790)
        with self.assertRaisesRegex(ValueError, "folded"):
            validate(self.marker + folded + b"\xc3")

    def test_external_relative_call_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "external or misaligned"):
            validate(self.marker + b"\xe8\x00\x10\x00\x00\xc3")

    def test_external_rip_data_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "external RIP-relative"):
            validate(self.marker + b"\x48\x8b\x05\x00\x10\x00\x00\xc3")

    def test_missing_or_duplicate_state_pointer_is_rejected(self):
        for data in (b"\xc3", self.marker * 2 + b"\xc3"):
            with self.assertRaisesRegex(ValueError, "exactly one"):
                validate(data)

    def test_native_filter_argument_is_retained(self):
        validate_native_filter(self.marker + b"\x49\xb8" + struct.pack("<Q", 0xb8e14e33aa481ee4) + b"\xc3")

    def test_private_identifier_cannot_replace_filter_argument(self):
        wrong = self.marker + b"\x49\xb8" + struct.pack("<Q", 0x3154494654554f59) + b"\xc3"
        with self.assertRaisesRegex(ValueError, "native mesh-filter"):
            validate_native_filter(wrong)


if __name__ == "__main__":
    unittest.main()
