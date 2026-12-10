---
name: install-voxorb
description: Install the latest VoxOrb firmware on your Waveshare board.
disable-model-invocation: true
---

# Install VoxOrb

1. **Resolve the release.** Open the [latest VoxOrb release](https://github.com/ajauniskis/voxorb/releases/latest). Record the tag, available firmware assets, flash parameters, and any published checksums for the Waveshare ESP32-S3-Touch-AMOLED-1.75C. Use the same tag for the asset, release notes, and any updater source. Stop if the release or matching firmware asset is unavailable.
2. **Choose the flash path.** Confirm the board model with the user or a physical label and check that your Linux shell can access the board’s USB connection. Identify the intended unit before choosing a path. A running VoxOrb updater exposes vendor interface class, subclass, and protocol `ff/56/01`. Resolve missing USB access or unclear enumeration before deciding that a running unit needs BOOT.
   - **USB.** The installed firmware exposes the updater and the target release provides a standalone signed app.
   - **BOOT.** The board is blank, runs the single-slot layout, or needs recovery. Also use BOOT when the target is a legacy release with only a documented BOOT asset.
3. **Flash and verify.** Follow [Flash over USB](references/flash-usb.md) or [Flash in BOOT mode](references/flash-boot.md) for the chosen path. After it succeeds, confirm Linux lists **VoxOrb** as an input with `arecord -l`. If `arecord` and `aplay` are available, record and play back a short clip while the user speaks. Report the installed tag, flash result, enumeration, and whether speech was audible.

   ```bash
   arecord -D hw:VoxOrb,0 -f S16_LE -r 48000 -c 1 -d 5 voxorb-test.wav &&
     aplay voxorb-test.wav
   ```
