# Install VoxOrb

These steps install a published firmware build on the **Waveshare ESP32-S3-Touch-AMOLED-1.75C** from a Linux computer. You’ll need a USB data cable and access to the board’s **BOOT** button. Flashing replaces the firmware already on the board. Installing a release requires no ESP-IDF setup or source build.

## Install with an agent

Paste this into an agent that can run commands on the computer connected to the board. [Read the install skill](.agents/skills/install-voxorb/SKILL.md).

> Install the latest VoxOrb release on my Waveshare ESP32-S3-Touch-AMOLED-1.75C. Follow `ajauniskis/voxorb/.agents/skills/install-voxorb/SKILL.md`.

## Install manually on Linux

### 1. Download the firmware

Open the [latest VoxOrb release](https://github.com/ajauniskis/voxorb/releases/latest). Download the firmware asset identified in the release notes for your exact board and follow the notes for its format, flash command, and any checksum verification. GitHub’s **Source code** downloads contain the project files. If the release or its board-specific firmware and flash instructions are missing, wait for a complete release before continuing.

### 2. Check your tools

Open a Bash terminal and check for Python and esptool. Keep using the same terminal for the remaining commands.

```bash
python3 --version
python3 -m esptool version
```

The commands below use esptool 5. If it’s already available, set `PYTHON=python3`. Otherwise, use Python 3.10 or newer with venv support to install it in a user-local environment. Your distribution’s package manager can provide Python and venv support if they’re missing. On Debian or Ubuntu, the venv package is `python3-venv`. [Espressif’s esptool setup](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/installation.html)

```bash
python3 -m venv "$HOME/.local/share/voxorb/esptool"
PYTHON="$HOME/.local/share/voxorb/esptool/bin/python"
"$PYTHON" -m pip install 'esptool>=5,<6'
"$PYTHON" -m esptool version
```

If the release specifies a different tool or version, use its instructions.

### 3. Put the board in download mode

Unplug USB and disconnect the battery if one is attached. Hold **BOOT**, plug the USB cable into the computer, then release **BOOT** once the board appears. [Waveshare’s flashing guide](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C/Firmware-Flashing)

```bash
"$PYTHON" -m serial.tools.list_ports -v
```

Use the port that appeared for this board. On Linux it’s usually a `/dev/ttyACM*` entry with USB ID `303a:1001`. Replace the example port below with the one from your output. The last command should identify an ESP32-S3 before you proceed.

```bash
PORT=/dev/ttyACM0
test -r "$PORT" && test -w "$PORT" &&
  "$PYTHON" -m esptool --chip esp32s3 --port "$PORT" --after no-reset chip-id
```

If there’s no new port, try a different USB data cable and repeat the BOOT sequence. If the port appears but you lack access, use the following temporary permission for your account, then retry the chip check. If `setfacl` is missing, install your distribution’s `acl` package or use your distribution’s serial-port access instructions. Linux recreates the port when the board reconnects, so recheck its path and permissions after reconnecting.

```bash
sudo setfacl -m "u:$(id -un):rw" "$PORT"
```

### 4. Flash the release

Use the flash command for the downloaded asset from step 1 with the port you just checked. For example, **only if the release notes specify a merged image at `0x0`**, replace the example path with the downloaded file’s path and run:

```bash
FIRMWARE="$HOME/Downloads/REPLACE-WITH-RELEASE-FILENAME.bin"
test -f "$FIRMWARE" &&
  "$PYTHON" -m esptool --chip esp32s3 --port "$PORT" write-flash 0x0 "$FIRMWARE"
```

For any other format or offset, use the release’s exact command. [Espressif’s flash commands](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/basic-commands.html)

### 5. Test the microphone

Once flashing succeeds, unplug and reconnect the board with **BOOT** released. Choose **VoxOrb** as your input in Linux sound settings and record a few seconds of speech. Play it back to confirm you can hear yourself. If you have ALSA’s `arecord` and `aplay` tools, you can test from the terminal:

```bash
arecord -l
arecord -D hw:VoxOrb,0 -f S16_LE -r 48000 -c 1 -d 5 voxorb-test.wav &&
  aplay voxorb-test.wav
```

If only the download-mode port comes back, power-cycle again with **BOOT** released. If VoxOrb still doesn’t appear, repeat the download-mode steps and check the flash output. [Report an install problem](https://github.com/ajauniskis/voxorb/issues)
