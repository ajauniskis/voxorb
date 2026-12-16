---
name: prove
description: Collect and publish proof when opening or updating any VoxOrb pull request.
---

# Prove a VoxOrb PR

1. **Build and boot firmware changes.** For PRs that change firmware source, firmware configuration, or build/runtime behavior, run the unattended smoke test in the [VoxOrb QEMU skill](../qemu/SKILL.md) from the commit you will push. Record the commit SHA, the build result, and the actual startup log line. Docs-only PRs that do not change firmware or build/runtime behavior skip the QEMU build and boot; verify their documentation-specific outcomes in step 2.
2. **Exercise the change.** Check the behavior or outcome the PR claims and capture what you observed. Every visual change requires [screenshot proof](#screenshot-proof). Use a targeted test result or log for behavior, and a checked link, rendered output, or transcript of a documented command for documentation and workflow changes. If a claim depends on physical hardware, capture board evidence separately or mark the specific check as pending. The startup log establishes that firmware boots.
3. **Publish the evidence.** Put it under `## Evidence` in the PR body. Include the tested SHA, the commands or steps, the observed result, and a short verbatim excerpt or a reviewer-accessible artifact. Redact secrets and personal data. Record failed or blocked checks and keep the PR in draft while required proof is missing.
4. **Verify the PR.** Confirm the GitHub PR body contains the evidence and its head matches the tested SHA. After a push, rerun the checks and refresh the evidence before requesting review.

## Screenshot proof

1. Install the tested dev build on the board. For display changes, confirm the expected first frame on the AMOLED after startup. Once `lsusb -d 303a:564f` finds VoxOrb, poll it once per second for at least 15 seconds and confirm the USB bus and device address stay the same. Record the observed first frame and the USB result under `## Evidence`. [Flash and recovery](../flash-recovery/SKILL.md)
2. Close the CDC serial monitor and set `PORT` to the board's dev CDC device, preferably its `/dev/serial/by-id/` symlink. If `python -c 'import serial'` fails, activate the [ESP-IDF environment](../../esp-idf.md). From the repo root, capture each changed screen or state with `python tools/voxorb_screen.py --port "$PORT" screen "$PNG"`. For interactions, capture before and after `python tools/voxorb_screen.py --port "$PORT" tap "$X" "$Y"`, using LVGL pixel coordinates from the top left. Compare `lsusb -d 303a:564f` before and after and confirm the USB bus and device address match. Open each PNG and confirm it shows the claimed result.
3. Upload the PNGs as native attachments in the PR description. Under `## Evidence`, reference each local PNG with a state label, then pass each path with `--attach` alongside `--body-file` to `gh pr create` or `gh pr edit`. Use the GitHub PR editor to upload files if the CLI lacks `--attach`. Verify that the PR description references a `https://github.com/user-attachments/assets/` URL for each image.
4. For claims about the AMOLED panel or physical touch, also collect evidence from the board itself. The USB PNG captures LVGL output.

## Microphone capture proof

Consult the issue’s acceptance criteria and the [hardware baseline](../../../docs/hardware-baseline.md#microphone-channel-mapping) before asking for a physical test. Carry forward applicable measurements and their status. Repeat a test when the current change or acceptance criteria require fresh evidence.

For a timed ALSA comparison, use one dev board and close other audio captures and serial monitors. Set `PORT` to its dev CDC device and check access after each flash. Use Python with pyserial and keep the same board position, PipeWire output, and volume. Start each run unmuted and confirm the test tone is audible at the board.

```bash
# Baseline firmware
python tools/voxorb_capture.py baseline --port "$PORT" > baseline.json
# Candidate firmware
python tools/voxorb_capture.py candidate --port "$PORT" --baseline-report baseline.json > candidate.json
```

Confirm physical touch before starting the timed candidate run, then follow the four tap cues. Check the exit status and both reports for mute timing and USB continuity. For claims that muting discards buffered samples, run the C capture test from [CI](../../../.github/workflows/tests.yml).

Prove USB enumeration with `lsusb`, `arecord -l`, and a short `arecord` clip from the device. A silent clip shows the device streams, but not audio quality. The board has no serial capture path, so keep raw recordings local and publish measurements or log excerpts.

Use distinct samples in both PCM slots as evidence that the capture path preserves two channels. Use the isolated-tone procedure in the hardware baseline when the claim requires assigning physical microphones to PCM slots. Report the mapping as inconclusive when the measurements fall below the documented threshold.
