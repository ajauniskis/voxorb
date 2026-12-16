# Install VoxOrb

These steps install a published firmware build on the **Waveshare ESP32-S3-Touch-AMOLED-1.75C** from a Linux computer. You’ll need a USB data cable and access to the board’s **BOOT** button. Flashing replaces the firmware already on the board. Installing a release requires no ESP-IDF setup or source build.

## Install with an agent

Paste this into an agent that can run commands on the computer connected to the board. [Read the install skill](.agents/skills/install-voxorb/SKILL.md).

> Install the latest VoxOrb release on my Waveshare ESP32-S3-Touch-AMOLED-1.75C. Follow `ajauniskis/voxorb/.agents/skills/install-voxorb/SKILL.md`.

## Update over USB on Linux

Once VoxOrb has the two-slot layout, routine updates use the same cable as the
microphone. For an older installation, a blank board, or recovery, use the
[BOOT installation](#install-manually-on-linux).

Open the [VoxOrb release](https://github.com/ajauniskis/voxorb/releases/latest)
and download its `voxorb-<version>-app.bin` asset. Use the uploader and udev rule
from that release's source checkout. Install the system libusb 1.0 library
(`libusb` on Arch, `libusb-1.0-0` on Debian or Ubuntu), and install PyUSB for the
uploader. From the checkout, run:

```bash
python3 -m venv "$HOME/.local/share/voxorb/updater"
PYTHON="$HOME/.local/share/voxorb/updater/bin/python"
"$PYTHON" -m pip install pyusb
sudo install -m 0644 packaging/70-voxorb.rules /etc/udev/rules.d/70-voxorb.rules
sudo udevadm control --reload-rules
```

Reconnect VoxOrb so udev gives your active local Linux session access. The
uploader itself runs as your ordinary user and claims only the update interface.
Set `APP` to the standalone binary you downloaded.

```bash
APP="$HOME/Downloads/voxorb-REPLACE-WITH-VERSION-app.bin"
"$PYTHON" tools/voxorb_update.py list
"$PYTHON" tools/voxorb_update.py upload "$APP"
```

If several boards are connected, add `--serial SERIAL` using the value from
`list`. For an intentional downgrade to an older compatible signed release, add
`--allow-downgrade`. Starting the upload authorizes the update. Recording can
continue during transfer with gaps, and VoxOrb disconnects at reboot.

The uploader prints **Image accepted** after verification, then requests
activation. **Boot confirmed** means the same board returned and confirmed the
expected app. The command exits with status 0 on confirmed success, 3 on
observed rollback, and 4 when the boot result could not be confirmed. Upload
errors exit with status 1. If a transfer is interrupted before activation,
wait five seconds and retry the full upload. If the board stays unavailable,
use BOOT recovery.

The firmware currently running on the board writes the OTA selection metadata
when you activate an update. A warning about undefined OTA state can indicate
that rollback was disabled in that firmware. The new app may boot while the
uploader exits with status 4. Check the running version before retrying.
For recovery, install the matching BOOT image using the steps below. It includes
the bootloader and initial OTA metadata as well as the app.

## Install manually on Linux

### 1. Download the firmware

Open the [latest VoxOrb release](https://github.com/ajauniskis/voxorb/releases/latest). For an OTA-capable release, download `voxorb-<version>-boot.bin`. It includes the layout, initial app, and fresh boot selection metadata. Use it for first installation, migration from the old layout, and recovery after an update. For older releases, use the board-specific firmware asset and flash command identified in the release notes. GitHub’s **Source code** downloads contain the project files. If the release or its board-specific firmware and flash instructions are missing, wait for a complete release before continuing.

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

Use the flash command for the downloaded asset from step 1 with the port you just checked. A `voxorb-<version>-boot.bin` asset is a merged image for address `0x0`. Set `FIRMWARE` to the downloaded file and run:

```bash
FIRMWARE="$HOME/Downloads/voxorb-REPLACE-WITH-VERSION-boot.bin"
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
