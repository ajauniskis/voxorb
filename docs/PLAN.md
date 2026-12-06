# VoxOrb — Project Handoff

## 1. Project overview

VoxOrb is a custom ESP32-S3-based desktop microphone with an integrated AMOLED touchscreen, primarily intended for:

- AI speech-to-text and dictation.
- Dictating prompts to coding agents.
- Discord voice communication.
- Desktop microphone functionality.
- Touch-based microphone and dictation controls.

The primary host is a Linux computer running Omarchy, using PipeWire and Voxtype.

The goal is to create a polished, self-contained hardware product rather than a collection of applications and services.

**VoxOrb is a microphone first and a smart desktop accessory second. Audio quality, reliability and simplicity take priority over everything else.**

## 2. Hardware

The following device has already been purchased:

**Waveshare ESP32-S3-Touch-AMOLED-1.75C**

Hardware capabilities:

- ESP32-S3 dual-core processor.
- 32 MB flash.
- 8 MB PSRAM.
- 1.75-inch AMOLED touchscreen, 466 × 466 resolution.
- CO5300 display controller.
- CST9217 touch controller.
- Dual microphones.
- ES7210 audio ADC.
- ES8311 audio codec.
- AXP2101 power management.
- Rechargeable battery support.
- Native USB-C connectivity.
- Wi-Fi.
- Bluetooth LE.

Use the documentation and board support package for the exact **1.75C** model. Do not confuse it with the non-C variant or other Waveshare display boards.

Verify hardware revisions, pin assignments, microphone channel mappings and peripheral configurations against the official board support package and schematic.

## 3. Architectural principles

These are hard requirements:

- One Git repository named `voxorb`.
- One firmware binary for normal operation.
- Wired USB functionality must be completely plug-and-play.
- No mandatory host-side daemon.
- No custom Linux drivers.
- No mandatory desktop application.
- No cloud dependency.
- All microphone processing and device controls should run on the ESP32.
- Transcription itself is performed by existing host applications.
- Prioritize existing libraries and vendor-supported components over custom implementations.
- Avoid premature abstractions and unnecessary complexity.
- Wireless functionality is optional and should not complicate the wired implementation.

When connected over USB, the operating system should recognize VoxOrb as a standard USB microphone and, eventually, a USB HID keyboard.

It should work with any application that accepts standard microphone input.

## 4. Technology stack

| Component | Technology |
|---|---|
| Firmware framework | ESP-IDF |
| Programming language | C/C++ |
| Board support | Official Waveshare BSP |
| Audio capture | I2S/TDM + ES7210 |
| USB audio | TinyUSB / Espressif USB Audio Class component |
| USB controls | TinyUSB HID |
| Audio processing | ESP-SR Audio Front-End |
| Display and touch | LVGL |
| Persistent settings | NVS |
| Task scheduling | FreeRTOS |
| Primary host | Omarchy Linux |
| Host audio | ALSA / PipeWire |
| Host transcription | Voxtype |
| Build system | CMake / ESP-IDF |

Choose a mutually compatible, stable ESP-IDF and component version combination. Pin dependency versions for reproducible builds.

Do not automatically select the newest version of every dependency.

## 5. System architecture

    Dual microphones
           |
       ES7210 ADC
           |
       I2S / TDM
           |
    Audio capture task
           |
    Audio processing pipeline
           |
      Firmware mute
           |
     USB audio buffer
           |
      USB Audio Class
           |
          USB-C
           |
      Linux / PipeWire
           |
     Discord / Voxtype

Additional control paths:

    Touchscreen
         |
    Device controller
         |
         +-- Microphone mute
         +-- Audio configuration
         +-- USB HID shortcuts
         +-- Display state

Audio metrics should be provided to the display independently of USB audio delivery.

Display rendering must never block or interfere with audio capture and streaming.

## 6. USB Audio

The first and most important functionality is a working USB microphone.

Use standard USB Audio Class, preferably Espressif's existing UAC 2.0 implementation, subject to compatibility testing.

Initial target format:

- PCM.
- Signed 16-bit samples.
- 48 kHz sample rate.
- Mono output.
- Continuous real-time streaming.

Internally, capture both microphone channels independently to preserve the ability to perform dual-channel processing.

The initial implementation may select the better microphone or perform a basic downmix before introducing advanced processing.

Requirements:

- Device appears as `VoxOrb` in the operating system.
- Automatically enumerates as a standard USB microphone.
- Works with ALSA and PipeWire.
- Compatible with Discord and Voxtype.
- No audible clicks, gaps or distortion during normal operation.
- Handles USB disconnection and reconnection.
- Handles host suspend and resume.
- Uses bounded audio buffers.
- Handles capture and USB clock drift appropriately.
- Avoids unnecessary memory allocations in real-time audio paths.
- Exposes diagnostic counters for audio underruns and overruns.

