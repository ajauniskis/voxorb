---
name: qemu
description: Build VoxOrb and verify ESP32-S3 firmware startup locally in Espressif QEMU.
---

# VoxOrb QEMU smoke test

Run from the repo root after meaningful firmware changes.

```bash
uv run --locked voxorb qemu
```

The command builds dev firmware with the pinned ESP-IDF environment, checks startup, and prints the checkout SHA, startup line, and `build-dev/qemu-smoke.log` path. It seeds OTA data in a temporary flash image and limits emulated PSRAM to 8 MiB for this QEMU build. The check requires one `Firmware baseline ready` line and a full 30-second run with no abort, panic, or reboot.

If `qemu-system-xtensa` is missing, activate the [pinned ESP-IDF environment](../../esp-idf.md), run `python "$IDF_PATH/tools/idf_tools.py" install qemu-xtensa`, and retry.

To check a signed release, [package the release artifacts](../../../docs/signed-release.md#package-the-release) into `build/`, then run `uv run --locked voxorb qemu --release-image "$BOOT_IMAGE"` with the merged BOOT binary. The command writes `build/qemu-smoke.log`.

QEMU reaches `Firmware baseline ready`, then logs `USB microphone initialization failed` and `Returned from app_main()` because it has no USB PHY. Record USB enumeration, microphone, and OTA behavior separately on the Waveshare board.
