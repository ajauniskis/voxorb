# VoxOrb

VoxOrb is a desktop USB microphone in development for dictation, voice chat, and everyday recording. It runs custom ESP-IDF firmware on the Waveshare ESP32-S3-Touch-AMOLED-1.75C, which has two onboard microphones and a 1.75-inch AMOLED touchscreen.

The first release targets a standard USB Audio Class microphone with 48 kHz, 16-bit mono output. On Linux, VoxOrb should work with ALSA and PipeWire so apps such as Voxtype and Discord can use it without a custom driver or background service.

## Project status

The project is at hardware bring-up. The first milestone covers the ESP-IDF build setup, board peripherals, microphone channels, and flash recovery. The next milestone is to stream real microphone audio over USB and verify recording, reconnects, and continuous operation on Linux.

Touchscreen controls and firmware mute follow wired audio. Later milestones cover audio processing, USB keyboard shortcuts, product polish, and optional Wi-Fi audio.

## Firmware development

See the [build setup and board notes](docs/development.md) to build the starter firmware on Omarchy Linux. The [hardware baseline](docs/hardware-baseline.md) records the Waveshare display, touch, and power checks.

## Roadmap

- [GitHub milestones](https://github.com/ajauniskis/voxorb/milestones) track each release stage.
- [GitHub issues](https://github.com/ajauniskis/voxorb/issues) contain implementation tasks, acceptance criteria, and blocking dependencies.
- [Hardware bring-up](https://github.com/ajauniskis/voxorb/milestone/1) is the starting milestone.