Do not implement USB speaker output in the initial version.

## 7. Audio processing

Audio quality is a core product requirement.

The primary use case is normal desktop speaking distance, approximately 20–60 cm, potentially with keyboard noise, computer fans and background conversations.

Evaluate the ESP-SR Audio Front-End for:

- Dual-microphone processing.
- Blind source separation.
- Noise suppression.
- Automatic gain control.
- Voice activity detection.
- Directional voice isolation where supported by the hardware.

Do not assume that dual microphones automatically provide effective beamforming or noise cancellation.

Validate the actual microphone layout, channel order and signal quality.

Provide at least two audio modes eventually:

### Raw mode

- Minimal processing.
- Useful for debugging.
- Allows host applications to apply their own noise suppression.
- Serves as an audio quality baseline.

### Voice mode

- Noise suppression.
- Appropriate gain control.
- Dual-microphone processing where beneficial.
- Optimized for intelligible speech and transcription.

ESP-SR AFE generally operates on 16 kHz audio. If using a 48 kHz USB audio endpoint, implement proper resampling where necessary or select a suitable supported USB audio format.

Do not assume that upsampling a processed 16 kHz signal restores lost audio bandwidth.

Evaluate the trade-offs between speech intelligibility, latency and audio fidelity.

Avoid aggressive processing that makes speech sound robotic or removes parts of words.

Acoustic echo cancellation is not a priority because the device is primarily a microphone. Proper AEC requires a playback reference signal, which may not be available in microphone-only mode.

## 8. Microphone privacy and mute

Implement firmware-level microphone muting.

When muted:

- No captured speech should reach the USB host.
- Replace outgoing microphone samples with silence.
- Clear pending audio buffers as appropriate.
- Keep the USB microphone enumerated.
- Display an obvious muted state.

The microphone must not disappear from Discord or other applications when muted.

The mute state must have a single authoritative source within the firmware.

This is firmware-level privacy control, not a physical microphone disconnect. Do not describe it as a hardware kill switch.

## 9. Touchscreen UI

Use LVGL and design a minimalist interface inspired by Omarchy and Tokyo Night themes.

The device should look like a finished desktop accessory, not a development board running a demo.

Design principles:

- Dark or true-black AMOLED background.
- Large, readable controls.
- Minimal visual clutter.
- Smooth but lightweight animations.
- High-contrast microphone status.
- Touch targets suitable for quick interaction.
- Configurable display timeout and brightness.
- AMOLED burn-in mitigation.
- Audio processing takes priority over rendering.

### Main screen

Display:

- Microphone state.
- Live audio waveform or volume meter.
- USB connection status.
- Battery percentage.
- Active audio processing mode.

### Device states

**Ready**

- Blue accent color.
- Microphone icon.
- Ready for audio capture.

**Microphone active**

- Green accent color.
- Animated waveform or audio level.
- Indication that USB audio streaming is active.

**Dictation**

- Green accent color.
- Recording duration.
- Animated waveform.
- Clear stop control.

**Muted**

- Red accent color.
- Crossed-out microphone icon.
- Obvious muted label.

**Disconnected**

- Neutral or gray accent color.
- USB disconnected indicator.

**Processing — future enhancement**

- Amber accent color.
- Transcription processing animation.
- Requires actual host-side status feedback.

Without host feedback, the firmware cannot reliably know whether Voxtype is transcribing or Discord is actively transmitting voice. Do not display inferred application states as confirmed states.

## 10. Touch interactions

Proposed initial interactions:

| Gesture | Action |
|---|---|
| Tap microphone control | Mute/unmute |
| Tap dictation control | Start/stop host dictation |
| Hold push-to-talk control | Send key-down until released |
| Swipe horizontally | Switch between main screen and settings |
| Open settings | Configure device |

Gesture assignments can evolve during implementation.

Prioritize explicit microphone and dictation controls over hidden gestures that are difficult to discover.

## 11. USB HID and Omarchy integration

After USB microphone functionality is stable, introduce a USB HID keyboard interface.

The device should become a composite USB Audio + HID device using a single USB stack.

This enables touch controls to trigger existing desktop keyboard shortcuts without installing dedicated VoxOrb software.

Potential functionality:

- Start and stop Voxtype dictation.
- Push-to-talk.
- Discord keyboard shortcuts.
- Custom user-configurable shortcuts.

Requirements:

- Proper key-down and key-up handling.
- No stuck modifiers.
- Correct release behavior during disconnects and mode changes.
- No unexpected keyboard events on startup.
- Configurable shortcuts.
- Compatibility with Linux desktop environments.

Inspect the user's installed Omarchy version and existing Voxtype keybindings before choosing default shortcuts.

If necessary, document a simple optional host keybinding configuration.

Do not add a mandatory daemon just to trigger commands.

