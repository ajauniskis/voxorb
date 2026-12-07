#pragma once

// Starts the AMOLED and shows a microphone icon. Green while the host is streaming audio.
void ui_start(void);

// Call from the USB microphone callback. The icon stays green while calls keep arriving.
void ui_note_mic_pull(void);
