"""Check microphone stream start, stop, and reopen without saving audio."""

import argparse
import os
import subprocess
import tempfile
import time

if __package__:
    from .voxorb_dev import open_port
    from .voxorb_state import read_state
else:
    from voxorb_dev import open_port
    from voxorb_state import read_state


RATE = 48000
SECONDS = 5


def usb_address():
    result = subprocess.run(
        ["lsusb", "-d", "303a:564f"], capture_output=True, text=True, timeout=3,
    )
    devices = result.stdout.splitlines()
    if result.returncode or len(devices) != 1:
        raise ValueError(f"Expected one VoxOrb on USB, found {len(devices)}")
    return devices[0]


def snapshot(port, stage, expected_streaming):
    with open_port(port, timeout=2) as serial:
        state = read_state(serial)
    audio = state["audio"]
    if not state["usb"]["ready"] or not audio["microphone_ready"]:
        raise ValueError(f"{stage}: USB or microphone is unavailable")
    if audio["streaming"] != expected_streaming:
        raise ValueError(f"{stage}: expected streaming={expected_streaming}, got {audio['streaming']}")
    print(f"{stage} streaming={audio['streaming']} muted={audio['muted']} "
          f"meter_generation={audio['peak_generation']}", flush=True)
    return state


def capture(port, stage):
    command = ["arecord", "-q", "-D", "hw:CARD=VoxOrb,DEV=0", "-f", "S16_LE",
               "-r", str(RATE), "-c", "1", "-d", str(SECONDS), "-t", "raw"]
    with tempfile.TemporaryFile() as output:
        with subprocess.Popen(command, stdout=output) as recording:
            try:
                time.sleep(1)
                state = snapshot(port, stage, True)
                status = recording.wait(timeout=SECONDS + 3)
                if status:
                    raise ValueError(f"{stage}: arecord exited with status {status}")
            finally:
                if recording.poll() is None:
                    recording.kill()
        count = os.fstat(output.fileno()).st_size
    expected = SECONDS * RATE * 2
    if count != expected:
        raise ValueError(f"{stage}: expected {expected} PCM bytes, got {count}")
    print(f"{stage} ALSA returned {count} PCM bytes", flush=True)
    return state


def check_stream(port):
    address = usb_address()
    idle = snapshot(port, "idle", False)
    first = capture(port, "first capture")
    # Streaming activity expires 500 ms after the last USB audio pull.
    time.sleep(1)
    stopped = snapshot(port, "stopped", False)
    second = capture(port, "reopened capture")
    if any(state["firmware"]["boot_id"] != idle["firmware"]["boot_id"]
           for state in (first, stopped, second)) or usb_address() != address:
        raise ValueError("VoxOrb rebooted or changed USB address during capture")
    if second["audio"]["peak_generation"] == first["audio"]["peak_generation"]:
        raise ValueError("Reopened capture did not start a new meter generation")
    print(f"VoxOrb {idle['firmware']['version']} kept its USB address and boot ID.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="VoxOrb dev CDC device")
    args = parser.parse_args()
    try:
        check_stream(args.port)
    except (OSError, ValueError, KeyError, subprocess.TimeoutExpired) as error:
        parser.exit(1, f"voxorb stream: {error}\n")


if __name__ == "__main__":
    main()
