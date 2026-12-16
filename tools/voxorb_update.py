#!/usr/bin/env python3
"""Update a VoxOrb from Linux over its dedicated USB interface."""

import argparse
from dataclasses import dataclass
import errno
from pathlib import Path
import re
import struct
import sys
import time


VID, PID = 0x303A, 0x564F
UPDATE_OUT, UPDATE_IN = 0x04, 0x84
STATUS, BEGIN, WRITE, FINISH, ACTIVATE = range(1, 6)
OTA_PENDING_VERIFY, OTA_VALID, OTA_INVALID, OTA_ABORTED = 1, 2, 3, 4
OTA_UNDEFINED = 255
HEADER = struct.Struct("<BBH")
STATUS_REPLY = struct.Struct("<5B3xII32s32s32s")
# shortcut: 1 KiB chunks avoid checksum failures seen on hardware with 4 KiB writes.
CHUNK_SIZE = 1024
RECONNECT_SECONDS = 40
ERRORS = {
    1: "Unexpected updater request. Wait a few seconds and retry from byte zero.",
    2: "Invalid image size. Check that the standalone app fits the OTA slot.",
    3: "The board could not write, verify, or select the OTA slot. Retry or use BOOT recovery.",
    4: "Image validation failed. Use an intact VoxOrb app for the ESP32-S3. "
       "Release firmware requires an app signed with the provisioned release key.",
    5: "The board is still checking startup or has no inactive slot. Retry after startup, "
       "or use BOOT to install the OTA layout.",
}


class UpdateError(Exception):
    pass


def app_string(data):
    return data.split(b"\0", 1)[0].decode("ascii", errors="replace")


def read_app(path):
    image = path.read_bytes()
    if (image[32:36] != b"\x32\x54\xcd\xab"
            and image[0x8000:0x8002] == b"\xaa\x50"
            and image[0x10000:0x10001] == b"\xe9"):
        raise UpdateError("This is a merged BOOT image. Choose the standalone app binary for USB updates.")
    if (len(image) < 288 or image[0] != 0xE9 or image[12:14] != b"\x09\x00"
            or image[23] != 1 or image[32:36] != b"\x32\x54\xcd\xab"
            or image[80:112].split(b"\0", 1)[0] != b"voxorb"):
        raise UpdateError("Choose a standalone VoxOrb ESP32-S3 app binary.")
    if image[288:296] != b"VOXOTA01":
        raise UpdateError("This app has no compatible USB update support. Choose an OTA-capable VoxOrb app.")
    return image, app_string(image[48:80]), image[176:208]


@dataclass(frozen=True)
class BootStatus:
    requires_signature: bool
    slot: int
    state: int
    other_state: int
    slot_size: int
    boot_id: int
    version: str
    sha: bytes
    other_sha: bytes


def find_boards(usb):
    return list(usb.core.find(find_all=True, idVendor=VID, idProduct=PID))


def update_interface(device):
    return next(
        (interface for interface in device.get_active_configuration()
         if (interface.bInterfaceClass, interface.bInterfaceSubClass,
             interface.bInterfaceProtocol) == (0xFF, 0x56, 1)),
        None,
    )


