#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check that Xilinx bitstreams built for another device are rejected.

openFPGALoader (path in OPENFPGALOADER, built with XVC client and Xilinx
support) is connected to a minimal emulated 7-series TAP.
"""

import os
import socket
import struct
import subprocess
import tempfile
import threading
import unittest

XC7A35T = 0x0362D093
XC7A50T = 0x0362C093

IR_CFG_IN = 0x05
IR_JPROGRAM = 0x0B
IR_CAPTURE = 0x35  # DONE and INIT set

# state: (next state when TMS = 0, next state when TMS = 1)
TAP = {
    "TLR": ("RTI", "TLR"), "RTI": ("RTI", "SELDR"),
    "SELDR": ("CAPDR", "SELIR"), "CAPDR": ("SHDR", "EX1DR"),
    "SHDR": ("SHDR", "EX1DR"), "EX1DR": ("PDR", "UPDR"),
    "PDR": ("PDR", "EX2DR"), "EX2DR": ("SHDR", "UPDR"),
    "UPDR": ("RTI", "SELDR"),
    "SELIR": ("CAPIR", "TLR"), "CAPIR": ("SHIR", "EX1IR"),
    "SHIR": ("SHIR", "EX1IR"), "EX1IR": ("PIR", "UPIR"),
    "PIR": ("PIR", "EX2IR"), "EX2IR": ("SHIR", "UPIR"),
    "UPIR": ("RTI", "SELDR"),
}


class FakeFpga(threading.Thread):
    """XVC server with a single device in the JTAG chain"""

    def __init__(self, idcode):
        super().__init__(daemon=True)
        self.idcode = idcode
        self.state = "TLR"
        self.ir = self.dr = 0
        self.instructions = []
        self.sock = socket.create_server(("127.0.0.1", 0))
        self.port = self.sock.getsockname()[1]

    def clock(self, tms, tdi):
        tdo = 1
        if self.state == "TLR":
            self.dr = self.idcode
        elif self.state == "CAPIR":
            self.ir = IR_CAPTURE
        elif self.state == "SHIR":
            tdo = self.ir & 1
            self.ir = (self.ir >> 1) | (tdi << 5)
        elif self.state == "SHDR":
            tdo = self.dr & 1
            self.dr = (self.dr >> 1) | (tdi << 31)
        elif self.state == "UPIR":
            self.instructions.append(self.ir)
        self.state = TAP[self.state][tms]
        return tdo

    def run(self):
        conn, _ = self.sock.accept()
        with conn, conn.makefile("rwb") as stream:
            while True:
                cmd = b""
                while not cmd.endswith(b":"):
                    char = stream.read(1)
                    if not char:
                        return
                    cmd += char
                if cmd == b"getinfo:":
                    stream.write(b"xvcServer_v1.0:2048\n")
                elif cmd == b"settck:":
                    stream.write(stream.read(4))
                else:
                    nbits = struct.unpack("<I", stream.read(4))[0]
                    size = (nbits + 7) // 8
                    tms = stream.read(size)
                    tdi = stream.read(size)
                    tdo = bytearray(size)
                    for i in range(nbits):
                        pos, bit = i >> 3, i & 7
                        tdo[pos] |= self.clock((tms[pos] >> bit) & 1,
                                               (tdi[pos] >> bit) & 1) << bit
                    stream.write(tdo)
                stream.flush()


def bin_data(idcode):
    words = [0xFFFFFFFF] * 8 + [0x000000BB, 0x11220044]
    words += [0xFFFFFFFF] * 2 + [0xAA995566, 0x20000000]
    words += [0x30018001, idcode] + [0x20000000] * 16
    return struct.pack(">%dI" % len(words), *words)


def bit_data(idcode):
    data = bin_data(idcode)
    header = struct.pack(">H", 9) + bytes(9) + struct.pack(">H", 1)
    for key, value in ((b"a", b"top\0"), (b"b", b"part\0")):
        header += key + struct.pack(">H", len(value)) + value
    return header + b"e" + struct.pack(">I", len(data)) + data


class XilinxIdcodeTest(unittest.TestCase):
    def load(self, name, content, *args, bridge=None):
        fpga = FakeFpga(XC7A35T)
        self.addCleanup(fpga.sock.close)
        fpga.start()
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, name)
            with open(path, "wb") as fd:
                fd.write(content)
            if bridge:
                bridge_path = os.path.join(tmp, "bridge.bit")
                with open(bridge_path, "wb") as fd:
                    fd.write(bridge)
                args += ("--bridge", bridge_path)
            ret = subprocess.run(
                [os.environ.get("OPENFPGALOADER", "openFPGALoader"),
                 "--cable", "xvc-client", "--ip", "127.0.0.1",
                 "--port", str(fpga.port), *args, path],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                timeout=60, universal_newlines=True)
        return ret.returncode, ret.stdout, fpga.instructions

    def assert_rejected(self, result):
        code, output, instructions = result
        self.assertNotIn(IR_JPROGRAM, instructions, output)
        self.assertNotEqual(code, 0, output)
        self.assertIn("mismatch between target's idcode", output)

    def assert_loaded(self, result):
        code, output, instructions = result
        self.assertEqual(code, 0, output)
        self.assertIn(IR_CFG_IN, instructions, output)

    def test_sram_mismatch(self):
        for name, data in (("a.bit", bit_data), ("a.bin", bin_data)):
            with self.subTest(name):
                self.assert_rejected(self.load(name, data(XC7A50T)))

    def test_sram_match(self):
        for name, data in (("a.bit", bit_data), ("a.bin", bin_data)):
            with self.subTest(name):
                self.assert_loaded(self.load(name, data(XC7A35T)))

    def test_version_nibble_ignored(self):
        self.assert_loaded(self.load("a.bit", bit_data(XC7A35T | 1 << 28)))

    def test_without_idcode(self):
        self.assert_loaded(self.load("a.bin", bytes(256)))

    def test_flash_mismatch(self):
        self.assert_rejected(self.load(
            "a.bit", bit_data(XC7A50T), "--write-flash",
            bridge=bit_data(XC7A35T)))

    def test_bridge_mismatch(self):
        self.assert_rejected(self.load(
            "a.bit", bit_data(XC7A35T), "--write-flash",
            bridge=bit_data(XC7A50T)))


if __name__ == "__main__":
    unittest.main()
