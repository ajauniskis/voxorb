# Firmware development

## Build from a clean checkout on Omarchy Linux

The starter targets the Waveshare ESP32-S3-Touch-AMOLED-1.75C. The build pins ESP-IDF **v5.5.6** and the official Waveshare BSP **3.0.1**. ESP-IDF Component Manager reads the committed `dependencies.lock` to select the resolved transitive dependencies. [ESP-IDF v5.5.6](https://github.com/espressif/esp-idf/releases/tag/v5.5.6), [Waveshare BSP 3.0.1](https://components.espressif.com/components/waveshare/esp32_s3_touch_amoled_1_75c/versions/3.0.1/readme).

Install and activate the [pinned ESP-IDF environment](../.agents/esp-idf.md) in Bash. On Omarchy 4.6.0, ESP-IDF uses Python 3.13 alongside the system Python 3.14. [Espressif's Linux setup guide](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32s3/get-started/linux-macos-setup.html).

```bash
git clone https://github.com/ajauniskis/voxorb.git
cd voxorb
idf.py build
```

The build produces the unsigned release app `build/voxorb.bin` and
`build/voxorb.elf`. For distributable firmware, follow
[Signed release artifacts](signed-release.md). The app entry point starts the USB microphone and, when the codec is present, ES7210 capture. Activate ESP-IDF again before building from a new shell.

## Build configs

Every build uses composite USB descriptors with the microphone on interfaces
0–1 and a separate vendor-specific firmware updater. The USB serial is the
board's eFuse MAC. The development build also adds the CDC log port.

- **Dev (`build-dev`):** the configuration used during development. It adds a CDC serial log port on interfaces 2–3 and puts the updater on interface 4. It accepts unsigned development apps. Build it with `idf.py -B build-dev -D SDKCONFIG=sdkconfig.dev -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.dev.defaults" build`. See [dev build with logs](#dev-build-with-logs).
- **Diag (`build-diag`):** development firmware with raw stereo USB capture for the [raw audio baseline](raw-audio-baseline.md). Normal dev and release builds keep the 48 kHz mono microphone, with Raw and Voice modes.
- **Release (`build`):** plain `idf.py build`. The updater is on interface 2 and logs go to UART0. The installed signed app accepts updates signed with its provisioned key.

## OTA development and recovery

The running app writes OTA selection metadata during activation. If that app
was built with rollback disabled, it can mark the new slot undefined even
when the new app has rollback enabled. The new app may boot while the uploader
reports an unconfirmed outcome. Check the running version before retrying.
With a rollback-enabled bootloader and running app, the next upload can
confirm normally.

The CLI checks generated SDK configurations after building. Existing
`sdkconfig` files override defaults. If a check fails, use a fresh checkout
or back up the generated configuration and its build directory before
rebuilding. Dev uses `sdkconfig.dev`, release builds use `sdkconfig`, and
release packaging uses `build/sdkconfig.release`.

Both variants use two 5 MiB OTA slots within the configured 16 MB flash. The
BOOT install image starts the device from `ota_0` and clears any prior OTA boot
selection. If an existing checkout predates this layout, move its generated
`sdkconfig` and `sdkconfig.dev` aside before building so ESP-IDF reads the new
partition and rollback defaults.

To move a release unit to development firmware, use the
[BOOT button and ROM-mode checks](../.agents/skills/flash-recovery/SKILL.md), then
run the following from the pinned ESP-IDF environment over the identified ROM
port. This writes the dev bootloader, partition table, initial OTA metadata,
and app together.

```bash
idf.py -B build-dev -D SDKCONFIG=sdkconfig.dev \
  -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.dev.defaults" -p "$PORT" flash
```

After migrating, take `build-dev/voxorb.bin` through the same
[Linux USB uploader](../INSTALL.md#update-over-usb-on-linux) used for releases.
The board checks the completed app before activation and confirms a pending app
when USB and the microphone initialize within 15 seconds. Confirmation requires
no recording session or microphone input. If startup cannot finish, the board
restarts so the bootloader can return to the previous slot.

For direct recovery to the signed release, flash the merged BOOT binary at
`0x0` as described in [Install VoxOrb](../INSTALL.md#install-manually-on-linux).
With a known matching two-slot layout, a standalone app can also be flashed
from ROM mode at `0x10000` (`ota_0`) or `0x510000` (`ota_1`). The existing
OTA metadata still determines which slot boots. Use the merged image when you
need to reset that selection or provision the layout.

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

Firmware opens the Waveshare BSP microphone at 48 kHz, signed 16-bit stereo, with 33 dB ES7210 input gain. Raw USB audio averages the two channels, applies 12 dB digital gain with S16 saturation, and sends 48 kHz mono. Voice uses PCM slot 0, averages three frames down to 16 kHz, runs ESP-SR 3.0.0 `AFE_TYPE_FD` WebRTC noise suppression with AGC off, linearly upsamples to 48 kHz, then applies the same 4× boost. The default saved Mode is Raw. The pinned ES7210 driver enables MIC1 and MIC2 and uses two standard Philips I²S slots in this mode. The driver uses its multichannel TDM mode for more than two enabled inputs. The capture boundary retains both PCM slots in wire order. Physical microphone placement for each PCM slot remains inconclusive. [Waveshare spectrum analyzer](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75C/tree/c2f5ee1bc721417e126f26630eef7ad45d19d56c/examples/esp-idf/05_Spec_Analyzer)

Standard development and release firmware expose master capture volume in the USB mixer from −50 to 0 dB in 1 dB steps. Raw and Voice share the setting. The next USB buffer uses the selected attenuation before the final S16 clamp, and the microphone screen meters the resulting samples. Firmware boots at 0 dB, which preserves the full 4× boost. The setting stays in RAM across mute, Mode changes, stream restarts, suspend, and USB reconnect while the device remains running. The USB host may apply its own setting. Mute is independent, including at the −50 dB setting. Diagnostic stereo exposes master mute and streams fixed-gain raw PCM slots.

The consumer can read whole frames without blocking. The buffer holds 4,096 frames (about 85 ms) and retains queued frames when new frames arrive at capacity. In Raw, the USB microphone callback reads these stereo frames, averages each pair into one signed 16-bit mono sample, and supplies silence for frames that are not yet available. In Voice, a processing task consumes the stereo frames and the USB callback reads the processed 48 kHz mono output. After a reset, Voice queues an upsampled AFE chunk plus at least 10 ms of audio before the first read. USB receives silence during this startup period. The counters measure USB microphone frames dropped on write or Voice queue overflow, and frames zero-filled on the USB pull. Both counters are logged every 10 seconds during recording. Development CDC state also reports Voice `latency_us`, heap, PSRAM, and CPU busy percent.

Run the native host tests from the repo root.

```bash
uv run --locked voxorb test
```

Run the QEMU smoke test first to prepare the patched USB components used by the native feature-unit checks.

## USB microphone

The firmware enumerates as a USB Audio Class device through `espressif/usb_device_uac` 1.3.2. It has a microphone and no speaker, and every build uses the composite descriptors in `main/usb/`. The version is pinned in `main/idf_component.yml` and `dependencies.lock`. The device has no speaker endpoint. Its one microphone channel is 48 kHz, 16-bit PCM. `sdkconfig.defaults` sets the identity: vendor `303a` (Espressif), product ID `564f`, and product string `VoxOrb`. The product ID is a project choice and isn't registered with Espressif.

The microphone callback streams 48 kHz mono in both Raw and Voice. The descriptor has no feedback endpoint, so the host can't adjust its rate to the board clock. Drift handling is still open. Diagnostic stereo builds stay unprocessed two-slot capture.

Use the **VoxOrb** input's microphone mute in Linux sound settings. A host USB Audio mute write changes the touchscreen and silences the capture stream. The touchscreen sends a USB Audio control-change notification so the host can reread the mute state. This notification is available with the CDC diagnostic port disabled. The ESP32-S3 has no spare IN endpoint when CDC and the updater are both active.

To test two-way sync on an unsigned development unit, build with CDC disabled. Use a fresh SDK config so saved build settings do not override the defaults.

```bash
mute_build=$(mktemp -d)
printf '%s\n' '# CONFIG_VOXORB_USB_CDC_LOG is not set' > "$mute_build/no-cdc.defaults"
idf.py -B "$mute_build" -D SDKCONFIG="$mute_build/sdkconfig" \
  -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.dev.defaults;$mute_build/no-cdc.defaults" build
```

Every build logs to UART0 at 115200 8N1. The V1.0 schematic puts the UART0 signals on test pads, not a header: `TP6` is U0TXD (GPIO43) and `TP5` is U0RXD (GPIO44). Next to them are `GND` and `VCC3V3` pads. Connect a 3.3 V USB-UART adapter with its RX to `TP6`, its TX to `TP5`, and GND to GND. Don't connect the 5 V pad. Confirm these pads on the rev1.1 board before relying on them. TinyUSB owns the USB-Serial/JTAG port, so it has no log console. Use the [flash and recovery skill](../.agents/skills/flash-recovery/SKILL.md).

Check enumeration and a short recording on Linux:

```bash
lsusb -d 303a:564f
arecord -l
arecord -D hw:VoxOrb,0 -f S16_LE -r 48000 -c 1 -d 5 /tmp/voxorb.wav
```

### Dev build with logs

`main/Kconfig.projbuild` defines `VOXORB_USB_CDC_LOG`. The dev overlay `sdkconfig.dev.defaults` turns it on, which adds a CDC serial port on interfaces 2–3 next to the microphone on interfaces 0–1. The release build leaves the CDC port out. The log writer sends each ESP log line to UART0 and also to the CDC port while a host has it open. It drops CDC lines when the buffer is full, so logging never blocks the audio path.

```bash
idf.py -B build-dev -D SDKCONFIG=sdkconfig.dev \
  -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.dev.defaults" build
```

The composite descriptors live in `main/usb/`. The identity is written there too, because the component hides its identity options in this mode. Keep it in sync with `sdkconfig.defaults`.

### Dev screen capture and taps

Close any serial monitor on the dev CDC port and activate the ESP-IDF Python
environment for pyserial. Run this check from the repo root with the tested dev
build on the board. Set `port` to the VoxOrb CDC device, preferably its symlink
under `/dev/serial/by-id/`. The example taps the microphone icon once.

```bash
(
  set -e
  port=/dev/ttyACM0
  proof_dir="$(mktemp -d)"
  usb_before="$(lsusb -d 303a:564f)"
  python tools/voxorb_screen.py --port "$port" screen "$proof_dir/before.png"
  python tools/voxorb_screen.py --port "$port" tap 233 233
  python tools/voxorb_screen.py --port "$port" screen "$proof_dir/after.png"
  if [[ "$(lsusb -d 303a:564f)" != "$usb_before" ]]; then
    echo "VoxOrb disconnected or re-enumerated during the check" >&2
    exit 1
  fi
  printf '%s\nScreenshots in %s\n' "$usb_before" "$proof_dir"
)
```

Open both PNGs and confirm the expected state change. For other interactions,
use the coordinates of the control under test. The check passes when both
screenshots show the expected states and the USB bus and device address match.

Tap coordinates are LVGL pixels from the top left. The tool saves a 466 × 466 PNG
from the active LVGL screen. CDC log output pauses during each framed reply.
The capture shows LVGL output. Checking the AMOLED panel and physical touch
still requires the board.

For a boot animation check, restart with Voice saved and watch the panel as the
bars shrink. Check for black gaps between the bars and a clean microphone icon
after the fade. Check the startup log for `Draw bitmap failed: ESP_ERR_NO_MEM`.
A fresh LVGL snapshot can look correct even when a failed SPI transfer left
old pixels on the panel. The BSP patch limits each transfer to 16 full-width
rows to keep the temporary DMA allocation small.

Read current battery telemetry over the same dev serial connection.

```bash
python tools/voxorb_screen.py --port "$port" battery
```

The reply is `absent`, `unavailable`, or a percentage followed by `charging` or
`idle`. This reads the latest background PMIC sample.

### Read dev device state

Use the dev CDC port with pyserial and close any serial monitor first. Prefer
the board's `/dev/serial/by-id/` symlink, or use its current `/dev/ttyACM*`
node. The commands require VoxOrb dev firmware and a USB data connection.

```bash
python tools/voxorb_state.py --port "$port"
```

`voxorb_state.py` prints one JSON object with `schema_version` 1. Read
`firmware.version` for the installed firmware and `firmware.boot_id` for
the current boot. Other fields are grouped by subsystem.

| Group | Contents |
|---|---|
| `ui` | Supported screens, active screen, dimming, streaming cue, and the values displayed on the microphone screen. |
| `settings` | Supported options, current values, and saved boot preferences, including brightness and indicator (`line`, `bars`, `wave`). |
| `audio` | Effective mute, streaming, host mute synchronization, microphone readiness, peaks, capture errors, Voice latency, heap, PSRAM, and CPU. |
| `usb` | USB data connection, enumeration and suspend state, and the PMIC's VBUS-good reading. |
| `battery` | Battery presence, charge percentage, and charging. |

`null` means a reading is unavailable or the field does not apply to the
active screen. The UI fields describe the latest LVGL state. Live audio and
power fields are sampled separately, so a change can appear there before the
next UI refresh. The initial PMIC sample may take a moment after boot.

### Restart the dev device

Use the same dev CDC port and close any serial monitor first.

```bash
python tools/voxorb_restart.py --port "$port"
```

`voxorb_restart.py` requests a software reboot without uploading firmware or erasing
settings. It interrupts any active recording and is rejected during a firmware
update. The tool waits up to 20 seconds for the same USB serial to answer
with a new boot ID, even if Linux assigns a different tty node. After a
timeout, run `voxorb_state.py` to see which boot is running. Errors go to stderr
and return a nonzero status.

### Guided ALSA board comparison

Use a single USB-connected VoxOrb with dev firmware. Close other audio
captures and serial monitors. Keep the same board position, default PipeWire
playback output, and volume for both runs. Leave the microphone unmuted before
starting each run. The script plays a 750 Hz test tone through that output and
keeps recorded PCM in memory. Confirm that the speaker is audible at the board.

```bash
# With the baseline firmware running
python tools/voxorb_capture.py baseline --port "$port" > baseline.json

# With the candidate firmware running
python tools/voxorb_capture.py candidate --port "$port" --baseline-report baseline.json > candidate.json
```

Set `port` to the dev CDC symlink for each run and check access again after
updating. During the candidate run, follow the four physical tap cues printed
in the terminal. The script performs the later ALSA mute changes itself.
Both reports contain frame counts, exact-zero intervals of at least 10 ms,
USB continuity, and deltas between the first and last in-stream counter
samples. A failed check exits nonzero and includes the reason in the report.
The script checks timing and continuity. Use the native capture test to check
that previously buffered samples are discarded on mute.

### Screen indicator

At startup, nine white bars animate on black at the saved brightness and rotation. Display setup runs alongside USB and microphone startup. The animation lasts at least one second from the first frame, then takes 240 ms to collapse and reveal the next screen. Touch and PWR are ignored during startup. USB or microphone initialization failures show a warning, as does startup still pending after ten seconds. Host enumeration and host mute sync do not gate the animation.

The AMOLED shows the microphone screen while USB is mounted and awake. During USB audio pulls, the panel dims after 30 seconds without touch to a provisional 20% level capped at the selected brightness, and it stays lit while the stream continues, including when muted. Touch restores the selected brightness, and a tap on the visible microphone icon also changes mute. Ending a stream keeps the current brightness for the one-minute idle window. A touch or a new stream restores the selected brightness. After one idle minute without touch, a ready host with no microphone stream blanks the panel at zero brightness. The idle window starts fresh when the host becomes ready, a stream ends, or Settings closes, and it counts from the end of a touch. The first complete tap on a blank panel only wakes the selected brightness and leaves mute unchanged. A later tap on the microphone icon mutes or unmutes VoxOrb. Starting a stream wakes the screen even if VoxOrb is muted. PWR opens Settings directly from the blank panel. A crossed-out icon indicates mute. Side waves indicate streaming independently of mute and color. Color remains a secondary cue: red when muted, green when unmuted and streaming, and gray when unmuted and idle. All three indicators use the peak of the final USB samples over 100 ms on a fixed −48 to 0 dBFS scale. Line shows the current peak. Sound bars scroll the last 16 readings from right to left. Sound wave scales a moving wave by the current peak. The debug field `meter_width_px` reports the equivalent line width for all three styles. The indicator clears during mute and when USB stops pulling audio for 500 ms. The top gauge is centered on the microphone screen and shows battery charge, with green fill and a lightning bolt while charging. The bolt stays visible when charging even if the percentage is unavailable. A crossed-out gauge indicates no battery, and `?` indicates unavailable telemetry. On boot, the crossed-out icon stays for 10 seconds while the microphone screen is visible, then hides both the slash and the empty battery outline. Raw or Voice sits centered under the level indicator. Hiding the no-battery icon leaves the label under the indicator. Time spent on a dark screen or in Settings does not count. Pulling the battery while running shows the no-battery icon again for another 10 visible seconds, then hides it. Wake from idle blank, streaming dim, and leaving Settings do not show it again. Inserting a battery shows the percentage immediately. `?` stays visible. If charging is reported with no battery, the bolt hides with the slash. Waking from connected idle redraws the gauge from the latest PMIC sample and requests a fresh reading.

With **Boot muted** enabled at boot or USB reconnection, VoxOrb stays muted until a tap and skips **Waiting for host mute**. A host unmute request prompts VoxOrb to report that it is still muted. Changing the preference leaves the current session alone.

With **Boot muted** disabled, VoxOrb sends silence and shows **Waiting for host mute** until the host writes its mute state. The first host write applies without a cue. In the Omarchy hardware check, WirePlumber restored an unmuted input by writing to VoxOrb. When the saved input was already muted, WirePlumber left it muted without a write, so VoxOrb stayed silent on the waiting screen. Tap the microphone icon to unmute from that screen. USB suspend and resume keep the current mute state while the connection remains configured.

If USB is inactive at the end of the animation, **No host** appears for three seconds before the AMOLED goes dark. Neither this countdown nor the ten visible seconds for a missing battery includes any of the animation or fade. A later USB disconnect blanks the panel immediately. A local tap shows a USB plug and **No host** for three seconds from the latest tap and leaves a suspended host asleep. The microphone icon returns as soon as the USB connection is active again.

## Verification

Use the [VoxOrb flash and recovery skill](../.agents/skills/flash-recovery/SKILL.md) for flashing and ROM download recovery. ROM download mode enumerates as `303a:1001`, and esptool identifies the ESP32-S3.

Build host: Omarchy 4.6.0 (x86-64) with Python 3.13.18, CMake 4.5.1, Ninja 1.13.2, and the ESP-IDF-installed Xtensa GCC 14.2.0.

ESP-IDF v5.5.6, Waveshare BSP 3.0.1, and `usb_device_uac` 1.3.2 pass `idf.py build`. The build emits upstream CMake policy warnings and three TinyUSB warnings about unused buffers in its audio driver. For OTA layouts, use the [QEMU smoke test](../.agents/skills/qemu/SKILL.md) with
preseeded OTA metadata in the emulator image and 8 MiB emulated PSRAM. The
check requires one `Firmware baseline ready` line on UART0 and fails if the
firmware panics or reboots. The expected USB PHY failure follows because QEMU
has no USB PHY.

### Physical checks pending

The [hardware baseline](hardware-baseline.md#physical-checks) tracks display, touch, and power validation. Establish flash recovery before changing the native USB interface.

Before the OTA layout, the rev1.1 board's USB microphone enumerated as `303a:564f` (`VoxOrb`), ALSA listed it, and a 5-second `arecord` returned 240,000 mono frames of silence without error. Verified on hardware: H1 (enumeration and a silent recording), H4 (BOOT-button reflash over installed firmware), and H5 (a deliberately broken image dropped off USB, and BOOT recovery with a fresh flash enumerated after a power cycle).

The previous single-slot release build (composite, no CDC port) enumerated as `303a:564f` after a power cycle, and a 5-second `arecord` returned 240,000 frames. Enumeration across repeated power cycles is still to confirm. Also pending: raw stereo capture for physical channel mapping, and hardware validation of intelligibility, audio quality, and buffer counters during a 15-second recording ([issue #30](https://github.com/ajauniskis/voxorb/issues/30) H2–H3).
