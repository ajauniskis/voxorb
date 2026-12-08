<h1 align="center">VoxOrb</h1>

<p align="center"><strong>Turn a tiny AMOLED board into your Linux USB mic.</strong></p>

<p align="center">
  <img src="docs/voxorb-hero.svg" width="760" alt="VoxOrb’s green on-screen microphone icon surrounded by illustrated audio waveforms">
</p>

<p align="center">
  <a href="INSTALL.md"><strong>Install VoxOrb</strong></a> ·
  <a href="https://github.com/ajauniskis/voxorb/releases/latest">Get the firmware</a>
</p>

After flashing VoxOrb, plug the board into your computer and choose **VoxOrb** as your input. Dictate a note, join a voice call, or record a clip. The mic icon on the board turns **green** while audio streams over USB and goes **gray** when the stream stops.

VoxOrb mixes the board’s two built-in mics into a single 48 kHz, 16-bit mono input. Linux picks it up through ALSA and PipeWire with its built-in USB audio driver.

## Get it on your board

You’ll need a **Waveshare ESP32-S3-Touch-AMOLED-1.75C**, a USB data cable, and a Linux computer. The [install guide](INSTALL.md) has flash commands and a copy-paste prompt for an agent-assisted install. [Waveshare board details](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C)

Wired speech recording has been tested on Linux with the rev1.1 board. [Compatibility and ongoing tests](https://github.com/ajauniskis/voxorb/issues/7)

## Help and development

Maintained by [@ajauniskis](https://github.com/ajauniskis). Report problems in [GitHub Issues](https://github.com/ajauniskis/voxorb/issues) with your board revision, firmware release, and Linux distribution.

[Build from source](docs/development.md) · [Hardware test notes](docs/hardware-baseline.md) · [Roadmap](https://github.com/ajauniskis/voxorb/milestones)