class UpdateLink:
    def __init__(self, usb, board):
        self.usb = usb
        self.board = board

    def __enter__(self):
        interface = update_interface(self.board)
        if interface is None:
            raise UpdateError("This VoxOrb has no USB updater. Install the merged BOOT image first.")
        endpoints = {endpoint.bEndpointAddress for endpoint in interface
                     if endpoint.bmAttributes & 3 == 2}
        if endpoints != {UPDATE_OUT, UPDATE_IN}:
            raise UpdateError("Unexpected update endpoints. Use the uploader supplied with the firmware.")
        self.usb.util.claim_interface(self.board, interface.bInterfaceNumber)
        return self

    def __exit__(self, *exc):
        self.usb.util.dispose_resources(self.board)

    def drain_stale_replies(self):
        # A previous uploader may have stopped before reading its last reply.
        for _ in range(4):
            try:
                self.board.read(UPDATE_IN, 128, timeout=150)
            except self.usb.core.USBTimeoutError:
                return

    def request(self, command, payload=b"", timeout=8000):
        frame = HEADER.pack(command, 0, len(payload)) + payload
        if self.board.write(UPDATE_OUT, frame, timeout=timeout) != len(frame):
            raise UpdateError("Incomplete USB write. Wait a few seconds and retry from byte zero.")
        reply = bytes(self.board.read(UPDATE_IN, 128, timeout=timeout))
        if len(reply) < HEADER.size:
            raise UpdateError("Incomplete USB response. Retry the upload.")
        echoed, result, size = HEADER.unpack_from(reply)
        if echoed != command or size != len(reply) - HEADER.size:
            raise UpdateError("Unexpected USB response. Wait a few seconds and retry the upload.")
        if result:
            raise UpdateError(ERRORS.get(result, f"Firmware rejected the request (error {result})."))
        return reply[HEADER.size:]

    def status(self):
        reply = self.request(STATUS, timeout=1000)
        if len(reply) != STATUS_REPLY.size or reply[0] != 1:
            raise UpdateError("Unsupported updater protocol. Use the uploader supplied with the firmware.")
        _, signed, slot, state, other, limit, boot_id, version, sha, other_sha = STATUS_REPLY.unpack(reply)
        return BootStatus(bool(signed), slot, state, other, limit, boot_id, app_string(version), sha, other_sha)


def select_board(usb, serial):
    boards = find_boards(usb)
    if not boards:
        raise UpdateError("No VoxOrb found. Check the USB data cable and that VoxOrb is running.")
    if serial is None:
        if len(boards) != 1:
            serials = ", ".join(str(board.serial_number) for board in boards)
            raise UpdateError(f"Multiple VoxOrbs found ({serials}). Select one using --serial.")
        return boards[0]
    matching = [board for board in boards if board.serial_number == serial]
    if len(matching) != 1:
        raise UpdateError(f"Expected one VoxOrb with serial {serial}, found {len(matching)}.")
    return matching[0]


def version_tuple(version):
    if re.fullmatch(r"(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)", version):
        return tuple(int(part) for part in version.split("."))
    raise UpdateError(f"Unrecognized release version {version!r}. Use a packaged VoxOrb release.")


def confirm_boot(usb, serial, before, expected_sha, version, activation_acknowledged):
    deadline = time.monotonic() + RECONNECT_SECONDS
    while time.monotonic() < deadline:
        for board in find_boards(usb):
            try:
                if board.serial_number != serial:
                    continue
                with UpdateLink(usb, board) as update:
                    current = update.status()
            except (usb.core.USBError, UpdateError, ValueError):
                continue

            if current.boot_id == before.boot_id:
                continue
            if (current.slot != before.slot and current.state == OTA_VALID
                    and current.sha == expected_sha):
                print(f"Boot confirmed. VoxOrb {serial} is running {version}.", flush=True)
                return 0
            # The bootloader can mark the candidate pending before it fails to load it.
            # Without an ACK, unchanged OTA metadata could predate this upload.
            if (current.slot == before.slot and current.sha == before.sha and current.other_sha == expected_sha
                    and current.other_state in (OTA_PENDING_VERIFY, OTA_INVALID, OTA_ABORTED)
                    and (activation_acknowledged or current.other_state != before.other_state)):
                print(f"VoxOrb {serial} rolled back to {current.version}.", file=sys.stderr, flush=True)
                return 3
        time.sleep(0.5)
    print(f"Boot outcome could not be confirmed for VoxOrb {serial}.", file=sys.stderr, flush=True)
    return 4


