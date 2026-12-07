---
name: flash-recovery
description: Flash VoxOrb firmware or recover the Waveshare ESP32-S3-Touch-AMOLED-1.75C through ROM download mode, especially when native USB is occupied by TinyUSB.
---

# Flash and recover VoxOrb

Use this skill when flashing the VoxOrb board, diagnosing a failed flash, or changing the native USB interface. Read [the firmware setup](../../../docs/development.md#build-from-a-clean-checkout-on-omarchy-linux) first.

The VoxOrb firmware runs TinyUSB on the native USB port. The board exposes no USB-Serial/JTAG port while it runs, so there is no serial monitor. Every flash uses ROM download mode.

## Flash

1. Confirm the attached board is the Waveshare ESP32-S3-Touch-AMOLED-1.75C. In Bash, activate the pinned ESP-IDF environment as documented in the firmware setup, then build the intended checkout:

   ```bash
   idf.py build
   ```

2. Enter ROM download mode using the procedure below. Confirm the ROM port with esptool before flashing.

3. Set `PORT` to the detected `/dev/serial/by-id/` symlink when available, or the current `/dev/ttyACM*` node. Check read and write access from the process that will flash it, then flash:

   ```bash
   idf.py -p "$PORT" flash
   ```

4. After the flash, confirm the board re-enumerates as `303a:564f` (`VoxOrb`) with `lsusb -d 303a:564f`. If it still shows `303a:1001`, release **BOOT**, fully power-cycle the board, and check again.

If the port disappears or changes, resolve the symlink again and check access on the new node. A per-device ACL must be reapplied when Linux recreates the node.

## Enter ROM download mode

Use this for every flash, and when the firmware fails to enumerate.

1. Remove USB power completely. Disconnect the battery too if one is installed.
2. Hold the board's **BOOT** button, reconnect USB power, then release **BOOT** after the host detects the board. Waveshare documents this power-off / hold-BOOT / power-on sequence for this exact board.
3. Check USB enumeration and the serial port:

   ```bash
   lsusb -d 303a:
   python -m serial.tools.list_ports -v
   ```

   On the rev1.1 board, ROM mode enumerates as `303a:1001` (`Espressif USB JTAG/serial debug unit`) and creates `/dev/ttyACM0` with Linux `cdc_acm`. This is the same USB identity as the USB-Serial/JTAG port of earlier firmware, so confirm ROM mode with esptool rather than `lsusb` alone.

4. Once the ROM serial port is present, identify the chip before flashing:

   ```bash
   python -m esptool --chip esp32s3 --port "$PORT" --after no_reset chip_id
   ```

   On the rev1.1 board this identifies an ESP32-S3 revision v0.2. The command uploads a temporary stub that runs from RAM. It does not flash application firmware.

If the serial port exists but esptool reports `Permission denied`, check `id -nG` and `stat -c '%A %U:%G %n' "$PORT"`. Resolve host access to the serial device before repeating the button sequence; a permission error does not show that recovery failed. If the ROM port does not appear, repeat the full power-off sequence and inspect host USB events. Report the exact USB IDs and port state; do not claim recovery succeeded based only on the BOOT sequence.

Do not erase the full flash unless the task specifically requires it.

Recovery when the VoxOrb firmware fails to enumerate is pending hardware verification.

Reference: [Waveshare flashing guide](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C/Firmware-Flashing) and [Waveshare FAQ](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C/FAQ).
