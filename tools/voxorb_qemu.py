"""Prepare a temporary flash image and check ESP32-S3 QEMU startup."""

import csv
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib


FLASH_SIZE = 16 * 1024 * 1024
STARTUP_MARKER = "Firmware baseline ready"
CRASH_MARKERS = ("abort() was called", "Guru Meditation", "Rebooting...")


def seed_ota(flash):
    with Path("partitions.csv").open(newline="") as table:
        otadata = next((row for row in csv.reader(table) if row and row[0].strip() == "otadata"), None)
    if otadata is None:
        raise ValueError("No otadata partition in partitions.csv")
    offset, size = (int(field.strip(), 0) for field in otadata[3:5])
    sequence = struct.pack("<I", 1)
    record = struct.pack("<I20sII", 1, b"\xff" * 20, 2, zlib.crc32(sequence, 0xFFFFFFFF))
    with flash.open("r+b") as image:
        image.seek(offset)
        if image.read(size) != b"\xff" * size:
            raise ValueError("QEMU requires an erased otadata partition")
        image.seek(offset)
        image.write(record)


def check_startup(lines, returncode):
    """Return the startup line when firmware stayed up for the smoke window."""
    if returncode != 124:
        raise ValueError(f"QEMU did not stay running (exit {returncode})")
    startup = [line for line in lines if STARTUP_MARKER in line]
    if len(startup) != 1:
        raise ValueError("expected one firmware startup")
    for marker in CRASH_MARKERS:
        if any(marker in line for line in lines):
            raise ValueError(f"firmware crashed ({marker})")
    if sum(1 for line in lines if "rst:" in line) != 1:
        raise ValueError("firmware reset during the smoke window")
    return startup[0]


def smoke(release_image):
    build = Path("build" if release_image else "build-dev")
    log = build / "qemu-smoke.log"
    revision = subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip()
    with tempfile.TemporaryDirectory(prefix="voxorb-qemu-") as directory:
        flash = Path(directory) / "flash.bin"
        if release_image:
            data = release_image.read_bytes()
            if len(data) > FLASH_SIZE:
                raise ValueError("Merged BOOT image exceeds 16 MiB")
            flash.write_bytes(data.ljust(FLASH_SIZE, b"\xff"))
        else:
            subprocess.run(
                [sys.executable, "-m", "esptool", "--chip", "esp32s3", "merge_bin",
                 "--fill-flash-size", "16MB", "--output", str(flash), "@flash_args"],
                cwd=build, check=True,
            )
        seed_ota(flash)
        with log.open("w") as output:
            result = subprocess.run(
                ["timeout", "--kill-after=5s", "30s", "idf.py", "-B", str(build), "qemu",
                 "--flash-file", str(flash), "--qemu-extra-args=-m 8M"],
                stdin=subprocess.DEVNULL, stdout=output, stderr=subprocess.STDOUT,
            )

    lines = log.read_text(errors="replace").splitlines()
    try:
        startup = check_startup(lines, result.returncode)
    except ValueError as error:
        print("\n".join(lines[-20:]), file=sys.stderr)
        raise ValueError(f"QEMU startup check failed: {error}. See {log}") from error
    print(f"Checkout SHA {revision}")
    print(startup)
    print(f"QEMU log {log}")


if __name__ == "__main__":
    try:
        smoke(Path(sys.argv[1]) if len(sys.argv) > 1 else None)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"voxorb qemu: {error}")