## 12. Settings

Store device configuration in ESP32 NVS.

Potential settings:

- Microphone gain.
- Audio processing mode.
- Noise suppression.
- Automatic gain control.
- Display brightness.
- Display timeout.
- Dictation shortcut.
- Push-to-talk shortcut.
- Theme accent color.
- Startup mute behavior.

Provide sensible defaults.

Avoid exposing low-level audio parameters unless they provide practical user value.

## 13. Wireless connectivity — future feature

Wireless functionality is desirable but not required for the initial release.

The ESP32-S3 supports Bluetooth LE but does not support standard Bluetooth headset microphone profiles or standard LE Audio functionality.

Do not attempt to implement a conventional Bluetooth microphone profile on this hardware.

The proposed future wireless architecture is:

    VoxOrb
       |
    Audio capture and processing
       |
    Wi-Fi audio transport
       |
    Optional Linux receiver
       |
    PipeWire virtual microphone
       |
    Desktop applications

Potential technologies:

- UDP/RTP audio transport.
- PCM initially.
- Opus compression if justified.
- Jitter buffering.
- Device discovery.
- Secure pairing and authenticated transport.
- Automatic reconnection.
- Battery monitoring.

A host-side receiver is acceptable for optional wireless mode only.

Bluetooth LE may eventually be used for configuration or device discovery.

Do not implement wireless functionality until wired audio quality and stability are satisfactory.

## 14. Repository structure

Suggested initial structure:

    voxorb/
    ├── main/
    │   ├── audio/
    │   │   ├── capture/
    │   │   └── processing/
    │   ├── usb/
    │   │   ├── uac/
    │   │   └── hid/
    │   ├── ui/
    │   │   ├── screens/
    │   │   └── widgets/
    │   ├── board/
    │   ├── settings/
    │   ├── main.cpp
    │   ├── idf_component.yml
    │   └── CMakeLists.txt
    ├── components/
    ├── tests/
    ├── docs/
    │   ├── architecture.md
    │   ├── hardware.md
    │   ├── development.md
    │   └── roadmap.md
    ├── sdkconfig.defaults
    ├── CMakeLists.txt
    ├── AGENTS.md
    ├── README.md
    └── .gitignore

This structure is a suggestion, not a strict requirement.

Create modules as functionality is introduced. Do not populate the repository with unnecessary empty abstractions.

## 15. Development roadmap

### Milestone 0 — Hardware bring-up

- Inspect official hardware documentation.
- Select compatible ESP-IDF and library versions.
- Set up a reproducible build environment.
- Build and run official Waveshare examples.
- Verify display and touch.
- Verify both microphone channels.
- Verify power management and battery telemetry.
- Document flashing and recovery procedures.
- Verify a recovery path after switching native USB to TinyUSB.

### Milestone 1 — USB microphone (v0.1)

- Implement continuous microphone capture.
- Implement USB Audio Class.
- Stream real microphone audio to Linux.
- Test audio recording through ALSA and PipeWire.
- Test Voxtype and Discord.
- Verify stability and reconnect behavior.

This milestone is the highest priority.

Do not proceed to advanced UI or wireless implementation until this works.

### Milestone 2 — Touchscreen and mute (v0.2)

- Implement LVGL main screen.
- Display live audio levels.
- Implement firmware-level mute.
- Display USB connection status.
- Display battery status.
- Ensure UI rendering does not interfere with audio streaming.

### Milestone 3 — Audio quality (v0.3)

- Validate microphone channels independently.
- Evaluate dual-channel processing.
- Integrate ESP-SR where beneficial.
- Implement raw and processed audio modes.
- Test gain control.
- Compare recordings with and without processing.
- Test keyboard noise rejection and desktop speaking distances.
- Measure processing latency and resource usage.

### Milestone 4 — USB HID (v0.4)

- Implement composite USB Audio + HID.
- Implement dictation shortcuts.
- Implement push-to-talk.
- Verify Omarchy integration.
- Verify that HID activity does not interrupt USB audio.

### Milestone 5 — Product polish (v0.5)

- On-device settings.
- Persistent configuration.
- Improved UI.
- Battery management.
- Display power saving.
- Stability testing.
- Firmware release packaging.
- End-user installation documentation.

### Milestone 6 — Wireless mode (v0.6+)

- Evaluate Wi-Fi audio transport.
- Implement an optional Linux receiver.
- Expose a PipeWire virtual microphone.
- Implement wireless configuration and secure pairing.
- Evaluate latency and battery life.

## 16. Testing strategy

A successful compilation is not sufficient evidence that the hardware works.

### Automated testing

- Audio sample conversion.
- Audio buffer handling.
- Gain and mute behavior.
- State transitions.
- Configuration persistence.
- HID key event generation.
- Firmware compilation in CI.

### Hardware testing

