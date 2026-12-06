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

The build produces `build/voxorb.bin` and `build/voxorb.elf`. The app entry point calls a read-only BSP getter to exercise linkage and logs a boot message. From a new shell, set the Python `PATH` as above and source `export.sh` again before building.

## Board notes

The working hardware assumption is Waveshare **ESP32-S3-Touch-AMOLED-1.75C V1.0**. Confirm the revision on the physical board. [Official board documentation](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C), [Waveshare V1.0 schematic](https://files.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.75C/ESP32-S3-Touch-AMOLED-1.75C-schematic.pdf).

The image uses a 16 MB flash setting. The schematic identifies U2 as `XM25QH128DHIQT` (128 Mbit), and the vendor's v1.0.2 Arduino build uses 16 MB. Waveshare's board documentation lists 32 MB flash and 8 MB PSRAM. Confirm the installed flash capacity during physical bring-up. [Schematic sheet 1](https://files.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.75C/ESP32-S3-Touch-AMOLED-1.75C-schematic.pdf), [XMC flash datasheet](https://www.xmcwh.com/uploads/933/XM25QH128D_Ver1.0.pdf#page=5), [Waveshare v1.0.2](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75C/releases/tag/v1.0.2), [official board specifications](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C#features).

| Interface | ESP32-S3 pins |
| --- | --- |
| Shared I²C | SCL GPIO14, SDA GPIO15 |
| Audio I²S | BCLK GPIO9, MCLK GPIO16, WS GPIO45, TX GPIO8, RX GPIO10 |
| Display QSPI | CLK GPIO38, CS GPIO12, D0–D3 GPIO4–GPIO7, reset GPIO1 |
| Touch | Reset GPIO2, interrupt GPIO11 |
| Speaker amplifier | Enable GPIO46 |
| Native USB | D− GPIO19, D+ GPIO20 |

The BSP header defines the peripheral pins. The schematic shows the native USB wiring and the ES7210 input connections. [BSP 3.0.1 pin definitions](https://github.com/waveshareteam/Waveshare-ESP32-components/blob/fb1948e5d82a6b979b2a410f8680f6600e9e8723/bsp/esp32_s3_touch_amoled_1_75c/include/bsp/esp32_s3_touch_amoled_1_75c.h), [schematic page 1](https://files.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.75C/ESP32-S3-Touch-AMOLED-1.75C-schematic.pdf#page=1).

| ES7210 input | Schematic connection |
| --- | --- |
| MIC1 | PCB **MIC2** via `MIC1_P` and `MIC1_N` |
| MIC2 | PCB **MIC1** via `MIC2_P` and `MIC2_N` |
| MIC3 | Speaker signal for echo cancellation |
| MIC4 | AC-coupled to ground |

The physical inputs describe the analog wiring. Captured PCM slot order is pending a recording from each microphone during audio bring-up. [Schematic page 1](https://files.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.75C/ESP32-S3-Touch-AMOLED-1.75C-schematic.pdf#page=1).

## USB Audio compatibility build

Run the probe in a temporary clean clone with the same activated ESP-IDF environment. Add `espressif/usb_device_uac: "==1.3.2"` under `dependencies` in `main/idf_component.yml`. Append these lines to `sdkconfig.defaults`. [Espressif UAC 1.3.2](https://components.espressif.com/components/espressif/usb_device_uac/versions/1.3.2/readme).

```ini
CONFIG_UAC_SPEAKER_CHANNEL_NUM=0
CONFIG_UAC_MIC_CHANNEL_NUM=1
CONFIG_UAC_SAMPLE_RATE=48000
CONFIG_UAC_BIT_RESOLUTION_16=y
```

Include `usb_device_uac.h` in `main/main.c` and add a call in `app_main()` after the BSP getter so the linker includes the UAC implementation. Then run `idf.py build` in the temporary clone.

```c
uac_device_config_t config = {0};
ESP_ERROR_CHECK(uac_device_init(&config));
```

The probe checks compilation and linking with a microphone-only descriptor configuration. It supplies no microphone samples. USB Audio implementation and host testing are tracked in [issue #6](https://github.com/ajauniskis/voxorb/issues/6).

## Verification

Build host was Omarchy 4.6.0 (x86-64) with Python 3.13.18, CMake 4.5.1, Ninja 1.13.2, and the ESP-IDF-installed Xtensa GCC 14.2.0. Both builds emitted an upstream CMake policy warning.

### Clean-checkout starter build

ESP-IDF v5.5.6 and Waveshare BSP 3.0.1 passed `idf.py build` from a fresh clone. The rebuilt project left `dependencies.lock` unchanged. The ELF contains `bsp_display_get_input_dev`.

### USB Audio dependency build

ESP-IDF v5.5.6, Waveshare BSP 3.0.1, and Espressif UAC 1.3.2 passed `idf.py build` in the temporary clone. The probe resolved TinyUSB `0.19.0~3` and retained all starter component versions. TinyUSB emitted three warnings about unused buffers in the microphone-only configuration.

### Physical checks pending

Confirm the board revision and flash capacity, establish flash recovery, and validate display, touch, battery telemetry, and both microphones including PCM slot order. USB enumeration and wired audio streaming on Linux also await hardware testing.
