#!/usr/bin/env python3
"""Restart a VoxOrb development board and confirm that it booted again."""

import argparse
from pathlib import Path
import time

if __package__:
    from .voxorb_dev import DeviceError, open_port, reply_header
    from .voxorb_state import read_state
else:
    from voxorb_dev import DeviceError, open_port, reply_header
    from voxorb_state import read_state

RESTART_TIMEOUT = 20
VOXORB_USB_ID = (0x303A, 0x564F)


def read_boot(port):
    state = read_state(port)
    firmware = state.get("firmware")
    if state["schema_version"] != 1 or not isinstance(firmware, dict):
        raise ValueError("Unsupported VoxOrb state schema for restart")

    boot_id = firmware.get("boot_id")
    version = firmware.get("version")
    if type(boot_id) is not int or not 0 <= boot_id <= 0xffffffff or not isinstance(version, str):
        raise ValueError("Invalid VoxOrb boot identity")
    return boot_id, version


def restart_device(port_path, connect, list_ports):
    device = str(Path(port_path).resolve())
    ports = [port for port in list_ports() if (port.vid, port.pid) == VOXORB_USB_ID]
    usb_serial = next((port.serial_number for port in ports if port.device == device), None)
    if not usb_serial or sum(port.serial_number == usb_serial for port in ports) != 1:
        raise ValueError(f"Could not identify a unique VoxOrb USB serial for {port_path}")

    with connect(device, timeout=2) as port:
        boot_id, _ = read_boot(port)
        try:
            reply_header(port, b"restart")
        except DeviceError:
            raise
        except (OSError, ValueError):
            # The board can drop the link before the host reads the ACK.
            pass

    deadline = time.monotonic() + RESTART_TIMEOUT
    while time.monotonic() < deadline:
        matches = [port.device for port in list_ports()
                   if (port.vid, port.pid) == VOXORB_USB_ID and port.serial_number == usb_serial]
        if len(matches) == 1:
            try:
                timeout = min(0.5, max(0, deadline - time.monotonic()) / 3)
                with connect(matches[0], timeout=timeout) as port:
                    new_id, version = read_boot(port)
                if new_id != boot_id and time.monotonic() < deadline:
                    return usb_serial, version, boot_id, new_id
            except (OSError, ValueError):
                pass
        time.sleep(min(0.2, max(0, deadline - time.monotonic())))
    raise ValueError(f"Restart could not be confirmed for VoxOrb {usb_serial}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="VoxOrb CDC device, e.g. /dev/ttyACM0")
    args = parser.parse_args()
    try:
        from serial.tools import list_ports
    except ImportError:
        parser.exit(1, "voxorb: pyserial is required (included in the ESP-IDF Python environment)\n")

    try:
        usb_serial, version, previous, current = restart_device(args.port, open_port, list_ports.comports)
        print(f"Restart confirmed. VoxOrb {usb_serial} is running {version} (boot {previous} → {current}).")
    except (OSError, ValueError) as error:
        parser.exit(1, f"voxorb: {error}\n")


if __name__ == "__main__":
    main()
