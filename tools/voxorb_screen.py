#!/usr/bin/env python3
"""Capture or tap the VoxOrb development UI, press its PWR key, or read its battery status over USB CDC."""

import argparse
from pathlib import Path
import re
import struct
import zlib

WIDTH = HEIGHT = 466
FRAME_START = b"\0VOXORB1 "
SCREEN_END = FRAME_START + b"END\n"
SCREEN_BYTES = WIDTH * HEIGHT * 2
SCREEN_HEADER = f"SCREEN {WIDTH} {HEIGHT} {SCREEN_BYTES}\n".encode("ascii")


def exchange(port, command):
    port.write(b"\0" + command + b"\n")
    if not port.read_until(FRAME_START, 16384).endswith(FRAME_START):
        raise ValueError("No reply from VoxOrb dev firmware")

    header = port.read_until(size=64)
    if header.startswith(b"ERROR ") and header.endswith(b"\n"):
        raise ValueError(header[6:-1].decode("ascii", errors="replace"))
    if command == b"battery":
        match = re.fullmatch(rb"BATTERY (absent|unavailable|(?:100|[1-9]?[0-9]) (?:charging|idle))\n", header)
        if not match:
            raise ValueError("Invalid VoxOrb battery reply")
        return match[1].decode("ascii")
    if (command.startswith(b"tap ") or command == b"power") and header == b"OK\n":
        return None
    if command != b"screen" or header != SCREEN_HEADER:
        raise ValueError("Invalid VoxOrb reply header")

    pixels = port.read(SCREEN_BYTES)
    if len(pixels) != SCREEN_BYTES or port.read(len(SCREEN_END)) != SCREEN_END:
        raise ValueError("Incomplete VoxOrb screenshot")
    return pixels


def png_chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def encode_png(pixels):
    rgb = bytearray()
    for offset in range(0, len(pixels), WIDTH * 2):
        rgb.append(0)  # PNG scanline filter: none.
        row = pixels[offset:offset + WIDTH * 2]
        for (pixel,) in struct.iter_unpack("<H", row):
            red, green, blue = pixel >> 11, (pixel >> 5) & 63, pixel & 31
            rgb.extend((red * 255 // 31, green * 255 // 63, blue * 255 // 31))

    header = struct.pack(">IIBBBBB", WIDTH, HEIGHT, 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", header)
            + png_chunk(b"IDAT", zlib.compress(rgb)) + png_chunk(b"IEND", b""))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="VoxOrb CDC device, e.g. /dev/ttyACM0")
    commands = parser.add_subparsers(dest="action", required=True)
    commands.add_parser("screen").add_argument("output", type=Path)
    commands.add_parser("battery", help="read the current battery telemetry")
    commands.add_parser("power", help="press the PWR key to toggle the settings page")
    tap = commands.add_parser("tap")
    tap.add_argument("x", type=int)
    tap.add_argument("y", type=int)
    args = parser.parse_args()

    command = args.action.encode("ascii")
    if args.action == "tap":
        if not (0 <= args.x < WIDTH and 0 <= args.y < HEIGHT):
            parser.error(f"tap coordinates must be within {WIDTH} × {HEIGHT}")
        command = f"tap {args.x} {args.y}".encode("ascii")

    try:
        import serial
    except ImportError:
        parser.exit(1, "voxorb: pyserial is required (included in the ESP-IDF Python environment)\n")

    try:
        with serial.Serial(args.port, 115200, timeout=20, write_timeout=2, exclusive=True) as port:
            response = exchange(port, command)
        if args.action == "screen":
            args.output.write_bytes(encode_png(response))
        elif args.action == "battery":
            print(response)
    except (OSError, ValueError) as error:
        parser.exit(1, f"voxorb: {error}\n")


if __name__ == "__main__":
    main()
