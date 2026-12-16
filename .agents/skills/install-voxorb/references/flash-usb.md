# Flash over USB

1. **Prepare the signed app and uploader.** Download `voxorb-<version>-app.bin` for the resolved tag and verify its SHA-256 if published. Check out or extract that same tag’s source and run commands from its root. Set `APP` to the downloaded standalone app. Install the project-local CLI with `uv sync --locked`. If libusb is missing, use the system package (`libusb` on Arch, `libusb-1.0-0` on Debian or Ubuntu).

   ```bash
   uv sync --locked
   ```

2. **Select the unit.** Run `uv run --locked voxorb update list` as the ordinary user who will run the upload. If access is blocked, install the tagged release’s udev rule and ask the user to reconnect VoxOrb with BOOT released. Ask the user to run the privileged commands in their terminal if the session cannot use `sudo`. Rerun `list` and record the selected board’s serial before uploading.

   ```bash
   sudo install -m 0644 packaging/70-voxorb.rules /etc/udev/rules.d/70-voxorb.rules
   sudo udevadm control --reload-rules
   ```

3. **Upload and confirm.** Warn that recording may have gaps and will disconnect at reboot. Once the write is authorized, set `SERIAL` to the selected unit and run the uploader as the ordinary user. Add `--allow-downgrade` only when the user explicitly requests an older compatible signed release.

   ```bash
   uv run --locked voxorb update upload "$APP" --serial "$SERIAL"
   ```

   `Image accepted` means the board verified the app. Require `Boot confirmed` and exit 0 before returning to the skill’s microphone check. Report exit 3 as observed rollback and exit 4 as unconfirmed. If the transfer was interrupted before activation, wait five seconds and retry the full upload. If the board stays unavailable, report the outcome and use BOOT recovery when authorized.
