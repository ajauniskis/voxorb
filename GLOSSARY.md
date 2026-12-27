# VoxOrb Glossary

VoxOrb turns the Waveshare board into a Linux USB microphone. These terms describe the device, its audio behavior, and its on-device controls.

## USB and audio

**USB host**:
The computer connected to VoxOrb over USB.
_Avoid_: Host when the direction of the connection is unclear.

**USB host session**:
The period of connection to a USB host, including any suspension and resumption before disconnection.
_Avoid_: “Host active” as a synonym for host readiness or microphone streaming.

**Host ready**:
The USB host is mounted and the connection is not suspended. A ready host may leave the microphone idle.

**Bus epoch**:
A count of USB mount, unmount, and suspend events used to distinguish activity across USB host session changes.

**Microphone stream**:
The delivery of microphone audio to the USB host. A host connection alone does not mean a stream is running. A stream continues while muted.
_Avoid_: Connection as a synonym for streaming.

**Microphone input**:
The mono audio input VoxOrb presents to the host, formed from the board's two built-in microphones.

**Mute**:
The microphone state in which captured sound is withheld from the host. The on-device control and the host's microphone mute control share this state.
_Avoid_: Pause, which can mean the host has stopped streaming.

**Waiting for host mute**:
The muted wait after boot or USB reconnection until the USB host writes mute or an on-device tap. Boot muted skips this wait. The first host write applies without a Mute cue. Suspend and resume keep the current Mute state.

**Volume**:
The USB host's master capture level for the microphone input, from −50 to 0 dB. Raw and Voice share this level. Mute stays independent. The level lasts while the device remains running.

**Audio level**:
The peak level of microphone audio during a short measurement window, shown while streaming and unmuted.

**Mute cue**:
A short audible tone indicating a change to the microphone's mute state. The first host mute write after Waiting for host mute starts plays no cue.

## Screen and settings

**Startup**:
The on-device animation of nine bars while USB and the microphone start. Touch and PWR are ignored. A USB or microphone failure, or startup still pending after ten seconds, shows a warning.

**Microphone screen**:
The on-device screen showing microphone mute and streaming state, the audio level, the selected Indicator, the running Mode, and battery status while a USB host is ready. Waiting for host mute appears here during that wait. Side waves show a Microphone stream independently of Mute. During a stream, the panel dims after 30 seconds without touch and stays lit. After one idle minute with no stream, the panel blanks until touch, a stream, or PWR. The first tap on a blank panel only wakes it.

**Settings screen**:
The on-device screen for changing saved preferences, opened or closed with the PWR key. It also closes after 10 seconds without touch.

**No-host message**:
The temporary No host message shown for three seconds after Startup, after a tap, or after closing Settings when no USB host is ready. A later USB disconnect blanks the panel immediately.

**Boot muted**:
The saved preference that keeps the microphone muted until an on-device tap after connection, even if the host requests unmute. Host mute still applies. This preference skips Waiting for host mute. A saved change applies on the next boot or USB reconnection.

**Display rotation**:
The saved orientation of the screen and its touch controls, in quarter turns.

**Brightness**:
The saved Low, Medium, or High panel level used while the microphone screen, Settings, or the No-host message is shown. Medium is the default when no choice is saved. Streaming dim uses a lower readable level capped at this choice.

**Indicator**:
The saved Line, Sound bars, or Sound wave choice for showing Audio level on the Microphone screen. Line is the default when no choice is saved.

**Mode**:
The saved Raw or Voice choice for the microphone input. Raw is the averaged mix. Voice is single-slot noise suppression. The Settings screen shows the saved Mode. The running Mode can fall back to Raw if Voice cannot start or stalls, while the saved Mode stays Voice.

**Battery status**:
The reported battery presence, charge level, and charging state. A board can report an unavailable reading independently of battery absence. Charging can be shown even when the percentage is unavailable. The crossed-out no-battery icon and empty outline hide after 10 visible seconds on the microphone screen. Wake does not show them again. Pulling the battery does.

## Firmware updates

**USB update**:
A firmware replacement transferred over the same USB cable used for microphone audio.

**OTA slot**:
A flash area that holds a firmware image for updating or starting the device. VoxOrb has two slots so an update can be written while the current firmware remains available.

**Running image**:
The firmware image currently executing on the board.

**Pending image**:
A newly activated firmware image awaiting startup confirmation. Confirmation requires USB and the microphone to initialize within 15 seconds.

**Rollback**:
Returning to the previous firmware image when the newly activated image fails to confirm startup.

**Signed firmware**:
Firmware carrying a signature that release builds verify before accepting a USB update.
