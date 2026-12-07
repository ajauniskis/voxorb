# VoxOrb product constraints

One firmware binary. Microphone processing and device controls run on the ESP32. Existing host applications do the transcription. No cloud service, no custom Linux driver, and no mandatory desktop application.

The display path must not block or stall audio capture and streaming.

## USB audio

The first device is a standard USB microphone named `VoxOrb`: PCM, signed 16-bit, 48 kHz, mono, continuous. Capture both microphone channels inside the firmware. The first stream may use one channel or a simple downmix. Microphone only in this version. Speaker playback waits.

Prefer Espressif's UAC implementation on a single USB stack. If that component cannot grow a HID interface later, implement one shared TinyUSB device rather than initializing a second stack.

Keep the USB microphone enumerated across mute, disconnect, and host suspend. Use bounded buffers, make no heap allocations on the real-time audio path, and count underruns and overruns. Handle capture clock drift against the USB clock.

Firmware mute has one source. Replace outgoing samples with silence and clear pending capture buffers. The host still sees a microphone. This is not a hardware kill switch.

## Processing

Validate microphone layout, channel order, and signal quality before any dual-mic processing. Two microphones do not imply beamforming or noise cancellation.

Raw mode is unprocessed audio and the quality baseline. Voice mode comes later: noise suppression and gain for speech at roughly 20–60 cm, including keyboard and fan noise, without robotic artifacts or clipped words.

ESP-SR Audio Front-End expects 16 kHz. Resampling a processed 16 kHz signal up to the 48 kHz USB endpoint does not restore the lost bandwidth. Acoustic echo cancellation needs a playback reference, so it stays out of scope while the device is microphone-only.

## Later interfaces

A HID keyboard, if added, is composite audio plus keyboard on that same USB stack. Send a matching key-up on disconnect, and send nothing at startup. The ESP32-S3 has no standard Bluetooth headset microphone profile. Wi-Fi audio stays a separate optional path and does not change the wired device.
