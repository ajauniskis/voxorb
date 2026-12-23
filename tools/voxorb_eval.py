#!/usr/bin/env python3
"""Record, derive, replay, and score the VoxOrb raw-audio evaluation corpus."""

import argparse
from difflib import SequenceMatcher
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import wave

RATE = 48000
AFE_RATE = 16000
CONFIGS = ("s0-ns", "s0-ns-agc", "s1-ns", "s1-ns-agc", "mm-se", "mm-se-agc")
MAX_SECONDS = 30


def read_wav(path):
    with wave.open(str(path), "rb") as wav:
        channels, width, rate, frames = wav.getnchannels(), wav.getsampwidth(), wav.getframerate(), wav.getnframes()
        if width != 2:
            raise ValueError(f"{path} is not signed 16-bit PCM")
        pcm = wav.readframes(frames)
    samples = list(struct.unpack("<" + "h" * (len(pcm) // 2), pcm))
    if channels == 1:
        ordered = [(sample,) for sample in samples]
    elif channels == 2:
        ordered = list(zip(samples[0::2], samples[1::2]))
    else:
        raise ValueError(f"{path} has {channels} channels")
    return {"channels": channels, "rate": rate, "frames": frames, "samples": ordered}


def inspect_wav(path, seconds=None):
    info = read_wav(path)
    if info["channels"] != 2:
        raise ValueError("diagnostic WAV must contain two PCM slots")
    if info["rate"] != RATE:
        raise ValueError("diagnostic WAV must be 48000 Hz")
    if seconds is not None and info["frames"] != seconds * RATE:
        raise ValueError(f"diagnostic WAV has {info['frames']} frames, expected {seconds * RATE}")
    info["slot0"] = [frame[0] for frame in info["samples"]]
    info["slot1"] = [frame[1] for frame in info["samples"]]
    return info


def write_wav(path, channels, frames, rate=RATE):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(channels)
        wav.setsampwidth(2)
        wav.setframerate(rate)
        if channels == 1:
            wav.writeframes(struct.pack("<" + "h" * len(frames), *frames))
        else:
            wav.writeframes(b"".join(struct.pack("<hh", *frame) for frame in frames))


def saturate(value):
    return 32767 if value > 32767 else -32768 if value < -32768 else int(value)


def mono_reference(frames):
    mixed = []
    for slot0, slot1 in frames:
        mixed.append(saturate((((slot0 + slot1) // 2) if (slot0 + slot1) >= 0
                               else -((-(slot0 + slot1)) // 2)) * 4))
    return mixed


def rms(samples):
    if not samples:
        return 0.0
    return math.sqrt(sum(sample * sample for sample in samples) / len(samples))


def mapping_result(quiet, tone, intended):
    gains = []
    for index in (0, 1):
        if quiet[index] <= 0 or tone[index] <= 0:
            gains.append(float("-inf"))
        else:
            gains.append(20 * math.log10(tone[index] / quiet[index]))
    other = 1 - intended
    separation = gains[intended] - gains[other]
    status = "mapped" if separation >= 6 else "inconclusive"
    return {"gains_db": gains, "separation_db": separation, "status": status, "intended": intended}


def words(text):
    return [part for part in "".join(ch.lower() if ch.isalnum() else " " for ch in text).split() if part]


def score_transcript(reference, hypothesis):
    expected, actual = words(reference), words(hypothesis)
    matcher = SequenceMatcher(a=expected, b=actual)
    correct = sum(block.size for block in matcher.get_matching_blocks())
    return {"correct": correct, "total": len(expected), "reference": expected, "hypothesis": actual}


def level_match(clips):
    levels = [rms(clip) for clip in clips]
    target = min((level for level in levels if level > 0), default=0)
    matched = []
    for clip, level in zip(clips, levels):
        scale = 0 if level == 0 else target / level
        matched.append([saturate(round(sample * scale)) for sample in clip])
    return matched


def downsample_48k_to_16k(frames):
    out = []
    for index in range(0, len(frames) - 2, 3):
        group = frames[index:index + 3]
        out.append(tuple(sum(frame[slot] for frame in group) // 3 for slot in range(len(group[0]))))
    return out


def measure_samples(samples):
    peak = max((abs(sample) for sample in samples), default=0)
    clipped = sum(1 for sample in samples if sample in (-32768, 32767))
    return {"rms": rms(samples), "peak": peak, "clipped": clipped, "frames": len(samples)}


def capture_counters(port):
    if __package__:
        from .voxorb_dev import open_port
        from .voxorb_state import read_state
    else:
        from voxorb_dev import open_port
        from voxorb_state import read_state
    with open_port(port) as serial:
        audio = read_state(serial)["audio"]
    return {"underrun_frames": audio["underrun_frames"], "overrun_frames": audio["overrun_frames"],
            "read_failures": audio["read_failures"]}


def record(path, seconds, channels, port=None):
    if seconds < 1 or seconds > MAX_SECONDS:
        raise ValueError("record duration must be 1 to 30 seconds")
    before = capture_counters(port) if port else None
    command = ["arecord", "-q", "-D", "hw:CARD=VoxOrb,DEV=0", "-f", "S16_LE",
               "-r", str(RATE), "-c", str(channels), "-d", str(seconds), str(path)]
    subprocess.run(command, check=True)
    after = capture_counters(port) if port else None
    if channels == 2:
        info = inspect_wav(path, seconds)
        info["slot0_rms"] = rms(info["slot0"])
        info["slot1_rms"] = rms(info["slot1"])
    else:
        info = read_wav(path)
        if info["channels"] != 1 or info["rate"] != RATE or info["frames"] != seconds * RATE:
            raise ValueError("normal firmware must present a 48 kHz mono microphone")
    if before and after:
        info["underrun_frames"] = after["underrun_frames"] - before["underrun_frames"]
        info["overrun_frames"] = after["overrun_frames"] - before["overrun_frames"]
        info["read_failures"] = after["read_failures"] - before["read_failures"]
    return info


def derive(stereo_path, out_dir):
    info = inspect_wav(stereo_path)
    out_dir = Path(out_dir)
    write_wav(out_dir / "slot0.wav", 1, info["slot0"])
    write_wav(out_dir / "slot1.wav", 1, info["slot1"])
    write_wav(out_dir / "mono.wav", 1, mono_reference(info["samples"]))
    return {"frames": info["frames"], "outputs": ["slot0.wav", "slot1.wav", "mono.wav"]}


def replay(port, wav_path, config, out_path):
    if config not in CONFIGS:
        raise ValueError(f"unknown ESP-SR config {config}")
    info = inspect_wav(wav_path)
    if info["frames"] > RATE * MAX_SECONDS:
        raise ValueError("replay takes are limited to 30 seconds")
    payload = b"".join(struct.pack("<hh", *frame) for frame in info["samples"])
    if __package__:
        from .voxorb_dev import open_port, reply_header
    else:
        from voxorb_dev import open_port, reply_header
    with open_port(port, timeout=60) as serial:
        serial.write_timeout = 60
        header = reply_header(serial, b"replay", f"{config} {info['frames']}".encode("ascii"))
        if not header.startswith(b"READY "):
            raise ValueError(header.decode("ascii", errors="replace").strip())
        serial.write(payload)
        serial.flush()
        result = serial.read_until(b"\n", 64)
        if not result.startswith(b"PCM "):
            raise ValueError(result.decode("ascii", errors="replace").strip() or "no ESP-SR output")
        nbytes = int(result.split()[1])
        pcm = serial.read(nbytes)
        if len(pcm) != nbytes:
            raise ValueError("truncated ESP-SR output")
    samples = list(struct.unpack("<" + "h" * (nbytes // 2), pcm))
    write_wav(out_path, 1, samples, rate=AFE_RATE)
    return {"input": str(wav_path), "input_frames": info["frames"], "config": config,
            "frames": len(samples), "rate": AFE_RATE}


def main(argv=None):
    parser = argparse.ArgumentParser(prog="voxorb eval", description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    rec = commands.add_parser("record", help="Record a stereo diagnostic WAV through ALSA")
    rec.add_argument("wav")
    rec.add_argument("--seconds", type=int, default=5)
    rec.add_argument("--channels", type=int, default=2, choices=(1, 2))
    rec.add_argument("--port")
    der = commands.add_parser("derive", help="Write raw-slot and current mono references")
    der.add_argument("wav")
    der.add_argument("out_dir")
    mp = commands.add_parser("map", help="Apply the 6 dB mapping rule to quiet and tone WAVs")
    mp.add_argument("quiet")
    mp.add_argument("tone")
    mp.add_argument("--intended", type=int, choices=(0, 1), required=True)
    rp = commands.add_parser("replay", help="Replay a stereo take through ESP-SR on the board")
    rp.add_argument("wav")
    rp.add_argument("out")
    rp.add_argument("--config", choices=CONFIGS, required=True)
    rp.add_argument("--port")
    sc = commands.add_parser("score", help="Count correct words against a reference transcript")
    sc.add_argument("reference")
    sc.add_argument("hypothesis")
    mt = commands.add_parser("match", help="Write level-matched mono clips for listening")
    mt.add_argument("out_dir")
    mt.add_argument("wavs", nargs="+")
    ms = commands.add_parser("measure", help="Report RMS, peak, and clipped samples")
    ms.add_argument("wav")
    args = parser.parse_args(argv)
    try:
        if args.command == "record":
            info = record(args.wav, args.seconds, args.channels, args.port)
            keys = ["channels", "rate", "frames"] + (["slot0_rms", "slot1_rms"] if args.channels == 2 else [])
            keys += [key for key in ("underrun_frames", "overrun_frames", "read_failures") if key in info]
            print(json.dumps({k: info[k] for k in keys}))
        elif args.command == "derive":
            print(json.dumps(derive(args.wav, args.out_dir)))
        elif args.command == "map":
            quiet, tone = inspect_wav(args.quiet), inspect_wav(args.tone)
            report = mapping_result((rms(quiet["slot0"]), rms(quiet["slot1"])),
                                    (rms(tone["slot0"]), rms(tone["slot1"])), args.intended)
            print(json.dumps(report))
        elif args.command == "replay":
            print(json.dumps(replay(args.port, args.wav, args.config, args.out)))
        elif args.command == "match":
            clips = []
            for wav in args.wavs:
                info = read_wav(wav)
                if info["channels"] != 1:
                    raise ValueError("level matching expects mono clips")
                clips.append([frame[0] for frame in info["samples"]])
            out_dir = Path(args.out_dir)
            written = []
            for index, clip in enumerate(level_match(clips), start=1):
                path = out_dir / f"clip-{index:02d}.wav"
                write_wav(path, 1, clip, rate=read_wav(args.wavs[index - 1])["rate"])
                written.append(str(path))
            print(json.dumps({"clips": written}))
        elif args.command == "measure":
            info = read_wav(args.wav)
            if info["channels"] == 1:
                print(json.dumps(measure_samples([frame[0] for frame in info["samples"]])))
            else:
                stereo = inspect_wav(args.wav)
                print(json.dumps({"slot0": measure_samples(stereo["slot0"]),
                                  "slot1": measure_samples(stereo["slot1"])}))
        else:
            print(json.dumps(score_transcript(Path(args.reference).read_text(),
                                              Path(args.hypothesis).read_text())))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"voxorb eval: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
