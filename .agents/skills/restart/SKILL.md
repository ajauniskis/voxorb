---
name: restart
description: Request a software reboot of a running VoxOrb dev board and verify that the same board comes back.
---

# Restart VoxOrb

1. Close any CDC serial monitor. If `python -c 'import serial'` fails, activate the [ESP-IDF environment](../../esp-idf.md) for pyserial.
2. Run `python -m serial.tools.list_ports -v` to identify the intended VoxOrb. Set `PORT` to its CDC device, ideally its symlink under `/dev/serial/by-id/`.
3. Run this from the repo root.

   ```bash
   python tools/voxorb_restart.py --port "$PORT"
   ```

A successful command prints **Restart confirmed** with the board serial, installed firmware version, and old and new boot IDs. Reboot interrupts recording and preserves settings. The command waits up to 20 seconds for the same board to respond with a new boot ID.

If the command times out, resolve the CDC port again and use the [state skill](../state/SKILL.md) to check which boot is running. For an unresponsive board, use the [flash-recovery skill](../flash-recovery/SKILL.md).
