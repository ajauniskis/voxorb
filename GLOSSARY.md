# Glossary

**USB host session** (`usb_host`): the connection state of the USB host from TinyUSB's mount, unmount, suspend, and resume callbacks, plus the microphone interface changes from UAC. `main/usb/usb_host.c` owns it, and it decides the order in which audio, mute, and OTA react. _Avoid_: "host active" as a bare term, since it means one specific flag inside `audio_capture`.

**Bus epoch**: a counter `usb_host` bumps on every mount and unmount. OTA uses it to drop uploads that straddle a bus change.

**Microphone screen**:
The screen showing microphone mute and streaming state, the audio level, and battery status while a USB host is ready.

**Settings screen**:
The on-device screen for changing saved preferences, accessible with the PWR key.

**No-host message**:
The temporary message shown after a tap or after closing Settings when no USB host is ready.
