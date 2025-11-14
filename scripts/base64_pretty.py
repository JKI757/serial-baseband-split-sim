#!/usr/bin/env python3
import base64
import sys


def hexdump(label: str, data: bytes, offset: int):
    for i in range(0, len(data), 16):
        chunk = data[i : i + 16]
        hex_part = " ".join(f"{byte:02X}" for byte in chunk)
        ascii_part = "".join(chr(byte) if 32 <= byte < 127 else "." for byte in chunk)
        print(f"{label} {offset + i:08X}  {hex_part:<47}  {ascii_part}")


def main():
    offset = 0
    for raw_line in sys.stdin:
        line = raw_line.strip()
        if not line:
            continue
        if " " in line:
            label, b64 = line.split(" ", 1)
        else:
            label, b64 = "", line
        try:
            payload = base64.b64decode(b64, validate=True)
        except base64.binascii.Error:
            continue
        hexdump(label, payload, offset)
        offset += len(payload)


if __name__ == "__main__":
    main()
