---
name: state
description: Read the current screen, settings, battery, mute, audio, and installed firmware version from a running VoxOrb dev board.
---

# Read VoxOrb state

Use this skill when you need to inspect a USB-connected VoxOrb running dev firmware without taking a screenshot.

1. Activate the [ESP-IDF Python environment](../../../docs/development.md#build-from-a-clean-checkout-on-omarchy-linux) for pyserial. Close any CDC serial monitor.
2. Run `python -m serial.tools.list_ports -v` to identify the intended VoxOrb. Set `PORT` to its CDC device, ideally its symlink under `/dev/serial/by-id/`.
3. Run this from the repo root.

   ```bash
   python tools/voxorb_state.py --port "$PORT"
   ```

The command prints one JSON object. Use `firmware.version` for the installed version, `firmware.boot_id` for the current boot, `ui.active_screen` for the active screen, and `audio.muted` for live mute. Check `settings.current` and `settings.saved` for preference changes and persistence. The `battery` fields distinguish presence, percentage, and charging. `usb.vbus_good` reports valid USB input power. Unknown or inapplicable readings are `null`. [State field reference](../../../docs/development.md#read-dev-device-state)
