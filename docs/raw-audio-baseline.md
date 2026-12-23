# Raw audio baseline and dual-channel evaluation

Procedure for [issue #10](https://github.com/ajauniskis/voxorb/issues/10). WAV files stay local and are not committed.

## Builds

Normal development and release firmware keep the averaged 48 kHz mono USB microphone.

```bash
uv run --locked voxorb build dev
uv run --locked voxorb build release
```

The diagnostic build is development-only. It streams both PCM slots at 48 kHz signed 16-bit, in slot order, at the existing 33 dB ES7210 input gain, before downmix or the 4× digital boost. Mute still zeros the diagnostic stream.

```bash
uv run --locked voxorb build diag
```

Flash the diagnostic app only for this evaluation, then restore a normal dev or release image.

## Capture seam

Record with standard Linux ALSA. Close other captures and CDC monitors first.

```bash
uv run --locked voxorb eval record eval-local/take.wav --seconds 5
uv run --locked voxorb eval derive eval-local/take.wav eval-local/take
```

`derive` writes `slot0.wav`, `slot1.wav`, and `mono.wav`. The mono file uses the current integer stereo average, 4× gain, and signed 16-bit saturation.

`eval record` checks two channels, 48 kHz, 16-bit, and that the frame count matches `--seconds` (1 to 30). It also reports CDC underrun, overrun, and read-failure deltas. Mute the board and confirm the diagnostic WAV is silent.

After the evaluation, flash normal firmware and confirm:

```bash
arecord -D hw:CARD=VoxOrb,DEV=0 -f S16_LE -r 48000 -c 1 -d 2 /tmp/voxorb-mono-check.wav
```

## Physical mapping retry

Physical microphone mapping remains inconclusive in the [hardware baseline](hardware-baseline.md#microphone-channel-mapping). Retry the isolated 1 kHz procedure with a standalone speaker about 2 cm from one microphone at a time, not a headphone cup. Require at least 6 dB baseline-relative separation to name a physical microphone. If mapping stays inconclusive, keep the labels PCM slot 0 and slot 1. Dual-mic candidates that depend on physical placement stay unused until mapping is confirmed.

```bash
uv run --locked voxorb eval map eval-local/mic1-quiet.wav eval-local/mic1-tone.wav --intended 0
```

`--intended` is the slot expected to dominate. Repeat with the closer, quieter retry from the hardware baseline when separation is below 6 dB.

## Desk corpus

Hold speaker level and board orientation fixed. Keep the keyboard in a normal desk position. Record three takes of each condition at 20, 40, and 60 cm:

- speech alone
- keyboard alone
- speech over keyboard noise

Document the keyboard model, placement, typing sequence, and measured speech and keyboard levels. Finish with a short live-voice check on normal mono firmware.

## ESP-SR replay

Replay each stereo take on the ESP32-S3 diagnostic firmware. Input is downsampled from 48 kHz to 16 kHz by averaging groups of three frames. AEC is off because the takes have no playback reference. Compare:

ESP-SR 2.6.2 prioritizes SE(BSS) over NS on two-microphone input. If SE is off, AFE uses only the first microphone. Dual-slot configs therefore run SE, not WebRTC NS. Single-slot configs run WebRTC NS. Dual-slot SE uses PCM slot order; do not attribute those results to a physical microphone until mapping is confirmed.

| Config | Input | Processing | AGC |
| --- | --- | --- | --- |
| `s0-ns` | PCM slot 0 | WebRTC NS | off |
| `s0-ns-agc` | PCM slot 0 | WebRTC NS | on |
| `s1-ns` | PCM slot 1 | WebRTC NS | off |
| `s1-ns-agc` | PCM slot 1 | WebRTC NS | on |
| `mm-se` | both slots | SE(BSS) | off |
| `mm-se-agc` | both slots | SE(BSS) | on |

```bash
uv run --locked voxorb eval replay eval-local/take.wav eval-local/take-mm-se.wav --config mm-se
```

Record the ESP-SR version (`espressif/esp-sr` 2.6.2), AFE type `AFE_TYPE_VC`, the processing above, and the 48→16 kHz conversion. Replay accepts takes of at most 30 seconds. If a configuration fails, keep the raw baseline and record the error.

## Scoring

Have one listener transcribe anonymously labeled, level-matched clips before seeing the reference transcripts. Rotate phrases across candidates. Level-match with:

```bash
uv run --locked voxorb eval match eval-local/matched eval-local/take/mono.wav eval-local/take-s0-ns.wav
```

Score with:

```bash
uv run --locked voxorb eval score eval-local/ref.txt eval-local/hyp.txt
```

Report correct and total words by candidate, condition, and distance. Run Voxtype as a secondary check with the same model on every clip:

```bash
voxtype transcribe eval-local/take-s0-ns.wav
```

Judge gain control from untouched outputs:

```bash
uv run --locked voxorb eval measure eval-local/take-s0-ns-agc.wav
```

Compare speech RMS across 20, 40, and 60 cm, count clipped samples, and listen for raised keyboard noise between phrases.

Recommend ESP-SR for issue #11 only if it improves listener word accuracy over the current mono mix at two or more keyboard-noise distances and causes no repeatable drop on speech alone. If one word or take decides the verdict, collect another blinded pass.

## Results

Status: tooling is in the tree. Hardware mapping, desk recordings, listener scores, ESP-SR output, and the issue #11 recommendation remain pending physical capture and a listener.

| Item | Result |
| --- | --- |
| Board revision | rev1.1 from the hardware baseline; confirm on the evaluation board |
| Firmware / toolchain | ESP-IDF v5.5.6; diagnostic firmware pending board proof |
| ESP-SR | espressif/esp-sr 2.6.2, AFE_TYPE_VC; single-slot WebRTC NS; dual-slot SE(BSS) |
| Commands | `voxorb build diag`, `voxorb eval record/derive/map/replay/match/measure/score` |
| Capture conditions | pending desk corpus: 20/40/60 cm, speech, keyboard, speech+keyboard, three takes |
| Clip identifiers | pending local WAV names under `eval-local/` |
| Mapping retry | pending physical isolation with a standalone speaker |
| Channel behavior | pending stereo capture |
| Intelligibility | pending listener pass |
| Gain control | pending untouched processed outputs |
| Recommendation for #11 | open until the comparison is complete |
