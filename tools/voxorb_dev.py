"""Framing and serial access for the VoxOrb development CDC tools."""

import secrets

FRAME_START = b"\0VOXORB1 "


class DeviceError(ValueError):
    """The device rejected the command."""


def reply_header(port, command, argument=None):
    # A previous CDC session can leave queued responses on the board.
    token = secrets.token_hex(4).encode("ascii")
    suffix = b"" if argument is None else b" " + argument
    port.write(b"\0" + command + b" " + token + suffix + b"\n")
    marker = FRAME_START + token + b" "
    if not port.read_until(marker, 16384).endswith(marker):
        raise ValueError("No reply from VoxOrb dev firmware")

    header = port.read_until(size=64)
    if header.startswith(b"ERROR ") and header.endswith(b"\n"):
        raise DeviceError(header[6:-1].decode("ascii", errors="replace"))
    return header


def open_port(device, timeout=20):
    try:
        import serial
    except ImportError as error:
        raise ValueError("pyserial is required (included in the ESP-IDF Python environment)") from error

    return serial.Serial(device, 115200, timeout=timeout, write_timeout=min(timeout, 2), exclusive=True)
