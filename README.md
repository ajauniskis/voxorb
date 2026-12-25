<h1 align="center">VoxOrb</h1>

<p align="center"><strong>Turn a tiny AMOLED board into your Linux USB microphone.</strong></p>

<p align="center">
  <a href="https://github.com/ajauniskis/voxorb/actions/workflows/tests.yml"><img alt="Tests" src="https://github.com/ajauniskis/voxorb/actions/workflows/tests.yml/badge.svg?branch=main"></a>
  <a href="https://github.com/ajauniskis/voxorb/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/ajauniskis/voxorb"></a>
  <img alt="ESP-IDF v5.5.6" src="https://img.shields.io/badge/ESP--IDF-v5.5.6-E7352C">
  <img alt="ESP32-S3" src="https://img.shields.io/badge/chip-ESP32--S3-2B2B2B">
  <img alt="Linux USB audio" src="https://img.shields.io/badge/host-Linux%20USB%20audio-FCC624?logo=linux&logoColor=black">
</p>

<p align="center">
  <img src="docs/voxorb-hero.svg" width="760" alt="VoxOrb’s green on-screen microphone icon surrounded by illustrated audio waveforms">
</p>

<p align="center">
  <a href="INSTALL.md"><strong>Install VoxOrb</strong></a> ·
  <a href="https://github.com/ajauniskis/voxorb/releases/latest"><strong>Latest firmware</strong></a> ·
  <a href="docs/development.md"><strong>Build from source</strong></a> ·
  <a href="https://github.com/ajauniskis/voxorb/milestones"><strong>Roadmap</strong></a>
</p>

---

## What it is

VoxOrb is open firmware for the **Waveshare ESP32-S3-Touch-AMOLED-1.75C**. It presents one 48 kHz, 16-bit mono USB microphone. Raw mode mixes the two built-in microphones. Voice mode runs single-slot noise suppression and still streams 48 kHz mono.

Linux sees a standard USB microphone. ALSA and PipeWire pick it up with no driver to install and no daemon running on your computer. Dictate a note, join a call, or record a clip, then choose **VoxOrb** as your input.

<p align="center">
  <img src="docs/voxorb-states.svg" width="760" alt="Three round VoxOrb screens: a green microphone with side waves for streaming, a gray one for idle, and a red-slashed one for muted">
</p>

## Why it's neat

- **Plug in and it works.** It's a plain USB Audio Class microphone, so there's nothing to install on the host.
- **The screen is the control panel.** Tap the mic to mute. Press PWR and tap an **Indicator** icon to choose Line (default), Sound bars, or Sound wave. Press PWR again to return. VoxOrb remembers your choice across restarts. The battery gauge and Raw/Voice setting work independently of the indicator.
- **Mute from either side.** Tap the board or use the input's mute in Linux sound settings. The two stay in sync.
- **Audible cues.** Mute changes play a short tone.
- **Safe updates over the same cable.** Firmware updates are signed. Each update goes to the spare slot, and if the new build fails to start, the board rolls back to the previous one.
- **Recoverable.** If something goes wrong, the BOOT button puts the board back into download mode for a reflash.

## Get it running

You'll need a Waveshare ESP32-S3-Touch-AMOLED-1.75C, a USB data cable, and a Linux computer.

1. **Flash** the latest boot image from the [release page](https://github.com/ajauniskis/voxorb/releases/latest). The [install guide](INSTALL.md) covers each step, or you can paste its prompt into an agent that can run commands on your machine.
2. **Plug in** the board and choose **VoxOrb** as your input in your sound settings.
3. **Record** a few seconds of speech and play it back.

After that, updates go over the same cable. See [Update over USB on Linux](INSTALL.md#update-over-usb-on-linux).

## Status

Wired microphone streaming works on Linux and has been tested on the rev1.1 board. What's next:

- **Audio quality.** Verify the physical mic channel mapping, then tune noise and gain.
- **USB HID.** Dictation shortcuts and push-to-talk, on the same USB stack as the mic.
- **Settings and polish.** On-device settings saved to NVS, UI refinements, and display power saving.
- **Wireless mode.** Optional, and only after wired audio is solid.

Known limits today:

- It's a mic only. There's no USB speaker or playback path.
- Gain is set to 33 dB plus 12 dB of digital gain. Voice uses WebRTC noise suppression with AGC off; it is not a proven word-accuracy upgrade over Raw.

## Build from source

VoxOrb targets **ESP-IDF v5.5.6** and the official Waveshare BSP 3.0.1. With ESP-IDF set up:

```bash
git clone https://github.com/ajauniskis/voxorb.git
cd voxorb
idf.py build
```

The [development guide](docs/development.md) covers the full toolchain setup, dev builds with serial logs, the QEMU smoke test, and the host-side tests. The [hardware baseline](docs/hardware-baseline.md) has the pin map and the physical test results.

## Help and contributing

Found a bug, or got VoxOrb working on another board? [Open an issue](https://github.com/ajauniskis/voxorb/issues) with your board revision, firmware release, and Linux distribution.

Maintained by [@ajauniskis](https://github.com/ajauniskis).
