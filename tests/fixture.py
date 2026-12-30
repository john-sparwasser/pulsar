"""Synthetic LoROM with the original hook signatures and a looping test sample."""

import struct

brr = bytes.fromhex("0000930123456789abcdef")


def fixture():
    rom = bytearray(0x80000)
    rom[0x7FD5] = 0x20
    rom[0x7FD7] = 9
    for offset, val in [(0xE8, 0), (0xFD, 0), (0x10E, 0xB1), (0x148, 0xD6), (0x159, 0)]:
        rom[offset : offset + 3] = bytes([0xA9, val, 0x8D])
    rom[0x179:0x17C] = b"\xad\xfb\x1d"
    rom[0x14B3] = 0x15
    directory = struct.pack("<HH", 0x8100, 0x8100) * 20
    data = (
        struct.pack("<HH", 80, 0x8000)
        + directory
        + struct.pack("<HH", 9, 0x8100)
        + brr[2:]
    )
    rom[0x78000 : 0x78000 + len(data)] = data
    return rom
