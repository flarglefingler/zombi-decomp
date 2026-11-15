#!/usr/bin/env python3
"""Tests of tools/ps4 on small synthetic inputs (the PS4 files themselves are not in the repository):

    python3 tools/ps4/test_ps4_tools.py
"""
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ps4_names  # noqa: E402
import ps4_nids  # noqa: E402
import ps4_self  # noqa: E402


def synthetic_self(payload):
    """A one-segment PS4 SELF: the header, one 'blocked' data entry, a plain ELF header and one LOAD program header."""
    entry_off = 0x20 + 32 + 64 + 56  # SELF header, one entry, the ELF header, one program header
    data = bytearray()
    data += b"\x4f\x15\x3d\x1d" + struct.pack("<BBBBIHHQHH", 0, 1, 1, 0x12, 0x101, 0x100, 0x100, 0, 1, 0x22)
    data += b"\0" * 4
    data += struct.pack("<QQQQ", 0x2804, entry_off, len(payload), len(payload))  # props: blocked, segment index 0
    elf = bytearray(64)
    elf[:4] = b"\x7fELF"
    struct.pack_into("<HHIQQQIHHHHHH", elf, 16, 0xfe18, 0x3e, 1, 0, 64, 0, 0, 64, 56, 1, 64, 0, 0)
    data += elf
    data += struct.pack("<IIQQQQQQ", 1, 5, 0x4000, 0, 0, len(payload), len(payload), 0x4000)  # LOAD, R-X
    data += payload
    return bytes(data)


class Nids(unittest.TestCase):
    def test_known_nids(self):
        # memcpy and memset are imported by the prx under exactly these symbols
        self.assertEqual(ps4_nids.nid("memcpy"), "Q3VBxCXhUHs")
        self.assertEqual(ps4_nids.nid("memset"), "8zTFvBIAIN8")
        self.assertEqual(ps4_nids.nid("sceKernelUsleep"), "1jfXLRVzisc")
        self.assertEqual(ps4_nids.nid("strcmp"), "Ovb2dSJOAuE")

    def test_candidates_are_distinct_names(self):
        names = ps4_nids.candidate_names()
        self.assertEqual(len(names), len(set(names)))
        self.assertEqual(len({ps4_nids.nid(n) for n in names}), len(names))  # no NID collides


class SelfParser(unittest.TestCase):
    def test_synthetic_self(self):
        payload = b"\0" * 16 + b"Hello world\0" + b"\0\0" + b"abcd\0"
        with tempfile.NamedTemporaryFile(suffix=".prx", delete=False) as f:
            f.write(synthetic_self(payload))
            path = f.name
        try:
            pf = ps4_self.PS4File(path)
            self.assertTrue(pf.is_self)
            self.assertEqual(pf.e_type, 0xfe18)
            self.assertEqual(len(pf.phdrs), 1)
            self.assertTrue(pf.readable())
            off = pf.va_to_off(16)
            self.assertEqual(pf.cstr(off), b"Hello world")
            self.assertEqual(pf.off_to_va(off), 16)
        finally:
            os.unlink(path)

    def test_log_line_and_path_rules(self):
        self.assertEqual(ps4_names.coded_logs(["[GRP]ERR5029: GRP modifier $k%08X contains a hole."]),
                         [("GRP", "ERR", "5029", "GRP modifier $k%08X contains a hole.")])
        paths = ps4_names.source_paths([
            r"C:\ZombiUDev\ZU_Code2012\LyN\Contrib\K3D\Sources\Rendering2D\VIdeoPlayer\K3D_VideoRenderer.cpp",
            r"C:\ZombiUDev\ZU_Code2012\LyN\Extern\EDGE\edge_1_2_0\cell\target\spu\src\edge\anim\edgeanim_spu.cpp(127) : Assertion Failed ((spuContext))",
            "F:/Projects/ZombiU/ZombiDev/ZU_Code2012/LyN/Extern/UbiServices/client-sdk/private/ubiservices/core/JSON/json.cpp"])
        self.assertEqual([o for _, o in paths], ["lyn", "edge", "ubiservices"])


if __name__ == "__main__":
    unittest.main()
