---
name: install-voxorb
description: Install the latest VoxOrb firmware on your Waveshare board.
disable-model-invocation: true
---

# Install VoxOrb

Run this workflow when the user explicitly asks you to use it. Install a published firmware build from [VoxOrb’s latest release](https://github.com/ajauniskis/voxorb/releases/latest). Use the [Linux installation guide](https://github.com/ajauniskis/voxorb/blob/main/INSTALL.md) for the BOOT sequence, serial permissions, and microphone test commands.

1. **Resolve the release.** Record the release tag. Identify the end-user firmware asset and exact flash instructions for the Waveshare ESP32-S3-Touch-AMOLED-1.75C. Use the same tagged release for the asset, flash instructions, and any published checksum. If access, the asset, board compatibility, or flash parameters are unresolved, report the specific blocker and stop before flashing.
2. **Preflight the host.** Confirm the board model with the user or a physical label. The ESP32-S3 chip ID alone cannot distinguish Waveshare models. Check that the shell runs on the computer with physical USB access. The guide covers Linux. On another OS, proceed only with a documented path for that OS in the release. Inventory the tools and versions required by the release before installing anything. For the guide’s esptool 5 path, reuse a compatible esptool and its Python environment or check for Python 3.10+ and working venv support, then install esptool into the user-local environment in the guide. Check for `arecord` and `aplay` if you’ll use the terminal recording check. Report missing prerequisites and ask for help only for steps that require the user, such as a privileged package install.
3. **Identify the serial port.** Ask the user to enter download mode with the BOOT button and a USB data cable. Match the newly appeared port to the board, check that the flashing process has read/write access, and run the chip probe from the guide. Resolve permission problems on the selected port and repeat these checks if it re-enumerates. Proceed once the identified port responds as an ESP32-S3.
4. **Flash the release.** Verify the downloaded asset against the release checksum if one is published. Tell the user which release and board you’re about to flash and that it replaces the installed firmware. Run the release’s flash command against the verified port once the user has authorized the write. Use the release’s specified files and offsets. Keep the flash output and require a successful exit before testing the microphone.
5. **Verify the microphone.** Have the user reconnect with BOOT released if needed. Confirm that Linux lists **VoxOrb** as an audio input. Have the user speak during a short test and confirm on playback that speech is audible. Report the installed tag and both verification results. If playback cannot be checked, report the flash and enumeration results separately from audio verification.
