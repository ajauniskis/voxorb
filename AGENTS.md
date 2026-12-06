# VoxOrb agent instructions

- **Firmware:** Read [the project plan](docs/PLAN.md) before changing firmware or choosing components. Use ESP-IDF and the official Waveshare BSP for the ESP32-S3-Touch-AMOLED-1.75C. Check pin assignments and microphone channel mapping against the BSP and schematic for that exact board.
- **Roadmap:** Use `gh` for VoxOrb issues and milestones. Read the issue's blockers and acceptance criteria before implementation. Bring up the board and validate wired USB microphone streaming before advanced UI, HID, or wireless work.
- **USB:** Keep wired audio compatible with standard Linux audio drivers and usable without a host daemon. Establish a USB recovery path before flashing firmware that changes the native USB interface.
- **Verification:** Run the firmware build after meaningful firmware changes once the build is available. Report build results and physical hardware results separately, and list hardware checks still pending.
- **Emulation:** Use the [VoxOrb QEMU skill](.agents/skills/voxorb-qemu/SKILL.md) to build and check firmware startup without a board.
- **PR proof:** Every PR, including docs-only changes, requires a build and boot in QEMU and evidence of the change in the PR body. Follow the [VoxOrb PR proof skill](.agents/skills/voxorb-pr-proof/SKILL.md) when opening or updating a PR.
