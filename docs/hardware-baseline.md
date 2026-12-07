# Waveshare hardware baseline

Baseline for the Waveshare ESP32-S3-Touch-AMOLED-1.75C in [VoxOrb issue #2](https://github.com/ajauniskis/voxorb/issues/2). The board owner reported the PCB marking as `rev1.1`. The USB flash probe identified an ESP32-S3 silicon revision v0.2 and 32 MB of installed flash.

## Vendor builds

Use the [VoxOrb ESP-IDF setup](development.md#build-from-a-clean-checkout-on-omarchy-linux) to activate ESP-IDF v5.5.6. Both examples come from [Waveshare commit `c2f5ee1`](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75C/tree/c2f5ee1bc721417e126f26630eef7ad45d19d56c/examples/esp-idf), at the revision below. The December 6, 2026 builds used Python 3.13.18 and Espressif Xtensa GCC 14.2.0.

```bash
git clone https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75C.git
cd ESP32-S3-Touch-AMOLED-1.75C
git checkout --detach c2f5ee1bc721417e126f26630eef7ad45d19d56c

(cd examples/esp-idf/01_AXP2101 && idf.py build)
```

The AXP2101 example built without source or configuration changes. It uses its in-tree AXP2101 driver and ESP-IDF components. Its generated image uses the example's default 2 MB flash setting and exposes serial logs over the default secondary USB Serial/JTAG console.

In `examples/esp-idf/02_lvgl_demo_v9/main/main.c`, comment out `lv_demo_benchmark();` and uncomment `lv_demo_widgets();`. The example already enables the widgets demo in `sdkconfig.defaults`. Its flash setting is 32 MB. From the vendor repository root, build with:

```bash
(cd examples/esp-idf/02_lvgl_demo_v9 && idf.py set-target esp32s3 build)
```

| Example | Build status | Application image |
| --- | --- | --- |
| `01_AXP2101` | Pass | `build/axp2101_example.bin` |
| `01_AXP2101` with power-rail settings preserved | Pass | `build/axp2101_example.bin` |
| `02_lvgl_demo_v9` | Pass | `build/lvgl_demo_v9.bin` |

The LVGL build emitted warnings for two demo options absent from the resolved LVGL Kconfig and for conflicting section attributes in upstream LVGL source.

### Resolved LVGL example dependencies

Compare the generated `dependencies.lock` with this list before using a rebuild for comparison. The vendor manifest allows the registry to resolve newer versions. The baseline lockfile SHA-256 is `7c933dbabdb079e613dd27b22111210dd62689ca0f5d2273e5d14cf5f56fad3e`.

| Namespace | Components and versions |
| --- | --- |
| `idf` | 5.5.6 |
| `lvgl` | `lvgl` 9.5.0 |
| `waveshare` | `esp32_s3_touch_amoled_1_75c` 3.0.1, `esp_lcd_touch_cst9217` 2.0.0 |
| `espressif` | `button` 4.2.3, `cmake_utilities` 0.5.3, `esp_codec_dev` 1.5.11, `esp_io_expander` 1.2.1, `esp_lcd_co5300` 2.2.0, `esp_lcd_panel_io_additions` 1.0.1~1, `esp_lcd_touch` 1.2.1, `esp_lv_decoder` 0.5.1, `esp_lv_fs` 1.0.1, `esp_lvgl_adapter` 0.8.0, `esp_mmap_assets` 2.0.1, `esp_new_jpeg` 1.0.2, `freetype` 2.15.0, `knob` 1.1.0, `libpng` 1.6.59~1, `qoi` 0.20260529.0, `zlib` 1.4.0 |

## Physical checks

| Check | Conditions and evidence | Status |
| --- | --- | --- |
| AMOLED rendering | LVGL widgets over USB power, battery disconnected. After a USB power cycle the board owner reported that the dashboard rendered clearly. | Pass |
| Tap | In the USB-powered LVGL widgets demo, open **Profile**, scroll to **Your skills**, tap the **Team player** switch. The board owner confirmed it toggled. | Pass |
| Drag | In the USB-powered LVGL widgets demo, drag the **Experience** slider under **Profile → Your skills** and check the thumb tracks the gesture. The board owner confirmed the slider followed the drag. | Pass |
| USB power telemetry | With the battery disconnected, the unmodified demo rebooted before reporting voltages. The build that preserves rail settings reported 5024 mV VBUS and 3725 mV system voltage in its first settled sample. | Fail with original demo. Pass with rail settings preserved. |
| Charging telemetry | AXP2101 demo with USB and a confirmed compatible battery. Record `getBattVoltage`, `getBatteryPercent`, `isCharging` and `Charger Status`. | Pending |
| USB-to-battery transition | LVGL widgets running with USB and compatible battery attached. Unplug USB and verify the display stays on and a widget still responds to touch. | Pending |
| Battery cold start | Switch the unit completely off with USB disconnected, power on with the PWR button, and verify the widgets render and respond to touch. | Pending |
| Microphone channel mapping | Needs raw stereo capture on the rev1.1 board. The USB microphone exposes the averaged mono signal, which cannot identify physical channel order. | Inconclusive |
| USB microphone enumeration | Firmware from [issue #29](https://github.com/ajauniskis/voxorb/issues/29) flashed over ROM mode. `lsusb` shows `303a:564f` (`VoxOrb`). ALSA lists card `VoxOrb`, and PipeWire lists `alsa_input.usb-Espressif_VoxOrb_12345678-00.mono-fallback` at `s16le 1ch 48000Hz`. `arecord -D hw:VoxOrb,0 -f S16_LE -r 48000 -c 1 -d 5` returned 240,000 frames of silence without error. The descriptor has one IN endpoint, no speaker endpoint, and no feedback endpoint. | Pass (silent) |
| USB microphone streaming (issue #30 H2–H3) | On rev1.1, the board enumerated as `303a:564f` and PipeWire exposed `alsa_input.usb-Espressif_VoxOrb_12345678-00.mono-fallback` at `s16le 1ch 48000Hz`. After tuning, the flashed firmware used 33 dB ES7210 input gain and +12 dB digital gain after stereo averaging, with S16 saturation. Exact recording command: `arecord -D pulse -f S16_LE -r 48000 -c 1 -d 15 /tmp/voxorb-33db-retry.wav`. The 15-second file contained 720,000 frames, peak 5,120, RMS 421.35, and zero clipped samples. The owner judged the speech somewhat clear, slightly quieter, and good enough for now. A previous 37.5 dB take had audible background crackle. The owner accepted this baseline; sensitivity/noise polish is deferred to milestone three. The serial ACL was absent after the last power cycle, so no counters were collected for this take; click/gap-free streaming and near-zero counters were not measured. No WAV files were committed. | Accepted; polish deferred to milestone three |
| USB microphone reflash and recovery | With the USB microphone firmware installed, reflash using the BOOT-button procedure. Then confirm ROM recovery works when the firmware fails to enumerate. | Pending |

### Microphone channel mapping

Diagnostic source: Waveshare [`05_Spec_Analyzer`](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75C/tree/c2f5ee1bc721417e126f26630eef7ad45d19d56c/examples/esp-idf/05_Spec_Analyzer) at pinned commit `c2f5ee1bc721417e126f26630eef7ad45d19d56c`. Capture raw interleaved stereo S16 PCM at 48 kHz, without downmixing or rescaling. For each physical microphone, capture a 5-second quiet window and a 5-second 1 kHz tone window. Generate the tone with `speaker-test -t sine -f 1000 -c 1`; each channel should contain 240,000 frames per window.

For each channel, calculate its baseline-relative increase as `20*log10(tone_RMS / quiet_RMS)`. Accept the physical mic-to-PCM-channel assignment only when the intended channel's increase minus the other channel's increase is at least 6 dB. If it does not meet the threshold, repeat with the tone closer and quieter; if separation remains below threshold, record the result as inconclusive. Record frame counts and both channels' quiet/tone RMS values below. Do not commit audio samples.

| Physical microphone / capture | Quiet frames (ch0 / ch1) | Tone frames (ch0 / ch1) | PCM channel 0: quiet / tone RMS | PCM channel 1: quiet / tone RMS | Gain ch0 / ch1; dominant channel; separation |
| --- | --- | --- | --- | --- | --- |
| MIC1 initial, 10% volume | 240,000 / 240,000 | 240,000 / 240,000 | 19.53 / 686.73 | 19.40 / 648.16 | 30.92 / 30.48 dB; ch0; 0.44 dB |
| MIC1 retry, 5% volume | 240,000 / 240,000 | 240,000 / 240,000 | 14.97 / 342.03 | 14.64 / 322.76 | 27.18 / 26.87 dB; ch0; 0.31 dB |
| MIC2 initial, 10% volume | 240,000 / 240,000 | 240,000 / 240,000 | 16.28 / 50.58 | 16.14 / 63.89 | 9.85 / 11.95 dB; ch1; 2.10 dB |
| MIC2 retry, 5% volume | 240,000 / 240,000 | 240,000 / 240,000 | 15.32 / 97.95 | 14.18 / 94.79 | 16.12 / 16.50 dB; ch1; 0.39 dB |

Playback came from a Razer Nari headphone driver inside the headphone cup enclosing the board, rather than a standalone speaker positioned by one mic in an open setup. The MIC1 retry used the same placement at lower volume; the MIC2 retry moved the driver closer to physical MIC2. Both ES7210 inputs were enabled in the diagnostic runtime. Channel dominance changed as expected across the two trial positions, but all four separations were below the required 6 dB threshold. The cup likely allowed strong acoustic crosstalk between microphones; this is a possible explanation, not a confirmed cause. **Physical mic-to-PCM mapping remains inconclusive.** No PCM samples were committed.

**Schematic expectation only:** PCB MIC2 routes to ES7210 MIC1, and PCB MIC1 routes to ES7210 MIC2. This does not establish PCM channel order.

| ROM download entry | Power fully off, hold BOOT while reconnecting USB, then run `python -m esptool --chip esp32s3 --port /dev/ttyACM0 --after no_reset chip_id`. ROM mode enumerated as `303a:1001` (`Espressif USB JTAG/serial debug unit`); esptool identified ESP32-S3 revision v0.2 in USB-Serial/JTAG mode. | Pass |
| Recovery after TinyUSB | A temporary ESP-IDF 5.5.6 TinyUSB CDC probe enumerated as `303a:4001` (`Espressif Systems Espressif Device`). After a full power-off, holding BOOT while reconnecting USB returned ROM as `303a:1001`; esptool identified ESP32-S3 revision v0.2. The original bootloader, partition table, and app sectors were restored; after watchdog reset, the host again enumerated `303a:1001`. The probe was kept outside the repository. | Pass |

### Observations from the rev1.1 board

Both vendor images flashed and booted over native USB. The unmodified AXP2101 demo logged `Init PMU SUCCESS!`, then `PMU WRITE FAILED!` and an `ESP_ERROR_CHECK` failure in `pmu_init()`.

For the USB-only telemetry retry, remove `axp2101_configure_outputs()` and its call from `examples/esp-idf/01_AXP2101/main/port_axp2101.cpp`, then rebuild and flash with the battery disconnected. This preserves the PMIC's existing DCDC and LDO settings while keeping the ADC and telemetry code. If the stock demo has already run, fully remove USB power with the battery disconnected before the retry. The modified example reported zero on the initial ADC sample and voltage readings on the following iterations.

```text
I (1406) AXP2101: isVbusIn: YES
I (1406) AXP2101: isVbusGood: YES
I (1416) AXP2101: getVbusVoltage: 5024 mV
I (1426) AXP2101: getSystemVoltage: 3725 mV
```

The first LVGL boot after the AXP2101 run left the screen off and logged an I²C pull-up warning. After a 10-second USB power cycle with the battery still disconnected, the warning repeated, then the demo logged `Touch input device registered successfully (IRQ mode: enabled)` and `LVGL task started successfully`.

### USB power and telemetry

1. Inspect and record the marked PCB revision. Begin with the battery disconnected and connect the board using a USB data cable.
2. Run `idf.py -p /dev/ttyACM0 flash monitor` from the directory of the example being tested. Substitute the board's actual serial port. Follow the [Waveshare flashing guide](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C/Firmware-Flashing) if the board needs download mode.
3. For AXP2101, keep a complete repeating telemetry sample from the monitor. The power demo leaves the screen off. For LVGL, capture a photo or video of the rendered widgets and record which controls responded. Exit the monitor with `Ctrl+]` before flashing the next example.

### Battery checks

Check the battery datasheet and connector polarity against the board before installing a battery. The board uses a 3.7 V nominal lithium battery with an MX1.25 two-pin connector. The AXP2101 example configures **400 mA charge current and a 4.2 V target**. The board owner identified the pack as XW 702530 (3.7 V nominal, 500 mAh, 4.2 V charge limit). The charge-current rating for this exact pack could not be verified. The charging, USB-to-battery, and battery cold-start checks remain pending. Proceed only with a battery rated for both settings. Follow the [Waveshare installation tutorial](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C#back-cover-removal-and-battery-installation-tutorial).

1. Power off, unplug USB, and install the confirmed compatible battery. Reconnect USB, run the AXP2101 example and capture the charging telemetry from the monitor. Record the battery model and charging conditions with the readings.
2. Flash the LVGL widgets demo. Confirm a widget responds while USB is connected. Unplug USB and repeat the gesture while watching for a blank screen or restart.
3. Power off fully and start again using the PWR button while USB stays disconnected. Check rendering and repeat the tap and drag. Keep a photo or video for the battery-only tests because unplugging native USB disconnects its serial monitor.

Keep [issue #2](https://github.com/ajauniskis/voxorb/issues/2) open until the required physical checks are complete. Wired USB microphone work can proceed while battery checks are pending.
