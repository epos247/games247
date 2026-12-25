#!/usr/bin/env python3
"""Writes a tiny NES ROM that fills the screen with green: make-test-rom.py <file>"""
import sys

code = bytes.fromhex(
    "78 D8 A2 FF 9A E8 8E 00 20 8E 01 20"   # interrupts off, stack, picture off
    "2C 02 20 10 FB 2C 02 20 10 FB"         # wait for two vertical blanks
    "A9 3F 8D 06 20 A9 00 8D 06 20"         # palette address $3F00
    "A9 2A 8D 07 20"                        # green
    "A9 00 8D 06 20 8D 06 20"               # address back to 0
    "A9 08 8D 01 20")                       # background on
code += bytes([0x4C]) + (0x8000 + len(code)).to_bytes(2, "little")
program = bytearray(code.ljust(0x8000, b"\xEA"))
program[0x7FFA:0x8000] = b"\x00\x80" * 3
with open(sys.argv[1], "wb") as rom:
    rom.write(b"NES\x1A\x02\x01" + bytes(10) + program + bytes(0x2000))
