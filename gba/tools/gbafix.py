#!/usr/bin/env python3
"""Pad a GBA ROM and fill the header complement checksum (0xBD).
Does not write the Nintendo logo; real hardware needs devkitPro's gbafix for that."""
import sys
def main(path):
    data = bytearray(open(path, "rb").read())
    data.extend(b"\0" * (-len(data) % 4))
    chk = 0
    for b in data[0xA0:0xBD]:
        chk = (chk - b) & 0xFF
    data[0xBD] = (chk - 0x19) & 0xFF
    open(path, "wb").write(data)
if __name__ == "__main__":
    main(sys.argv[1])
