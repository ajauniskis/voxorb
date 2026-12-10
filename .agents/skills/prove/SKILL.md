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

1. Flash the tested dev build and capture PNGs of every changed screen or visible state over USB CDC. Reproduce the relevant interaction and capture matching before and after views when replacing an existing visual. [Flash and recovery](../flash-recovery/SKILL.md) · [Capture and tap commands](../../../docs/development.md#dev-screen-capture-and-taps)
2. Open each PNG and confirm it shows the claimed result. Embed the screenshots under `## Evidence` with state labels and reviewer-accessible URLs.
3. For claims about the AMOLED panel or physical touch, also collect evidence from the board itself. The USB PNG captures LVGL output.

## Microphone capture proof

Consult the issue’s acceptance criteria and the [hardware baseline](../../../docs/hardware-baseline.md#microphone-channel-mapping) before asking for a physical test. Carry forward applicable measurements and their status. Repeat a test when the current change or acceptance criteria require fresh evidence.

Prove USB enumeration with `lsusb`, `arecord -l`, and a short `arecord` clip from the device. A silent clip shows the device streams, but not audio quality. The board has no serial capture path, so keep raw recordings local and publish measurements or log excerpts.

Use distinct samples in both PCM slots as evidence that the capture path preserves two channels. Use the isolated-tone procedure in the hardware baseline when the claim requires assigning physical microphones to PCM slots. Report the mapping as inconclusive when the measurements fall below the documented threshold.
