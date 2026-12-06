---
name: voxorb-pr-proof
description: Collect and publish proof when opening or updating any VoxOrb pull request.
---

# Prove a VoxOrb PR

1. **Build and boot the PR head.** Run the unattended smoke test in the [VoxOrb QEMU skill](../voxorb-qemu/SKILL.md) from the commit you will push. Record the commit SHA, the build result, and the actual startup log line. Run this for every PR.
2. **Exercise the change.** Check the behavior or outcome the PR claims and capture what you observed. Use a screenshot for a visual change, a targeted test result or log for behavior, and a checked link, rendered output, or transcript of a documented command for documentation and workflow changes. If a claim depends on physical hardware, capture board evidence separately or mark the specific check as pending. The startup log establishes that firmware boots.
3. **Publish the evidence.** Put it under `## Evidence` in the PR body. Include the tested SHA, the commands or steps, the observed result, and a short verbatim excerpt or a reviewer-accessible artifact. Redact secrets and personal data. Record failed or blocked checks and keep the PR in draft while required proof is missing.
4. **Verify the PR.** Confirm the GitHub PR body contains the evidence and its head matches the tested SHA. After a push, rerun the checks and refresh the evidence before requesting review.
