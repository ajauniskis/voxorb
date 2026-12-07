---
name: qemu
description: Build VoxOrb and verify ESP32-S3 firmware startup locally in Espressif QEMU.
---

# VoxOrb QEMU smoke test

Run the firmware build after meaningful firmware changes once the build is available. Use the smoke test when verifying startup in emulation. During development, run it against the dev build (`build-dev`, see [dev build with logs](../../../docs/development.md#dev-build-with-logs)). Shipped builds use the default `build` directory.

1. Open a Bash shell in the VoxOrb checkout. Activate the pinned ESP-IDF environment from [Firmware development](../../../docs/development.md#build-from-a-clean-checkout-on-omarchy-linux). Check that `idf.py --version` reports the documented version.

2. Check for Espressif's Xtensa QEMU. If missing, install it with the activated ESP-IDF toolchain, then activate the environment again. For host dependencies, see the [ESP-IDF QEMU guide](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/api-guides/tools/qemu.html).

   ```bash
   command -v qemu-system-xtensa
   # If missing:
   python "$IDF_PATH/tools/idf_tools.py" install qemu-xtensa
   source "$IDF_PATH/export.sh"
   ```

3. Build and boot the firmware. Look for `Firmware baseline ready` in the boot log, then press **Ctrl+]** to exit the monitor.

   ```bash
   idf.py -B build-dev -D SDKCONFIG=sdkconfig.dev \
     -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.dev.defaults" build && idf.py -B build-dev qemu monitor
   ```

4. For an unattended check, run this Bash block from the same activated shell. It succeeds only if the build passes, the emulator stays up until the timeout, and the startup message appears. On failure, inspect `build-dev/qemu-smoke.log`.

   ```bash
   (
     idf.py -B build-dev -D SDKCONFIG=sdkconfig.dev \
       -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.dev.defaults" build || exit $?
     qemu_status=0
     timeout 30s idf.py -B build-dev qemu </dev/null >build-dev/qemu-smoke.log 2>&1 || qemu_status=$?
     test "$qemu_status" -eq 124 &&
       grep -F 'Firmware baseline ready' build-dev/qemu-smoke.log
   )
   ```

5. During development, run the same check on the dev build in `build-dev`. It uses the dev configuration from [dev build with logs](../../../docs/development.md#dev-build-with-logs):

   ```bash
    40|   (
     idf.py -B build-dev -D SDKCONFIG=sdkconfig.dev \
       -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.dev.defaults" build || exit $?
     qemu_status=0
     timeout 30s idf.py -B build-dev qemu </dev/null >build-dev/qemu-smoke.log 2>&1 || qemu_status=$?
     test "$qemu_status" -eq 124 &&
       grep -F 'Firmware baseline ready' build-dev/qemu-smoke.log
   )
   ```

QEMU has no USB PHY. In the USB microphone firmware, TinyUSB init fails after `Firmware baseline ready`, the log shows `USB microphone initialization failed`, and `app_main` returns before the codec starts. The smoke test passes because it checks only the baseline line.

Report build, QEMU boot, and physical hardware results separately. Say which build they cover: the dev build in `build-dev` or the release build in `build`. List pending hardware checks. Display, touch, microphone capture, and USB audio require the Waveshare board.
