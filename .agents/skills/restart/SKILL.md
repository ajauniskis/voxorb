---
name: restart
description: Request a software reboot of a running VoxOrb dev board and verify that the same board comes back.
---

# Restart VoxOrb

1. Close any CDC serial monitor. Use the [host tools environment](../../host-tools.md).
2. The CLI auto-detects the CDC port. Use `--port DEVICE` when needed.
3. Run this from the repo root.

   ```bash
   uv run --locked voxorb restart
   ```

A successful command prints **Restart confirmed** with the board serial, installed firmware version, and old and new boot IDs. Reboot interrupts recording and preserves settings. The command waits up to 20 seconds for the same board to respond with a new boot ID.

If the command times out, resolve the CDC port again and use the [state skill](../state/SKILL.md) to check which boot is running. For an unresponsive board, use the [flash-recovery skill](../flash-recovery/SKILL.md).