Use standard Linux tools:

    lsusb
    arecord -l
    wpctl status
    pactl list sources short

Inspect supported ALSA hardware parameters and record sample audio:

    arecord -D plughw:CARD=VoxOrb,DEV=0 \
      -f S16_LE -r 48000 -c 1 -d 15 test.wav

The actual ALSA card identifier and supported parameters must be verified.

Test scenarios:

- Normal speech.
- Quiet speech.
- Loud speech.
- Speech at 20, 40 and 60 cm.
- Mechanical keyboard typing.
- Background noise.
- USB unplug/replug.
- Host sleep and resume.
- Continuous streaming for at least 60 minutes.
- Repeated mute/unmute.
- Touchscreen animations during audio streaming.
- Simultaneous HID events and audio streaming.

Compare raw and processed recordings using repeatable conditions.

Track:

- Audio latency.
- Audio dropouts.
- Buffer underruns and overruns.
- Clipping.
- CPU utilization.
- Available internal RAM and PSRAM.
- Firmware size.
- Battery consumption where applicable.

Clearly distinguish between automated tests, hardware-verified tests and tests awaiting physical hardware.

Never report a hardware test as passed if it was not performed.

## 17. MVP acceptance criteria

The first MVP is complete when:

- [ ] Firmware builds reproducibly.
- [ ] Firmware can be flashed onto the purchased board.
- [ ] Both physical microphones can be captured.
- [ ] Linux recognizes VoxOrb as a standard USB microphone.
- [ ] Audio is intelligible and free from obvious distortion.
- [ ] PipeWire recognizes the microphone.
- [ ] Discord can use the microphone.
- [ ] Voxtype can use the microphone.
- [ ] Audio streams continuously for 60 minutes without observed dropouts.
- [ ] USB reconnect works.
- [ ] Firmware-level mute works.
- [ ] No mandatory host-side software is required.
- [ ] Build, flashing, testing and recovery instructions are documented.

A polished UI, advanced audio processing, USB HID and wireless functionality are not required to validate the initial USB microphone milestone.

## 18. Official resources

### Waveshare

- Product: https://www.waveshare.com/esp32-s3-touch-amoled-1.75c.htm
- Documentation: https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C
- Official source repository: https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75C
- Managed BSP: https://components.espressif.com/components/waveshare/esp32_s3_touch_amoled_1_75c

Pay particular attention to the official spectrum analyzer, LVGL, ES7210 and AXP2101 examples.

### Espressif

- ESP-IDF: https://github.com/espressif/esp-idf
- ESP-IoT-Solution: https://github.com/espressif/esp-iot-solution
- USB Audio component: https://components.espressif.com/components/espressif/usb_device_uac
- USB Audio example: https://github.com/espressif/esp-iot-solution/tree/master/examples/usb/device/usb_uac
- USB device stack: https://docs.espressif.com/projects/esp-usb/en/latest/esp32s3/usb_device.html
- ESP-SR: https://github.com/espressif/esp-sr
- Audio Front-End: https://docs.espressif.com/projects/esp-sr/en/latest/esp32s3/audio_front_end/README.html

### Other

- LVGL: https://github.com/lvgl/lvgl
- TinyUSB: https://github.com/hathach/tinyusb
- Omarchy: https://github.com/omacom/omarchy
- Voxtype: https://voxtype.io/
- PipeWire: https://pipewire.org/

## 19. Instructions for the coding agent

Act as the lead embedded software engineer responsible for implementing VoxOrb.

Before implementation:

1. Inspect the existing repository, if any.
2. Read the official hardware documentation and relevant vendor examples.
3. Investigate ESP-IDF, Waveshare BSP, TinyUSB and USB Audio component compatibility.
4. Identify potential hardware and USB resource conflicts.
5. Establish a safe flashing and firmware recovery procedure.
6. Document findings and architectural decisions.
7. Create a persistent implementation roadmap and AGENTS.md.

Then begin implementing Milestone 0 and Milestone 1.

Reuse official vendor-supported code wherever practical, preserving applicable licenses and attribution.

Do not invent hardware pin assignments, component APIs or supported audio formats.

Pay particular attention to whether Espressif's UAC component permits extending USB descriptors for HID. If necessary, implement a shared TinyUSB integration rather than initializing competing USB stacks.

Keep changes incremental, testable and documented.

Run a firmware build after meaningful changes.

When physical hardware interaction is required, provide exact commands, expected results and instructions for the user.

Do not block on unavailable hardware when meaningful software development or compilation can continue.

Do not ask for approval on routine implementation details. Make reasonable engineering decisions and document them. Escalate decisions that materially affect the product requirements or hardware recovery.

**Your immediate goal is not to build the entire product. Your immediate goal is to make the Waveshare board work as a reliable, plug-and-play USB microphone. Everything else builds on that foundation.**
