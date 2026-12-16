# VoxOrb agent instructions

- **CLI.** Use the [project-local VoxOrb CLI](.agents/host-tools.md) for device commands and firmware builds.
- **Firmware.** Use the pinned ESP-IDF toolchain and official Waveshare BSP for the ESP32-S3-Touch-AMOLED-1.75C. Check pin assignments and mic routing against the exact board’s BSP and schematic.
- **Roadmap.** Use `gh` for VoxOrb issues and milestones. Read blockers and acceptance criteria before implementation. Validate wired USB microphone streaming before advanced UI, HID, or wireless work. Keep wired audio compatible with standard Linux drivers and usable without a host daemon.
- **Build and boot.** Follow the [QEMU skill](.agents/skills/qemu/SKILL.md) after meaningful firmware changes and for emulated startup checks.
- **Flash and recovery.** Follow the [flash-recovery skill](.agents/skills/flash-recovery/SKILL.md) when flashing, diagnosing board access, or changing native USB.
- **Read device state.** Use the [state skill](.agents/skills/state/SKILL.md) to query a running dev board.
- **Restart the device.** Use the [restart skill](.agents/skills/restart/SKILL.md) to reboot a running dev board.
- **PR proof.** Follow the [proof skill](.agents/skills/prove/SKILL.md) when opening or updating any PR, including docs-only changes.
