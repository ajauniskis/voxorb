---
name: state
description: Read the current screen, settings, battery, mute, audio, and installed firmware version from a running VoxOrb dev board.
---

# Read VoxOrb state

Use this skill when you need to inspect a USB-connected VoxOrb running dev firmware without taking a screenshot.

Close any CDC serial monitor, then run the [VoxOrb CLI](../../host-tools.md) directly from the repo root.

   ```bash
   uv run --locked voxorb state
   ```

The command discovers the CDC port itself. In a sandbox that cannot see host USB devices, run the state command with the tool's host-access permission (`require_escalated` where supported). If the sandbox reports zero ports, retry the same state command with host access. Use `--port DEVICE` only to select a known device among multiple boards.

The command prints one JSON object. Use `firmware.version` for the installed version, `firmware.boot_id` for the current boot, `ui.active_screen` for the active screen, `ui.dimmed` for streaming dim, `ui.streaming_cue` for the stream waves, and `audio.muted` for live mute. Check `settings.current` and `settings.saved` for preference changes and persistence, including `mode` and `brightness`. After a Voice fallback, current Mode is Raw while saved Mode stays Voice. `audio.latency_us`, `audio.heap_free`, `audio.heap_min_free`, `audio.psram_free`, and `audio.cpu_percent` are the development measurement fields. The `battery` fields distinguish presence, percentage, and charging. `usb.vbus_good` reports valid USB input power. Unknown or inapplicable readings are `null`. Live audio and power can update before the UI, and initial battery telemetry can take a moment after boot.
