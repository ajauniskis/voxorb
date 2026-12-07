---
name: flash-recovery
description: Flash VoxOrb firmware or recover the Waveshare ESP32-S3-Touch-AMOLED-1.75C through ROM download mode, especially when native USB is occupied by TinyUSB.
---

# Flash and recover VoxOrb

Use this skill when flashing the VoxOrb board, diagnosing a failed flash, or changing the native USB interface. Read [the firmware setup](../../../docs/development.md#build-from-a-clean-checkout-on-omarchy-linux) first.

## Flash normally

1. Confirm the attached board is the Waveshare ESP32-S3-Touch-AMOLED-1.75C and identify its serial port. Close any serial monitor that has the port open.
2. In Bash, activate the pinned ESP-IDF environment as documented in the firmware setup, then build the intended checkout:

   ```bash
   idf.py build
   ```

3. Set `PORT` to the detected `/dev/serial/by-id/` symlink when available, or the current `/dev/ttyACM*` node. Check read and write access from the process that will flash it, then flash and monitor:

   ```bash
   idf.py -p "$PORT" flash monitor
   ```

4. After reset, confirm the expected boot output. If the port disappeared, resolve the symlink again and check access on the new node. A per-device ACL must be reapplied when Linux recreates the node. Exit the monitor with **Ctrl+]** before another flash.

## Enter ROM download mode

Use this when the running firmware has replaced or broken the native USB debug interface.

1. Close the serial monitor and remove USB power completely. Disconnect the battery too if one is installed.
2. Hold the board's **BOOT** button, reconnect USB power, then release **BOOT** after the host detects the board. Waveshare documents this power-off / hold-BOOT / power-on sequence for this exact board.
3. Check USB enumeration and the serial port again:

   ```bash
   lsusb -d 303a:
   python -m serial.tools.list_ports -v
   ```

   Verified on the rev1.1 board: ROM mode enumerates as `303a:1001` (`Espressif USB JTAG/serial debug unit`) and creates `/dev/ttyACM0` with Linux `cdc_acm`. This is the same USB identity observed in normal firmware, so confirm ROM mode with esptool rather than `lsusb` alone.

4. Once the ROM serial port is present, identify the chip before flashing:

   ```bash
   python -m esptool --chip esp32s3 --port "$PORT" chip_id
   ```

5. Flash the intended firmware with `idf.py -p "$PORT" flash`. Do not erase the full flash unless the task specifically requires it. On ESP32-S3 USB-Serial/JTAG, the default hard reset can leave the chip in ROM download mode; release **BOOT** and fully power-cycle, or use esptool's `--after watchdog_reset` option, then verify normal boot and USB enumeration.

If the serial port exists but esptool reports `Permission denied`, check `id -nG` and `stat -c '%A %U:%G %n' "$PORT"`. Resolve host access to the serial device before repeating the button sequence; a permission error does not show that recovery failed. If the ROM port does not appear, repeat the full power-off sequence and inspect host USB events. Report the exact USB IDs and port state; do not claim recovery succeeded based only on the BOOT sequence.

Physical verification on the rev1.1 board succeeded with `python -m esptool --chip esp32s3 --port "$PORT" --after no_reset chip_id`: esptool connected to the ROM loader, uploaded its temporary stub, and identified an ESP32-S3 revision v0.2 in USB-Serial/JTAG mode. The stub runs from RAM; the command does not flash application firmware.

## TinyUSB recovery verification

If VoxOrb firmware does not yet use TinyUSB, build a minimal probe from ESP-IDF's TinyUSB CDC example in a temporary directory outside the repository. Do not commit the probe source or image. Back up the flash before installing the probe. Confirm it enumerates as TinyUSB, enter ROM mode using the procedure above, and verify it with esptool. Restore the original flash contents after the recovery check. Record the probe and ROM USB identities, button sequence, esptool command, and result. Report physical results separately from build results.

Verified on the rev1.1 board with a temporary ESP-IDF 5.5.6 TinyUSB CDC probe: TinyUSB enumerated as `303a:4001` (`Espressif Systems Espressif Device`); holding **BOOT** while fully powering back on enumerated ROM as `303a:1001` with `/dev/ttyACM0`. `esptool --chip esp32s3 --port /dev/ttyACM0 --after no_reset chip_id` identified ESP32-S3 revision v0.2. The original flash sectors were restored afterward.

Reference: [Waveshare flashing guide](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C/Firmware-Flashing) and [Waveshare FAQ](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C/FAQ).
