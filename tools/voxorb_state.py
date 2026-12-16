#!/usr/bin/env python3
"""Read one JSON snapshot from a VoxOrb development board over USB CDC."""

import argparse
import json
import re

if __package__:
    from .voxorb_dev import open_port, reply_header
else:
    from voxorb_dev import open_port, reply_header

MAX_STATE_BYTES = 8192


def read_state(port):
    header = reply_header(port, b"state")
    match = re.fullmatch(rb"STATE ([1-9][0-9]{0,3})\n", header)
    if not match or int(match[1]) > MAX_STATE_BYTES:
        raise ValueError("Invalid VoxOrb state header")

    length = int(match[1])
    payload = port.read(length)
    if len(payload) != length:
        raise ValueError("Incomplete VoxOrb state")

    state = json.loads(payload)
    if not isinstance(state, dict) or type(state.get("schema_version")) is not int:
        raise ValueError("Invalid VoxOrb state schema")
    return state


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="VoxOrb CDC device, e.g. /dev/ttyACM0")
    args = parser.parse_args()
    try:
        with open_port(args.port) as port:
            state = read_state(port)
        print(json.dumps(state, ensure_ascii=False))
    except (OSError, ValueError) as error:
        parser.exit(1, f"voxorb: {error}\n")


if __name__ == "__main__":
    main()
