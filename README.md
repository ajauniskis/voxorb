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
  <a href="#build-and-test">Build and test</a>
</p>

VoxOrb turns the **Waveshare ESP32-S3-Touch-AMOLED-1.75C** into a **48 kHz, 16-bit mono** USB microphone. Once flashed, it works with ALSA and PipeWire through the standard Linux USB Audio driver. You can take calls, record speech, or dictate without a companion app or background service.

## Get started

Grab the board, a USB **data** cable, and a Linux computer. You can install a release without setting up ESP-IDF.

| What you’re doing | File from the [latest release](https://github.com/ajauniskis/voxorb/releases/latest) | Instructions |
| --- | --- | --- |
| First install, migration from single-slot firmware, or recovery | `voxorb-<version>-boot.bin` | [Flash with BOOT](INSTALL.md#install-manually-on-linux) |
| Updating a two-slot installation | `voxorb-<version>-app.bin` | [Update over USB](INSTALL.md#update-over-usb-on-linux) |

Flashing with BOOT replaces the firmware on the board. For routine updates, VoxOrb verifies the signed app and writes it to the spare slot. If the new app fails to confirm startup, the board rolls back.

After flashing, reconnect with **BOOT** released. Select **VoxOrb** in Linux sound settings, check that the mic is unmuted, and [record a five-second test](INSTALL.md#5-test-the-microphone). Use your computer’s speakers or headphones for playback. VoxOrb provides USB input only.

## On-device controls

<p align="center">
  <img src="docs/voxorb-states.svg" width="760" alt="Three round VoxOrb screens: a green microphone with side waves for streaming, a gray one for idle, and a red-slashed one for muted">
</p>

**Tap the mic** to mute or unmute. A short tone confirms the change. The board and Linux share the same mute state, and you can adjust input volume in Linux.

**Watch the side waves** to see when an app is drawing audio. They stay visible even when muted. A red slash means the mic is muted, and the level indicator responds to your voice while streaming unmuted.

**Press PWR** to open or close Settings. VoxOrb remembers your choices across restarts.

| Setting | What it does |
| --- | --- |
| **Mode** | Switch between **Raw** and **Voice** while recording. |
| **Indicator** | Pick **Line** (default), **Sound bars**, or **Sound wave**. |
| **Boot muted** | Stay muted after connecting until you tap the mic, even if Linux requests an unmute. |
| **Brightness** | Choose **Low**, **Medium** (default), or **High**. |
| **Rotation** | Rotate the display and touch controls in 90° steps. |

<p align="center">
  <img width="24%" alt="Line audio level indicator on the VoxOrb microphone screen" src="https://github.com/user-attachments/assets/54094b49-c69a-4a14-890a-f041a59606a6">
  <img width="24%" alt="Sound bars audio level indicator" src="https://github.com/user-attachments/assets/fc4761bf-685f-4606-ab24-48409506cea7">
  <img width="24%" alt="Sound wave audio level indicator" src="https://github.com/user-attachments/assets/8b66002e-405f-408b-8121-946179f6b375">
  <br>
  <sub>Line · Sound bars · Sound wave</sub>
</p>

During a stream, the display dims after 30 seconds without touch. After a minute connected but idle, it goes dark. **The first tap wakes a dark screen without changing mute.** Starting a stream also wakes it.

## Raw or Voice?

- **Raw** averages both built-in microphones into one channel. Start here to hear the room as the mics pick it up.
- **Voice** uses one microphone channel and runs WebRTC noise suppression on the board, with automatic gain control off. Try it around steady background noise. If processing stalls or can’t start, VoxOrb falls back to Raw.

Both modes keep the same USB format. Check the screen for the mode actually running. For dictation, try the same phrase in both modes. Voice hasn’t been shown to improve transcription accuracy.

## Build and test

Install [ESP-IDF v5.5.6](.agents/esp-idf.md) and [uv](https://docs.astral.sh/uv/), then run the project CLI. The build pins the official Waveshare BSP to **3.0.1**.

```bash
git clone https://github.com/ajauniskis/voxorb.git
cd voxorb
uv run --locked voxorb test
uv run --locked voxorb build dev
uv run --locked voxorb qemu
```

The development build includes USB serial logs. QEMU checks startup. Testing USB audio requires a physical board.

[Development guide](docs/development.md) · [CLI reference](.agents/host-tools.md) · [Audio measurements](docs/raw-audio-baseline.md) · [Signed releases](docs/signed-release.md)

Found a bug? [Open an issue](https://github.com/ajauniskis/voxorb/issues/new) with your board revision, firmware version, and Linux distribution.

[MIT license](LICENSE) · Maintained by [@ajauniskis](https://github.com/ajauniskis)
