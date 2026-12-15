---
name: qemu
description: Build VoxOrb and verify ESP32-S3 firmware startup locally in Espressif QEMU.
---

# VoxOrb QEMU smoke test

Run this after meaningful firmware changes. Activate the pinned ESP-IDF environment from [Firmware development](../../../docs/development.md#build-from-a-clean-checkout-on-omarchy-linux) in Bash and check `idf.py --version`. If `qemu-system-xtensa` is missing, install `qemu-xtensa` with `python "$IDF_PATH/tools/idf_tools.py" install qemu-xtensa`, then activate the environment again.

## Unattended dev smoke test

Run from the repo root. This QEMU build crashes when the bootloader writes its first OTA record and maps all available data address space with its default 32 MiB of PSRAM. For emulation, initialize `ota_0` in a temporary flash image and use 8 MiB of PSRAM. The temporary image is for QEMU only.

```bash
(
  set -e
  idf.py -B build-dev -D SDKCONFIG=sdkconfig.dev \
    -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.dev.defaults" build
  qemu_dir=$(mktemp -d)
  trap 'rm -rf "$qemu_dir"' EXIT
  (
    cd build-dev
    python -m esptool --chip esp32s3 merge_bin --fill-flash-size 16MB \
      --output "$qemu_dir/flash.bin" @flash_args
  )
  python - "$qemu_dir/flash.bin" <<'PY'
import struct
import sys
import zlib
from pathlib import Path

flash = Path(sys.argv[1])
# Read the otadata offset and size from partitions.csv (name, type, subtype, offset, size).
otadata = next(row for row in Path('partitions.csv').read_text().splitlines()
               if row.split(',')[0].strip() == 'otadata')
ota_offset, ota_size = (int(field.strip(), 0) for field in otadata.split(',')[3:5])
image = bytearray(flash.read_bytes())
assert image[ota_offset:ota_offset + ota_size] == b'\xff' * ota_size
seq = struct.pack('<I', 1)
struct.pack_into('<I20sII', image, ota_offset, 1, b'\xff' * 20, 2, zlib.crc32(seq, 0xffffffff))
flash.write_bytes(image)
PY
  qemu_status=0
  timeout 30s idf.py -B build-dev qemu --flash-file "$qemu_dir/flash.bin" \
    --qemu-extra-args='-m 8M' </dev/null >build-dev/qemu-smoke.log 2>&1 || qemu_status=$?
  test "$qemu_status" -eq 124
  grep -F 'Firmware baseline ready' build-dev/qemu-smoke.log
)
```

For a signed release, [package the release artifacts](../../../docs/signed-release.md#package-the-release) into `build/`. Copy the merged BOOT binary to the temporary flash file and pad that file to 16 MiB with `0xFF`. Run the same OTA seed from the repo root and run QEMU with `-B build`.

QEMU reaches `Firmware baseline ready`, then logs `USB microphone initialization failed` because it has no USB PHY. Report the build and startup results for each build variant. Record USB enumeration, microphone, and OTA behavior separately on the Waveshare board.
