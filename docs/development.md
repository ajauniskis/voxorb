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

The build produces `build/voxorb.bin` and `build/voxorb.elf`. The app entry point starts the USB microphone and, when the codec is present, ES7210 capture. From a new shell, set the Python `PATH` as above and source `export.sh` again before building.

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

The consumer can read whole frames without blocking. The buffer holds 2,048 frames (about 43 ms) and retains queued frames when new frames arrive at capacity. The counters measure frames dropped on write and frames unavailable on read. Both counters are logged every 10 seconds. The USB microphone does not read this buffer yet, so the buffer fills and the overrun count increases.

Run the host capture-boundary test from the repo root.

```bash
cc -std=c11 -Wall -Wextra -Werror -I main main/audio_capture.c \
  tests/audio_capture_test.c -o /tmp/voxorb-capture-test
/tmp/voxorb-capture-test
```

## USB microphone

The firmware enumerates as a microphone-only USB Audio Class device through `espressif/usb_device_uac` 1.3.2. The version is pinned in `main/idf_component.yml` and `dependencies.lock`. The device has no speaker endpoint. Its one microphone channel is 48 kHz, 16-bit PCM. `sdkconfig.defaults` sets the identity: vendor `303a` (Espressif), product ID `564f`, and product string `VoxOrb`. The product ID is a project choice and isn't registered with Espressif.

The microphone callback returns silence. The capture buffer isn't connected to USB yet, which comes in a later slice of [issue #6](https://github.com/ajauniskis/voxorb/issues/6). The descriptor has no feedback endpoint, so the host can't adjust its rate to the board clock. Drift handling is still open.

The firmware logs to UART0. The USB-Serial/JTAG secondary console is disabled because TinyUSB owns that port, so the board exposes no serial port over USB. Flash it with the BOOT-button ROM procedure in the [flash and recovery skill](../.agents/skills/flash-recovery/SKILL.md).

Check enumeration and a short recording on Linux:

```bash
lsusb -d 303a:564f
arecord -l
arecord -D hw:VoxOrb,0 -f S16_LE -r 48000 -c 1 -d 5 /tmp/voxorb.wav
```

## Verification

Use the [VoxOrb flash and recovery skill](../.agents/skills/flash-recovery/SKILL.md) for flashing and ROM download recovery. ROM download mode enumerates as `303a:1001`, and esptool identifies the ESP32-S3.

Build host: Omarchy 4.6.0 (x86-64) with Python 3.13.18, CMake 4.5.1, Ninja 1.13.2, and the ESP-IDF-installed Xtensa GCC 14.2.0.

ESP-IDF v5.5.6, Waveshare BSP 3.0.1, and `usb_device_uac` 1.3.2 pass `idf.py build`. The build emits upstream CMake policy warnings and three TinyUSB warnings about unused buffers in its microphone-only audio driver. QEMU boots to `Firmware baseline ready`, then logs `USB microphone initialization failed` because QEMU has no USB PHY.

### Physical checks pending

The [hardware baseline](hardware-baseline.md#physical-checks) tracks display, touch, and power validation. Establish flash recovery before changing the native USB interface.

On the rev1.1 board, the USB microphone enumerates as `303a:564f` (`VoxOrb`), ALSA lists it, and a 5-second `arecord` returns 240,000 mono frames of silence without error. Pending: a BOOT-button reflash, BOOT recovery when enumeration fails, both microphones and PCM slot order, and audible streaming ([issue #6](https://github.com/ajauniskis/voxorb/issues/6) H2–H3).
