#!/usr/bin/env python3
import sys


def hexdump(stream):
    offset = 0
    width = 16
    while True:
        chunk = stream.read(width)
        if not chunk:
            break
        hex_part = " ".join(f"{byte:02X}" for byte in chunk)
        ascii_part = "".join(chr(byte) if 32 <= byte < 127 else "." for byte in chunk)
        print(f"{offset:08X}  {hex_part:<47}  {ascii_part}")
        sys.stdout.flush()
        offset += len(chunk)


if __name__ == "__main__":
    hexdump(sys.stdin.buffer)
