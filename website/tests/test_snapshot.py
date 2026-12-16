import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
from snapshot import block_summary, read_varint  # noqa: E402


def header(ts, pow_type):
    return struct.pack("<I", 1) + b"\0" * 64 + struct.pack("<QIQ", ts, 0x1F00FFFF, 7) + bytes([pow_type])


class Snapshot(unittest.TestCase):
    def test_varint_spec_cases(self):
        self.assertEqual(read_varint(b"\x00", 0), (0, 1))
        self.assertEqual(read_varint(b"\x7f", 0), (127, 1))
        self.assertEqual(read_varint(b"\x80\x01", 0), (128, 2))
        for bad, err in ((b"\x80", "TRUNCATED"), (b"\x80\x00", "NONMINIMAL"), (b"\xff" * 9 + b"\x02", "OVERFLOW")):
            with self.assertRaisesRegex(ValueError, err):
                read_varint(bad, 0)

    def test_block_summary_standalone_and_merge_mined(self):
        b = header(1_765_000_000, 0) + b"\x03" + b"tx"
        self.assertEqual(block_summary(b.hex()), {"timestamp": 1_765_000_000, "pow_type": 0, "txs": 3, "size": len(b)})
        aux = b"\x05abcde"
        b = header(42, 1) + aux + b"\x81\x01"
        self.assertEqual(block_summary(b.hex())["txs"], 129)
        with self.assertRaises(ValueError):
            block_summary(header(1, 0).hex())


if __name__ == "__main__":
    unittest.main()
