---
name: flash-recovery
description: Update VoxOrb over USB, provision its flash layout, or recover the Waveshare ESP32-S3-Touch-AMOLED-1.75C through ROM download mode.
---

# Flash and recover VoxOrb

Use this skill when flashing the VoxOrb board, diagnosing a failed flash, or changing the native USB interface. Read [the firmware setup](../../../docs/development.md#build-from-a-clean-checkout-on-omarchy-linux) first.

The VoxOrb firmware runs TinyUSB on the native USB port. Every build logs on UART0 (test pads `TP5` and `TP6`, see the [firmware setup](../../../docs/development.md#usb-microphone)). The dev build (`sdkconfig.dev.defaults`) also adds a CDC serial port for logs, see [dev build with logs](../../../docs/development.md#dev-build-with-logs). Use ROM download mode to provision the partition layout or recover a unit. An installed updater-capable unit can use the [USB update procedure](../../../INSTALL.md).

## Update or flash

1. Confirm the attached board is the Waveshare ESP32-S3-Touch-AMOLED-1.75C. In Bash, activate the pinned ESP-IDF environment as documented in the firmware setup, then build the dev build. During development, flash the dev build so CDC logs work. Use the command in [dev build with logs](../../../docs/development.md#dev-build-with-logs):

   ```bash
   idf.py -B build-dev -D SDKCONFIG=sdkconfig.dev \
     -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.dev.defaults" build
   ```

   Shipped (non-dev) builds use plain `idf.py build`. They have the composite descriptors without the CDC port. Do not flash a non-dev build during development.

2. Check `python tools/voxorb_update.py list` using [the Linux USB updater setup](../../../INSTALL.md#update-over-usb-on-linux). For an installed dev board that reports **USB updater**, upload `build-dev/voxorb.bin` with that tool and wait for **Boot confirmed**. For a shipped board, use its signed release app as described in the same guide. Resolve access errors before choosing a recovery path.
3. For initial provisioning, partition layout changes, or a device that cannot use the updater, enter ROM download mode below and confirm the ROM port with esptool. Set `PORT` to the detected `/dev/serial/by-id/` symlink when available, or the current `/dev/ttyACM*` node. Check read and write access from the process that will flash it, then flash:

   ```bash
   idf.py -B build-dev -p "$PORT" flash
   ```

   For a shipped build, use the signed merged BOOT image from the release. Set `BOOT_IMAGE` to the exact asset for that release and write it at `0x0`.

   ```bash
   python -m esptool --chip esp32s3 --port "$PORT" write_flash 0x0 "$BOOT_IMAGE"
   ```

   Before flashing, check that the same process can access the port:

   ```bash
   test -r "$PORT" && test -w "$PORT"
   ```

   If access is denied, check `id -nG` and `stat -c '%A %U:%G %n' "$PORT"`. For the current Linux device node, grant only the current user read/write access with a temporary ACL, then retry the port check and esptool:

   ```bash
   sudo setfacl -m "u:$(id -un):rw" "$PORT"
   test -r "$PORT" && test -w "$PORT"
   ```

   If the agent environment blocks `sudo` (for example, `no new privileges`), stop and ask the user to run that exact ACL command in a host terminal. Do not retry privilege escalation from the sandbox. The ACL applies only to this device node; resolve `$PORT` and reapply it after USB re-enumeration.

4. After either path, confirm the board re-enumerates as `303a:564f` (`VoxOrb`) with `lsusb -d 303a:564f`. If it still shows `303a:1001`, release **BOOT**, fully power-cycle the board, and check again. On a dev build, the CDC log port appears as a second `cdc_acm` node once the board enumerates. Lines are sent only while a host has the port open and asserts DTR. Read it with pyserial, which asserts DTR by default: `serial.Serial(port, 115200)` using the VoxOrb symlink returned by `ls /dev/serial/by-id/`. Plain `cat` doesn't assert DTR, so it gets nothing. CDC ignores the baud rate.

If the port disappears or changes, resolve the symlink again and check access on the new node. A per-device ACL must be reapplied when Linux recreates the node.

Before a timed touch test after an update, verify one physical tap changes mute and restore unmuted. If touch does not respond, fully remove USB and battery power, restart, and repeat the tap.

## Enter ROM download mode

Use ROM mode for initial provisioning, partition layout changes, or recovery when the USB updater is unavailable.

1. Remove USB power completely. Disconnect the battery too if one is installed.
2. Hold the board's **BOOT** button, reconnect USB power, then release **BOOT** after the host detects the board. Waveshare documents this power-off / hold-BOOT / power-on sequence for this exact board.
3. Check USB enumeration and the serial port:

   ```bash
   lsusb -d 303a:
   python -m serial.tools.list_ports -v
   ```

   On the rev1.1 board, ROM mode enumerates as `303a:1001` (`Espressif USB JTAG/serial debug unit`) and creates `/dev/ttyACM0` with Linux `cdc_acm`. Confirm ROM mode with esptool rather than `lsusb` alone, because `303a:1001` is also the identity of the board's USB-Serial/JTAG controller.

4. Once the ROM serial port is present, identify the chip before flashing:

   ```bash
   python -m esptool --chip esp32s3 --port "$PORT" --after no_reset chip_id
   ```

   On the rev1.1 board this identifies an ESP32-S3 revision v0.2. The command uploads a temporary stub that runs from RAM. It does not flash application firmware.

If the serial port exists but esptool reports `Permission denied`, check `id -nG` and `stat -c '%A %U:%G %n' "$PORT"`. Resolve host access to the serial device before repeating the button sequence; a permission error does not show that recovery failed. If the ROM port does not appear, repeat the full power-off sequence and inspect host USB events. Report the exact USB IDs and port state; do not claim recovery succeeded based only on the BOOT sequence.

Do not erase the full flash unless the task specifically requires it.

On the rev1.1 board with the previous single-slot layout, a deliberately broken image dropped off USB, the BOOT procedure reached ROM mode, and a fresh flash enumerated as `303a:564f` after a power cycle. The single-slot release build also enumerated as `303a:564f` without a CDC port, and a 5-second `arecord` returned cleanly.

Hardware verification of the OTA layout is pending. Check single-slot migration with the merged BOOT image, recovery after an update has changed the selected slot, and release USB audio recording across repeated power cycles.

Reference: [Waveshare flashing guide](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C/Firmware-Flashing) and [Waveshare FAQ](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C/FAQ).
