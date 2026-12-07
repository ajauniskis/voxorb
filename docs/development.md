# Firmware development

## Build from a clean checkout on Omarchy Linux

The starter targets the Waveshare ESP32-S3-Touch-AMOLED-1.75C. The build pins ESP-IDF **v5.5.6** and the official Waveshare BSP **3.0.1**. ESP-IDF Component Manager reads the committed `dependencies.lock` to select the resolved transitive dependencies. [ESP-IDF v5.5.6](https://github.com/espressif/esp-idf/releases/tag/v5.5.6), [Waveshare BSP 3.0.1](https://components.espressif.com/components/waveshare/esp32_s3_touch_amoled_1_75c/versions/3.0.1/readme).

Install the host tools if needed. Use Bash for setup and activation. On Omarchy 4.6.0, use Python 3.13 for ESP-IDF alongside the system Python 3.14. [Espressif's Linux setup guide](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32s3/get-started/linux-macos-setup.html).

```bash
sudo pacman -S --needed git cmake ninja flex bison pkgconf libusb uv
uv python install --no-bin 3.13.18
export PATH="$(dirname "$(uv python find --managed-python 3.13.18)"):$PATH"

mkdir -p "$HOME/esp"
git clone --branch v5.5.6 --recurse-submodules \
  https://github.com/espressif/esp-idf.git "$HOME/esp/esp-idf-v5.5.6"
"$HOME/esp/esp-idf-v5.5.6/install.sh" esp32s3
source "$HOME/esp/esp-idf-v5.5.6/export.sh"

git clone https://github.com/ajauniskis/voxorb.git
cd voxorb
idf.py --version
idf.py build
```

The build produces `build/voxorb.bin` and `build/voxorb.elf`. The app entry point starts ES7210 capture when the codec is present. From a new shell, set the Python `PATH` as above and source `export.sh` again before building.

## Board notes

The board owner reported the Waveshare **ESP32-S3-Touch-AMOLED-1.75C** PCB marking as `rev1.1`, and the USB flash probe detected 32 MB of installed flash. The VoxOrb starter image uses a 16 MB flash setting. [Hardware baseline](hardware-baseline.md), [official board documentation](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C).

The published Waveshare V1.0 schematic is the reference for the wiring shown below. [Waveshare V1.0 schematic](https://files.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.75C/ESP32-S3-Touch-AMOLED-1.75C-schematic.pdf).

| Interface | ESP32-S3 pins |
| --- | --- |
| Shared I²C | SCL GPIO14, SDA GPIO15 |
| Audio I²S | BCLK GPIO9, MCLK GPIO16, WS GPIO45, TX GPIO8, RX GPIO10 |
| Display QSPI | CLK GPIO38, CS GPIO12, D0–D3 GPIO4–GPIO7, reset GPIO1 |
| Touch | Reset GPIO2, interrupt GPIO11 |
| Speaker amplifier | Enable GPIO46 |
| Native USB | D− GPIO19, D+ GPIO20 |

The BSP header defines the peripheral pins. The V1.0 schematic shows the native USB wiring and the ES7210 input connections. [BSP 3.0.1 pin definitions](https://github.com/waveshareteam/Waveshare-ESP32-components/blob/fb1948e5d82a6b979b2a410f8680f6600e9e8723/bsp/esp32_s3_touch_amoled_1_75c/include/bsp/esp32_s3_touch_amoled_1_75c.h), [schematic page 1](https://files.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.75C/ESP32-S3-Touch-AMOLED-1.75C-schematic.pdf#page=1).

| ES7210 input | Schematic connection |
| --- | --- |
| MIC1 | PCB **MIC2** via `MIC1_P` and `MIC1_N` |
| MIC2 | PCB **MIC1** via `MIC2_P` and `MIC2_N` |
| MIC3 | Speaker signal for echo cancellation |
| MIC4 | AC-coupled to ground |

The physical inputs describe the analog wiring. Captured PCM slot order is pending a recording from each microphone during audio bring-up. [Schematic page 1](https://files.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.75C/ESP32-S3-Touch-AMOLED-1.75C-schematic.pdf#page=1).

## Microphone capture

Firmware opens the Waveshare BSP microphone at 48 kHz, signed 16-bit stereo, with the vendor spectrum analyzer's 24 dB input gain. The pinned ES7210 driver enables MIC1 and MIC2 and uses two standard Philips I²S slots in this mode. The driver uses its multichannel TDM mode for more than two enabled inputs. The capture boundary retains both PCM slots in wire order. Physical microphone placement for each PCM slot remains inconclusive. [Waveshare spectrum analyzer](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75C/tree/c2f5ee1bc721417e126f26630eef7ad45d19d56c/examples/esp-idf/05_Spec_Analyzer)

The consumer can read whole frames without blocking. The buffer holds 2,048 frames (about 43 ms) and retains queued frames when new frames arrive at capacity. The counters measure frames dropped on write and frames unavailable on read. Both counters are logged every 10 seconds. With no consumer, the buffer fills and the overrun count increases as expected.

Run the host capture-boundary test from the repo root.

```bash
cc -std=c11 -Wall -Wextra -Werror -I main main/audio_capture.c \
  tests/audio_capture_test.c -o /tmp/voxorb-capture-test
/tmp/voxorb-capture-test
```

### Local board recording

Use the [VoxOrb flash and recovery skill](../.agents/skills/flash-recovery/SKILL.md) for both flashes. Close any serial monitor before flashing and confirm the board's USB Serial/JTAG port. If the running firmware no longer exposes that port, follow the ROM download procedure in the skill.

First build the normal image from the intended checkout with `idf.py build`. In a separate disposable checkout of the same revision, build the serial diagnostic with the production capture producer. The diagnostic sends audio after an explicit host command.

```bash
(
set -e
python - <<'PYTHON'
from pathlib import Path

cmake = Path("main/CMakeLists.txt")
app = Path("main/main.c")
registration = cmake.read_text()
source = app.read_text()
normal_registration = 'idf_component_register(SRCS "main.c" "audio_capture.c" PRIV_REQUIRES log)'
normal_entry = "void app_main(void)\n"
normal_loop = """    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        const audio_capture_stats_t stats = audio_capture_stats();
        ESP_LOGI(TAG, "Capture buffer frames: underrun=%u overrun=%u",
                 stats.underrun_frames, stats.overrun_frames);
    }
"""
if (registration.count(normal_registration) != 1
        or source.count(normal_entry) != 1
        or source.count(normal_loop) != 1):
    raise SystemExit("Snapshot recipe no longer matches the firmware")

cmake.write_text(registration.replace(normal_registration,
    'idf_component_register(SRCS "main.c" "audio_capture.c" "mic_snapshot.c" '
    'PRIV_REQUIRES log esp_driver_usb_serial_jtag)'))
app.write_text(source.replace(normal_entry, "void mic_snapshot(void);\n\n" + normal_entry)
    .replace(normal_loop, "    mic_snapshot();\n"))
Path("main/mic_snapshot.c").write_bytes(Path("tools/mic_snapshot.c").read_bytes())
PYTHON
cat > sdkconfig.snapshot.defaults <<'CONFIG'
CONFIG_SPIRAM=y
CONFIG_SPIRAM_MODE_OCT=y
CONFIG_ESP_CONSOLE_SECONDARY_NONE=y
CONFIG
idf.py -B build-snapshot -D SDKCONFIG=sdkconfig.snapshot \
  -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.snapshot.defaults' build
)
```

Set `PORT` to the detected USB Serial/JTAG port before flashing, for example `/dev/ttyACM0`.

```bash
idf.py -B build-snapshot -D SDKCONFIG=sdkconfig.snapshot \
  -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.snapshot.defaults' -p "$PORT" flash
```

If the board stays in ROM mode after flashing, release **BOOT** and fully power-cycle it. Check the port again before recording. Run the following from the activated ESP-IDF environment for each five-second recording. Pick a fresh filename for each window and keep the result outside the checkout.

```bash
umask 077
python - "$PORT" /tmp/voxorb-quiet.s16le <<'PYTHON'
import sys
from pathlib import Path

import serial

port, output = sys.argv[1:]
expected_bytes = 5 * 48000 * 2 * 2
with serial.Serial(port, timeout=15, write_timeout=2) as board:
    board.reset_input_buffer()
    board.write(b"?")
    if board.readline() != b"VOXORB_READY\n":
        raise SystemExit("Snapshot diagnostic did not respond")
    board.write(b"R")
    if board.readline() != b"VOXORB_PCM\n":
        raise SystemExit("Snapshot failed, timed out, or lost capture data")
    audio = board.read(expected_bytes)
    if len(audio) != expected_bytes:
        raise SystemExit(f"Incomplete snapshot: {len(audio)} bytes")
with Path(output).open("xb") as sample:
    sample.write(audio)
PYTHON
```

Each successful file contains 240,000 interleaved frames. Use `aplay -t raw -f S16_LE -r 48000 -c 2 /tmp/voxorb-quiet.s16le` to listen. Follow the [hardware baseline](hardware-baseline.md#microphone-channel-mapping) for repeated quiet and isolated 1 kHz captures. Record speech at 20–60 cm with typical keyboard or fan noise before choosing a channel or changing gain.

After collecting local evidence, return to the original checkout and restore its normal firmware. Close any serial monitor and confirm `PORT` again.

```bash
idf.py build && idf.py -p "$PORT" flash monitor
```

Confirm `Firmware baseline ready` and `ES7210 capture started at 48000 Hz, 16-bit stereo`, then exit the monitor with **Ctrl+]**. If the flash leaves the board in ROM mode, exit the monitor, release **BOOT**, fully power-cycle, check the port, and run `idf.py -p "$PORT" monitor` to verify startup.

## USB Audio compatibility build

Run the probe in a temporary clean clone with the same activated ESP-IDF environment. Add `espressif/usb_device_uac: "==1.3.2"` under `dependencies` in `main/idf_component.yml`. Append these lines to `sdkconfig.defaults`. [Espressif UAC 1.3.2](https://components.espressif.com/components/espressif/usb_device_uac/versions/1.3.2/readme).

```ini
CONFIG_UAC_SPEAKER_CHANNEL_NUM=0
CONFIG_UAC_MIC_CHANNEL_NUM=1
CONFIG_UAC_SAMPLE_RATE=48000
CONFIG_UAC_BIT_RESOLUTION_16=y
```

Include `usb_device_uac.h` in `main/main.c` and add a call in `app_main()` at the start so the linker includes the UAC implementation. Then run `idf.py build` in the temporary clone.

```c
uac_device_config_t config = {0};
ESP_ERROR_CHECK(uac_device_init(&config));
```

The probe checks compilation and linking with a microphone-only descriptor configuration. It supplies no microphone samples. USB Audio implementation and host testing are tracked in [issue #6](https://github.com/ajauniskis/voxorb/issues/6).

## Verification

Use the [VoxOrb flash and recovery skill](../.agents/skills/flash-recovery/SKILL.md) for normal flashing and ROM download recovery. A temporary, uncommitted TinyUSB CDC probe enumerated as `303a:4001`; ROM recovery enumerated as `303a:1001` and esptool identified the ESP32-S3. The original flash sectors were restored after the check.

Build host was Omarchy 4.6.0 (x86-64) with Python 3.13.18, CMake 4.5.1, Ninja 1.13.2, and the ESP-IDF-installed Xtensa GCC 14.2.0. Both builds emitted an upstream CMake policy warning.

### Clean-checkout starter build

ESP-IDF v5.5.6 and Waveshare BSP 3.0.1 passed `idf.py build` from a fresh clone. The rebuilt project left `dependencies.lock` unchanged. The ELF contains `bsp_display_get_input_dev`.

### USB Audio dependency build

ESP-IDF v5.5.6, Waveshare BSP 3.0.1, and Espressif UAC 1.3.2 passed `idf.py build` in the temporary clone. The probe resolved TinyUSB `0.19.0~3` and retained all starter component versions. TinyUSB emitted three warnings about unused buffers in the microphone-only configuration.

### Physical checks pending

The [hardware baseline](hardware-baseline.md#physical-checks) tracks display, touch, and power validation. Establish flash recovery before changing the native USB interface. Both microphones, PCM slot order, USB Audio enumeration, and wired audio streaming on Linux still require hardware testing.
