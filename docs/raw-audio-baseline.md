# Raw audio baseline and dual-channel evaluation

Procedure for [issue #10](https://github.com/ajauniskis/voxorb/issues/10). WAV files stay local and are not committed.

## Builds

Normal development and release firmware keep a 48 kHz mono USB microphone. Raw is the averaged mix. Voice is optional and does not change the USB format.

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

Have one listener transcribe anonymously labeled, level-matched clips before seeing the reference transcripts. Rotate phrases across candidates. Downsample 48 kHz references to 16 kHz with the same three-frame average used for replay, then level-match with:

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

Status: diagnostic capture, mapping retry, desk corpus, ESP-SR replay, live-voice check, and blinded speech+keyboard and speech-only listener passes are done. Voxtype remains pending. WAV files stayed local and were not committed.

Board C49E7E10B5F0, Waveshare ESP32-S3-Touch-AMOLED-1.75C rev1.1. Replay firmware source `25d74e46b6d321cb5ef40ffd753d607a5043be39`, ESP-IDF v5.5.6. Phrase and typing string: `The quick brown fox jumps over the lazy dog.` Keyboard model was not recorded; the maintainer reported brown switches. Keyboard stayed in its normal desk position. Speech distance is mouth to board.

| Item | Result |
| --- | --- |
| Board revision | rev1.1; evaluation board C49E7E10B5F0 |
| Firmware / toolchain | ESP-IDF v5.5.6; diagnostic replay on `25d74e4` |
| ESP-SR | espressif/esp-sr 2.6.2, AFE_TYPE_VC; single-slot WebRTC NS; dual-slot SE(BSS); AEC off |
| Commands | `voxorb build diag`, `voxorb eval record/derive/map/replay/match/measure/score` |
| Capture conditions | 20/40/60 cm, speech, keyboard, speech+keyboard, three 10 s takes each |
| Clip identifiers | `eval-local/{20,40,60}cm-{speech,keyboard,both}-{1,2,3}.wav` plus derived `slot0`/`slot1`/`mono` and `-{config}.wav` |
| Mapping retry | inconclusive; keep PCM slot 0 and slot 1 |
| Channel behavior | both slots present and synchronized; slot 0 slightly louder than slot 1 |
| ESP-SR replay | 162/162 takes returned 16 kHz PCM |
| Intelligibility | Speech+keyboard and speech-only passes: every candidate, including the current mono mix, scored 9/9 words at 20, 40, and 60 cm. One phrase only, written once per clip |
| Voxtype | pending; `voxtype` is not installed on the evaluation host |
| Gain control | AGC raises level and does not flatten 20–60 cm speech; 0 clipped samples |
| Live-voice | normal mono firmware `0.4.3-3-g96a3f26`; unmuted 10 s take `live-voice-mono.wav`: 480,000 frames, 48 kHz mono, RMS 562.1, peak 6992, 0 clipped; capture reported +960 underrun and +960 overrun frames |
| Normal builds | Dev and release stay 48 kHz mono. Diagnostic stereo USB and offline ESP-SR replay stay in the diagnostic build. Issue #11 adds live Voice on normal builds |
| Recommendation for #11 | Do not treat ESP-SR as a proven intelligibility upgrade. Keep Raw as the current 48 kHz mono mix. If Voice is added, start with single-slot WebRTC NS on PCM slot 0, AGC off. Dual-slot SE stays unused while mapping is inconclusive |

### Mapping retry

Standalone-speaker isolation at hole A. Hole B was skipped after the maintainer noted the microphone holes are about 2 mm apart, so a 2 cm source cannot produce 6 dB of path difference.

| Capture | Slot 0 quiet / tone RMS | Slot 1 quiet / tone RMS | Gain slot 0 / slot 1 | Separation |
| --- | --- | --- | --- | --- |
| Hole A, ~2 cm | 35.52 / 1377.93 | 39.09 / 1224.31 | 31.78 / 29.92 dB | 1.86 dB |
| Hole A retry, closer and quieter | 32.72 / 172.83 | 36.20 / 162.93 | 14.45 / 13.07 dB | 1.39 dB |

Both separations are below 6 dB. Labels stay PCM slot 0 and slot 1. Dual-slot SE results are not attributed to a physical microphone.

### Channel levels

Mean RMS of three takes. Raw slots and the current mono mix are 48 kHz. Processed outputs are 16 kHz. No take clipped.

| Candidate | 20 cm speech | 40 cm speech | 60 cm speech | 20 cm keyboard | 40 cm keyboard | 60 cm keyboard | 20 cm both | 40 cm both | 60 cm both |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| slot 0 | 195.3 | 167.9 | 114.1 | 76.7 | 80.3 | 61.3 | 277.1 | 148.3 | 135.8 |
| slot 1 | 189.3 | 158.3 | 110.7 | 73.2 | 74.4 | 58.9 | 260.3 | 140.4 | 131.4 |
| mono mix | 759.4 | 641.9 | 434.7 | 265.4 | 283.0 | 208.6 | 1063.8 | 562.8 | 520.2 |
| `s0-ns` | 169.3 | 148.6 | 92.4 | 52.6 | 53.9 | 34.6 | 234.9 | 107.1 | 106.0 |
| `s0-ns-agc` | 470.1 | 412.7 | 256.6 | 146.1 | 149.7 | 96.0 | 652.2 | 297.3 | 294.3 |
| `s1-ns` | 164.3 | 138.8 | 87.3 | 47.9 | 47.1 | 30.5 | 216.9 | 100.4 | 102.2 |
| `s1-ns-agc` | 456.2 | 385.4 | 242.5 | 133.1 | 130.9 | 84.7 | 602.4 | 278.9 | 283.9 |
| `mm-se` | 192.0 | 165.0 | 109.6 | 69.5 | 73.0 | 52.2 | 273.8 | 144.0 | 131.7 |
| `mm-se-agc` | 368.6 | 317.8 | 198.4 | 120.8 | 134.4 | 83.1 | 521.9 | 248.4 | 234.9 |

Slot 0 is about 0.3 dB louder than slot 1 on speech. Keyboard RMS stays similar from 20 cm to 40 cm because the keyboard did not move with the speaker. Single-slot NS lowers keyboard RMS more than dual-slot SE. Speech RMS still falls about 5 dB from 20 cm to 60 cm on every candidate, including AGC.

### Gain control

Untouched processed outputs, zero clipped samples. AGC multiplies single-slot keyboard RMS by about 2.78× at every distance. Dual-slot SE+AGC multiplies keyboard RMS by 1.59–1.84×. AGC raises speech level and does not hold 20/40/60 cm speech at one RMS. On the speech+keyboard listen, the maintainer heard keyboard on every clip. Current mono was rated `drowns speech` at 20, 40, and 60 cm. Single-slot NS (`s0-ns`, `s1-ns`) was never rated `drowns speech`. Dual-slot SE still drew static comments.

### Replay

All 27 stereo takes replayed through all six configs: 162/162 succeeded. A 10 s 48 kHz take is 160000 frames after 48→16 kHz averaging. Returned lengths were 157184–160256 frames, mostly 159744, because ESP-SR fetch emits 512-sample chunks.

### Listener pass

Blinded, level-matched, 16 kHz clips. The maintainer transcribed take 1 of speech+keyboard at each distance: `clip-028`–`036`, `clip-082`–`090`, `clip-136`–`144`. Reference phrase: `The quick brown fox jumps over the lazy dog.`

| Candidate | Words | 20 cm keyboard | 40 cm keyboard | 60 cm keyboard |
| --- | --- | --- | --- | --- |
| mono mix | 27/27 | drowns speech | drowns speech, static | drowns speech, static |
| slot 0 | 27/27 | annoying, static | drowns speech, static | drowns speech, static |
| slot 1 | 27/27 | annoying | annoying, static | annoying, static |
| `s0-ns` | 27/27 | ok | annoying | ok |
| `s0-ns-agc` | 27/27 | ok | annoying | annoying |
| `s1-ns` | 27/27 | ok | annoying | ok |
| `s1-ns-agc` | 27/27 | annoying | annoying | ok |
| `mm-se` | 27/27 | annoying, static | annoying, static | drowns speech, static |
| `mm-se-agc` | 27/27 | drowns speech, static | annoying, static | annoying, static |

Word accuracy did not separate the candidates. The written #11 rule required ESP-SR to beat mono on words at two or more keyboard-noise distances, so that rule is not met. Keyboard comfort did separate them: current mono was the worst, single-slot NS the least bad.

Speech-only take 1 used `clip-001`–`009`, `clip-055`–`063`, and `clip-109`–`117`.

| Candidate | Words | 20 cm speech | 40 cm speech | 60 cm speech |
| --- | --- | --- | --- | --- |
| mono mix | 27/27 | annoying, static | annoying, static | annoying, static, far |
| slot 0 | 27/27 | ok, static | ok, static | ok, static |
| slot 1 | 27/27 | ok, static | annoying, static | ok, static |
| `s0-ns` | 27/27 | ok | ok | okish, far |
| `s0-ns-agc` | 27/27 | ok | ok | okish |
| `s1-ns` | 27/27 | ok | annoying | okish |
| `s1-ns-agc` | 27/27 | ok | ok | okish |
| `mm-se` | 27/27 | ok, static | ok, static | annoying, static, far |
| `mm-se-agc` | 27/27 | ok, static | ok, static | okish, static, far |

Speech-only words also tied. Current mono was the only candidate rated annoying at every speech-only distance, and it had static at 20, 40, and 60 cm. `s0-ns` and `s0-ns-agc` drew no static comments. At 60 cm several processed clips sounded far. NS did not drop speech-only words versus mono on this pass. Dictation is usually done without keyboard, so the speech-only static result matters more than keyboard drowning.

Recommendation for #11: keep Raw as today’s mono firmware. Do not ship ESP-SR as a proven word-accuracy win. If a Voice mode is added anyway, use single-slot WebRTC NS on PCM slot 0 with AGC off, and leave dual-slot SE out until mapping is confirmed. Voxtype is still unrun. Findings are also on [issue #10](https://github.com/ajauniskis/voxorb/issues/10#issuecomment-8013625289).
