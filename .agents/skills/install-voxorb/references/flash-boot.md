# Flash in BOOT mode

1. **Prepare the release asset and tools.** Download the BOOT asset for the resolved tag and verify its SHA-256 if the release publishes one. Current releases use `voxorb-<version>-boot.bin`, a merged image at address `0x0`. For a legacy release, use its documented file and offset. In a Bash shell, check `python3 -m esptool version` and reuse a compatible installation. When esptool 5 is needed, use Python 3.10+ with `venv` support and install it for the current user.

   ```bash
   python3 -m venv "$HOME/.local/share/voxorb/esptool"
   PYTHON="$HOME/.local/share/voxorb/esptool/bin/python"
   "$PYTHON" -m pip install 'esptool>=5,<6'
   ```

   With an existing esptool 5 installation, set `PYTHON` to its Python executable. Use the tool and version specified by the release if different.
2. **Enter download mode and identify the port.** Ask the user to unplug USB and disconnect any battery, hold **BOOT**, reconnect USB, then release **BOOT** once the host detects the board. Run `"$PYTHON" -m serial.tools.list_ports -v` and identify the newly appeared `303a:1001` port for the selected board. Use its `/dev/serial/by-id/` symlink when available. Set `PORT` to that path and verify that it responds as an ESP32-S3.

   ```bash
   test -r "$PORT" && test -w "$PORT" &&
     "$PYTHON" -m esptool --chip esp32s3 --port "$PORT" --after no-reset chip-id
   ```

   If access is blocked, grant the current user a temporary ACL with `sudo setfacl -m "u:$(id -un):rw" "$PORT"` and rerun the probe. Ask the user to run it in their terminal if the session cannot use `sudo`. Resolve the port again after re-enumeration.
3. **Write the image.** Tell the user which release and board you’re flashing. This replaces the installed firmware. Once the write is authorized, set `BOOT_IMAGE` to the verified file and run the release’s flash command. For a merged image documented at `0x0`, run the following.

   ```bash
   test -f "$BOOT_IMAGE" &&
     "$PYTHON" -m esptool --chip esp32s3 --port "$PORT" write-flash 0x0 "$BOOT_IMAGE"
   ```

4. **Verify startup.** Require a successful flash exit, then check `lsusb -d 303a:564f`. If the board stays in ROM mode, ask the user to power-cycle it with BOOT released. Return to the skill’s microphone check once the board reconnects as VoxOrb. Report the flash result and current USB state if it still fails to reconnect.
