<h1 align="center">VoxOrb</h1>

<p align="center"><strong>A Linux USB microphone with a round touchscreen. Tap to mute. Watch your voice move.</strong></p>

<p align="center">
  <a href="https://github.com/ajauniskis/voxorb/actions/workflows/tests.yml"><img alt="Tests" src="https://github.com/ajauniskis/voxorb/actions/workflows/tests.yml/badge.svg?branch=main"></a>
  <a href="https://github.com/ajauniskis/voxorb/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/ajauniskis/voxorb"></a>
  <img alt="ESP-IDF v5.5.6" src="https://img.shields.io/badge/ESP--IDF-v5.5.6-E7352C">
  <img alt="ESP32-S3" src="https://img.shields.io/badge/chip-ESP32--S3-2B2B2B">
  <img alt="Linux USB audio" src="https://img.shields.io/badge/host-Linux%20USB%20audio-FCC624?logo=linux&logoColor=black">
  <a href="LICENSE"><img alt="MIT license" src="https://img.shields.io/badge/license-MIT-64748b"></a>
</p>

<p align="center">
  <img src="docs/voxorb-hero.svg" width="760" alt="VoxOrb’s green on-screen microphone icon surrounded by illustrated audio waveforms">
</p>

<p align="center">
  <a href="INSTALL.md"><strong>Install VoxOrb</strong></a> ·
  <a href="https://github.com/ajauniskis/voxorb/releases/latest">Download firmware</a> ·
  <a href="#on-device-controls">Controls</a> ·
  <a href="docs/development.md">Build and test</a>
</p>

**Dictate a thought. Jump on a call. Record a quick idea.**

VoxOrb puts a tiny USB microphone on your desk with a round AMOLED touchscreen that brings your voice to life. See your audio levels, switch between recording modes, and control your mic with a tap.

VoxOrb is open-source firmware that turns the **Waveshare ESP32-S3-Touch-AMOLED-1.75C** into a **48 kHz, 16-bit mono** USB microphone for Linux.

## Why VoxOrb?

- **Plug in and talk.** ALSA and PipeWire pick it up without extra drivers or a companion app.
- **Mute from either side.** Tap the mic or use Linux sound settings. Both stay in sync.
- **See when an app is listening.** Side waves show an active stream, even while muted.
- **Cut background noise.** Switch to Voice mid-call for on-device noise suppression.
- **Update with confidence.** VoxOrb verifies signed updates and rolls back if startup fails.

<p align="center">
  <img src="docs/voxorb-states.svg" width="760" alt="Three round VoxOrb screens: a green microphone with side waves for streaming, a gray one for idle, and a red-slashed one for muted">
</p>

## Get it running

Grab your Waveshare board, a USB **data** cable, and a Linux computer.

1. **Install with your agent.** Paste the prompt from the [install guide](INSTALL.md) into an agent that can run commands on your computer. Prefer to flash it yourself? The guide covers that too.
2. **Plug it back in.** Release **BOOT**, reconnect the board, and choose **VoxOrb** as your input in Linux sound settings.
3. **Say hello.** [Record five seconds](INSTALL.md#5-test-the-microphone) and play it back through your speakers or headphones.

From then on, [firmware updates](INSTALL.md#update-over-usb-on-linux) go over the same USB cable you use to record.

## On-device controls

Press **PWR** to open or close Settings. VoxOrb remembers your choices.

| Setting | Options |
| --- | --- |
| **Mode** | **Raw** averages both mics. **Voice** uses one mic with WebRTC noise suppression. |
| **Indicator** | Line, Sound bars, or Sound wave |
| **Boot muted** | Stay muted until you tap the mic, even if Linux requests an unmute. |
| **Brightness** | Low, Medium, or High |
| **Rotation** | Turn the screen and touch controls in 90° steps. |

The screen dims after 30 seconds of streaming without touch and goes dark after a minute idle. The first tap on a dark screen only wakes it.

<details>
<summary><strong>Build and test</strong></summary>

Install [ESP-IDF v5.5.6](.agents/esp-idf.md) and [uv](https://docs.astral.sh/uv/).

```bash
git clone https://github.com/ajauniskis/voxorb.git
cd voxorb
uv run --locked voxorb test
uv run --locked voxorb build dev
uv run --locked voxorb qemu
```

QEMU checks startup. USB audio tests need a physical board.

[Development guide](docs/development.md) · [CLI reference](.agents/host-tools.md) · [Audio measurements](docs/raw-audio-baseline.md) · [Signed releases](docs/signed-release.md)

</details>

[Report a bug](https://github.com/ajauniskis/voxorb/issues/new) · [MIT license](LICENSE) · [@ajauniskis](https://github.com/ajauniskis)