def upload_app(usb, args, image, version, expected_sha):
    board = select_board(usb, args.serial)
    serial = board.serial_number
    if not serial:
        raise UpdateError("VoxOrb has no USB serial, so its boot result could not be tracked.")
    with UpdateLink(usb, board) as update:
        update.drain_stale_replies()
        current = update.status()
        if len(image) > current.slot_size:
            raise UpdateError(f"The {len(image)}-byte image cannot fit the {current.slot_size}-byte inactive slot.")
        if (current.requires_signature and version_tuple(version) < version_tuple(current.version)
                and not args.allow_downgrade):
            raise UpdateError(f"Downgrade from {current.version} to {version} requires --allow-downgrade.")

        if current.state == OTA_UNDEFINED:
            print("Warning: the running firmware reports undefined OTA state. If rollback is disabled "
                  "in that firmware, the next boot may not be confirmable. Check the installed "
                  "bootloader and firmware configuration before updating.", file=sys.stderr, flush=True)

        print("Recording can have gaps during the update. VoxOrb will disconnect at reboot.", flush=True)
        print(f"Uploading {version} to VoxOrb {serial}.", flush=True)
        update.request(BEGIN, struct.pack("<I", len(image)))
        next_progress = 0
        for offset in range(0, len(image), CHUNK_SIZE):
            chunk = image[offset:offset + CHUNK_SIZE]
            update.request(WRITE, chunk)
            sent = offset + len(chunk)
            percent = sent * 100 // len(image)
            if percent >= next_progress or sent == len(image):
                print(f"Uploaded {sent}/{len(image)} bytes ({percent}%).", flush=True)
                next_progress = percent + 10
        update.request(FINISH)
        print("Image accepted by VoxOrb. Activating and waiting for reboot.", flush=True)
        activation_acknowledged = False
        try:
            update.request(ACTIVATE)
            activation_acknowledged = True
        except usb.core.USBError:
            # The USB session can end before the activation reply reaches the host.
            pass
    return confirm_boot(usb, serial, current, expected_sha, version, activation_acknowledged)


def run_usb(args, app):
    try:
        import usb.core
        import usb.util
    except ImportError as error:
        raise UpdateError("Install PyUSB and libusb using the Linux setup in INSTALL.md.") from error

    try:
        if args.command == "list":
            boards = find_boards(usb)
            for board in boards:
                serial = board.serial_number or "(no serial)"
                mode = "USB updater" if update_interface(board) is not None else "BOOT install required"
                print(f"{serial}\t{mode}")
            return 0
        return upload_app(usb, args, *app)
    except usb.core.NoBackendError as error:
        raise UpdateError("Install the system libusb 1.0 library using the Linux setup in INSTALL.md.") from error
    except usb.core.USBError as error:
        if error.errno == errno.EACCES:
            raise UpdateError("USB access denied. Install the VoxOrb udev rule and reconnect the board.") from error
        if error.errno == errno.EBUSY:
            raise UpdateError("The updater interface is in use. Close the other updater and try again.") from error
        raise UpdateError(f"USB transfer failed ({error}). Check the cable and retry from byte zero.") from error
    except ValueError as error:
        raise UpdateError(f"Could not read the USB descriptor ({error}). Check the VoxOrb udev permissions.") from error


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("list", help="list connected VoxOrbs")
    upload = commands.add_parser("upload", help="upload a standalone app binary")
    upload.add_argument("image", type=Path)
    upload.add_argument("--serial", help="select the VoxOrb with this USB serial")
    upload.add_argument("--allow-downgrade", action="store_true", help="allow an older compatible signed release")
    args = parser.parse_args()
    try:
        app = read_app(args.image) if args.command == "upload" else None
        return run_usb(args, app)
    except (OSError, UpdateError) as error:
        print(f"Error: {error}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("Cancelled. If activation started, the boot outcome is unconfirmed.", file=sys.stderr)
        return 130


if __name__ == "__main__":
    sys.exit(main())
