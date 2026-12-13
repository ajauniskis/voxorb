#!/usr/bin/env python3
"""Run the 60-second VoxOrb ALSA board comparison and emit a JSON report."""

import argparse
from collections import deque
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import math
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import wave

RATE = 48000
SECONDS = 60
TONE_HZ = 750
MUTE_WINDOWS = (
    (6, 12, "touch"),
    (18, 24, "touch"),
    (29, 35, "host"),
    (41, 47, "host"),
)
COUNTERS = re.compile(rb"underrun=(\d+) overrun=(\d+)")


def usb_address():
    return subprocess.run(
        ["lsusb", "-d", "303a:564f"], capture_output=True, text=True, timeout=2
    ).stdout.strip()


def write_tone(path):
    cycle = [round(3276 * math.sin(2 * math.pi * TONE_HZ * i / RATE))
             for i in range(RATE // TONE_HZ)]
    with wave.open(str(path), "wb") as track:
        track.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        track.writeframes(struct.pack(f"<{len(cycle)}h", *cycle) * ((SECONDS + 8) * TONE_HZ))


def set_host_mute(muted):
    subprocess.run(
        ["amixer", "-c", "VoxOrb", "cset", "numid=3", "off" if muted else "on"],
        stdout=subprocess.DEVNULL, check=True, timeout=2,
    )


def measure_pcm(pcm):
    if len(pcm) % 2:
        raise ValueError("ALSA returned a partial S16_LE frame")
    frames = len(pcm) // 2
    peak = zero_count = 0
    runs = []
    for i, (sample,) in enumerate(struct.iter_unpack("<h", pcm)):
        peak = max(peak, abs(sample))
        if sample == 0:
            zero_count += 1
        else:
            if zero_count >= RATE // 100:
                runs.append((i - zero_count, i))
            zero_count = 0
    if zero_count >= RATE // 100:
        runs.append((frames - zero_count, frames))
    return frames, peak, runs


def check_mute_runs(runs, cues):
    seconds = [(start / RATE, end / RATE) for start, end in runs
               if not (start == 0 and end <= RATE // 50)]
    if len(seconds) != len(cues) // 2:
        return ["Unexpected number of exact-zero runs of at least 10 ms"]
    for (start, end), (on_time, source, _), (off_time, _, _) in zip(
            seconds, cues[::2], cues[1::2]):
        # A physical cue allows time for the operator to react. Host intervals
        # allow for a USB buffer and for ALSA and the host clock to start apart.
        tolerance = 2 if source == "touch" else 0.025
        if abs(start - on_time) > tolerance or abs(end - off_time) > tolerance:
            return [f"Exact-zero run {start:.3f}–{end:.3f}s missed its {source} cues"]
    return []


def record(port, address, candidate):
    schedule = deque((when, source, mute)
                     for on, off, source in MUTE_WINDOWS
                     for when, mute in ((on, True), (off, False))) if candidate else deque()
    usb = [(0, address)]
    counters = []
    cues = []
    serial_buffer = b""
    command = ["arecord", "-q", "-D", "hw:VoxOrb,0", "-f", "S16_LE", "-r", str(RATE),
               "-c", "1", "-d", str(SECONDS), "-t", "raw"]
    started = time.monotonic()
    with (subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE) as recorder,
          ThreadPoolExecutor(max_workers=1) as pool):
        capture = pool.submit(recorder.communicate, timeout=SECONDS + 10)
        print("Recording started", file=sys.stderr, flush=True)
        try:
            while not capture.done():
                elapsed = time.monotonic() - started
                if schedule and elapsed >= schedule[0][0]:
                    _, source, mute = schedule.popleft()
                    action = "mute" if mute else "unmute"
                    if source == "host":
                        set_host_mute(mute)
                    elapsed = time.monotonic() - started
                    print(f"{elapsed:.2f}s {source}: {action} now", file=sys.stderr, flush=True)
                    cues.append((elapsed, source, action))
                if elapsed >= usb[-1][0] + 1:
                    usb.append((elapsed, usb_address()))
                serial_buffer += port.read(port.in_waiting or 1)
                *lines, serial_buffer = serial_buffer.split(b"\n")
                for line in lines:
                    if match := COUNTERS.search(line):
                        counters.append((time.monotonic() - started, *map(int, match.groups())))
            pcm, alsa_stderr = capture.result()
            usb.append((time.monotonic() - started, usb_address()))
        finally:
            if recorder.poll() is None:
                recorder.kill()

    frames, peak, runs = measure_pcm(pcm)
    delta = [counters[-1][i] - counters[0][i] for i in (1, 2)] if len(counters) >= 2 else None
    issues = check_mute_runs(runs, cues)
    if schedule or recorder.returncode or alsa_stderr.strip() or frames != RATE * SECONDS or not peak:
        issues.append("ALSA reported a problem, recording length was wrong, or audio stayed silent")
    if any(seen != address for _, seen in usb):
        issues.append("USB disconnected or changed address")
    if delta is None or min(delta) < 0:
        issues.append("Missing or reset in-stream firmware counters")
    return {
        "mode": "candidate" if candidate else "baseline",
        "frames": frames,
        "peak": peak,
        "alsa_stderr": alsa_stderr.decode(errors="replace").strip(),
        "zero_runs_seconds": [[round(start / RATE, 4), round(end / RATE, 4)] for start, end in runs],
        "cues_seconds_source_action": cues,
        "counter_samples_seconds_underrun_overrun": counters,
        "counter_delta_underrun_overrun": delta,
        "usb_polls": len(usb),
        "usb_addresses": sorted({seen for _, seen in usb}),
        "issues": issues,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("baseline", "candidate"))
    parser.add_argument("--port", required=True, help="VoxOrb dev CDC device")
    parser.add_argument("--baseline-report", type=Path, help="JSON report to compare against")
    args = parser.parse_args()
    candidate = args.mode == "candidate"
    if candidate != (args.baseline_report is not None):
        parser.error("--baseline-report is required for candidate mode only")
    for command in ("lsusb", "arecord", "pw-play", *(("amixer",) if candidate else ())):
        if not shutil.which(command):
            parser.exit(1, f"voxorb: missing {command}\n")

    try:
        import serial
    except ImportError:
        parser.exit(1, "voxorb: activate the ESP-IDF Python environment for pyserial\n")

    try:
        if candidate:
            baseline = json.loads(args.baseline_report.read_text())
            delta = baseline["counter_delta_underrun_overrun"]
            if baseline["mode"] != "baseline" or baseline["issues"] or len(delta) != 2:
                raise ValueError("comparison requires a passing baseline report")
        address = usb_address()
        if len(address.splitlines()) != 1:
            raise ValueError("connect exactly one VoxOrb")
        with serial.Serial(args.port, 115200, timeout=0.1, exclusive=True) as port:
            with tempfile.TemporaryDirectory() as directory:
                tone = Path(directory) / "tone.wav"
                write_tone(tone)
                with subprocess.Popen(["pw-play", str(tone)], stdout=subprocess.DEVNULL) as player:
                    try:
                        time.sleep(2)
                        if player.poll() is not None:
                            raise ValueError("the test tone did not start")
                        report = record(port, address, candidate)
                    finally:
                        player.terminate()
                        if candidate:
                            try:
                                set_host_mute(False)
                            except subprocess.SubprocessError as error:
                                print(f"voxorb: could not restore host mute: {error}", file=sys.stderr)
        measured = report["counter_delta_underrun_overrun"]
        if candidate and measured is not None and any(new > old for new, old in zip(measured, delta)):
            report["issues"].append("In-stream underrun or overrun growth exceeded baseline")
        print(json.dumps(report, indent=2))
        return 1 if report["issues"] else 0
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
        parser.exit(1, f"voxorb: {error}\n")


if __name__ == "__main__":
    sys.exit(main())
