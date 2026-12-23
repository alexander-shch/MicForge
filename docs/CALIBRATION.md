# Calibration and reference tuning

## Guided calibration (three takes)

Calibration is recorded as three separate takes. Each take is captured on its own, stored in
processor memory, and can be redone independently without touching the others.

| Take | Target / minimum | What to do |
|---|---|---|
| 1. Room noise | 4 s / 1 s | Stay quiet with the mic where it normally sits and the **same interface gain as the speech take**. Keyboard and mouse clicks are fine; don't speak or move the mic. |
| 2. Normal speech | 5-15 s (default 8 s) / 1 s | Read the on-screen script at normal volume, 15-30 cm from the mic: *"Big black bears pick bright berries by the creek. She sells six shiny shoes. Peter packed a bag, took the keys, quickly called Kate."* |
| 3. Loud take (optional) | 5 s / 0.5 s | Shout, cheer or laugh at the same distance. Used **only** to fit the compressor and limiter. A clipped take (peak >= 0.985) is rejected: lower the gain and retake, or skip it. |

Flow:

1. Put the plugin on your microphone input in a compatible host, or use the standalone app.
2. Press **Calibrate**. The button becomes **Stop & Use** while a take is running; press it to end
   the take early, or let the timer finish the take automatically. The Input Analyzer shows the
   step number, the prompt, a progress bar and the live take waveform.
3. After the speech take is stored, the loud-take choice appears: **Retake Noise**,
   **Retake Speech**, **Capture Loud** (becomes **Retake Loud** once a loud take exists), and
   **Skip Loud** (becomes **Analyze With Loud** once a loud take exists). Analysis starts when
   you press Skip Loud / Analyze With Loud.
4. Analysis and the processed session render run on a background thread so the editor stays
   responsive (the button shows `Analyzing...`); the result is picked up on the message thread
   when it finishes.

Pressing **Calibrate** again with noise and speech already stored starts over (clears all takes);
after an interrupted run it continues from the missing take. The takes are stored only in
processor memory: they are not part of plugin state or presets, and they are cleared by a state
load, a sample-rate change, **Reset**, or closing the plugin.

Each guided step opens a centered modal with large step headings, prompts and controls.
It expands with the editor and limits its height to the available space. Use **Ready** to
begin the displayed take, **Stop & Use** to finish it early, and **Skip** to move past an
optional take. The close button cancels guided calibration.

### Recalibrate

**Recalibrate** (header, enabled once a room noise and a speech take exist) re-runs the analysis
from the already stored takes - no new capture. If a Reference Match reference sample is loaded,
Recalibrate re-applies Reference Match to the freshly calibrated chain automatically (the status
line reports `Recalibrated from stored takes · Reference Match re-applied`). Without a loaded
reference sample, an existing reference overlay is cleared and the calibrated values stand alone.
Retake a single take (Retake Noise / Retake Speech / Retake Loud) when something went wrong in
that take, then press **Recalibrate**.

### What analysis measures

`Source/Calibration.cpp` (instructed path: `analyzeInstructedCalibration`) works on the raw
takes, before processing:

| Measurement | Used for |
|---|---|
| Noise take: per-bin **median** STFT power (robust to clicks and bumps), 10 ms frame RMS | noise floor, median noise PSD for spectral denoise, gate range/denoise amount |
| Noise take clicks: 10 ms frames well above the noise floor | gate detector threshold is kept above click level so clicks do not open the gate; warns when clicks are above speech |
| Speech take: active frames by 10th/80th percentile RMS, SNR | input trim (speech to -18 dBFS), gate range; warns on low SNR or when speech pauses differ from the noise take by more than ~6 dB (gain changed between takes) |
| Speech LTAS vs. reference speech curve | HPF cutoff + 4 EQ correction bands (conservative) |
| Speech per-frame high-band ratio (5-11 kHz) | de-esser on/off, frequency, threshold, ratio, range (measured post-EQ) |
| Speech active-frame dynamics spread | compressor baseline when the loud take is skipped (heuristic fallback) |
| Loud take (optional): real `Compressor` + `Limiter` runs in a closed loop over speech and loud takes | compressor threshold, ratio, attack, makeup gain and limiter ceiling so normal speech gets gentle gain reduction and the loud take stays under the ceiling; reports normal-speech GR and loud limiter GR |

The loud take never feeds EQ, HPF, de-esser or noise statistics - those come from the speech and
noise takes only. When the loud take is skipped, `usedLoudTake` is false and dynamics fall back
to the speech-take heuristic.

Failure cases leave the previous session/calibration alone and show the reason in the analyzer:
take too short (below its minimum), no signal detected (silent noise or speech take), clipped
loud take, or no audio captured.

### Session built from the takes

When analysis succeeds, the stored takes are concatenated into the **session**:

```
noise (4 s) + 250 ms silence + speech (8 s) [+ 250 ms silence + loud (5 s)]
```

Each segment gets 5 ms edge fades; the waveform envelope is computed from the same concatenated
session. The raw session is rendered through the freshly calibrated chain and is immediately
ready to Play in Before/After mode. Nothing is written to disk until you press **Save WAVs**.

Results are shown in the waveform + notes panel. The noise profile and parameters are saved with
the plugin state (`getStateInformation`), so a project/state reload restores the calibration;
the takes themselves are not stored - only the noise PSD and the parameter values.

Waveform view overlays the recorded gate threshold (amber lines) relative to peak level.

**Standalone app:** JUCE mutes the audio input by default when the app both reads and writes the
same device, to avoid feedback loops. On first launch a yellow bar above the editor says *"Audio
input is muted to avoid feedback loop"* with an **Unmute Input** button; click it (or untick
**Mute input** in **Settings…**). The setting is saved as `shouldMuteInput` in
`%APPDATA%\MicForge\MicForge.settings`. If the input is digital silence for ~2 s, the Input
Analyzer shows a "No input signal" hint and the footer shows
`No input signal · Standalone: "Unmute Input"`. This does not affect the VST3 build.

## Reference-guided tuning

Reference Match uses a clean mono recording to suggest EQ and dynamics settings for
your own calibrated microphone. It compares tonal balance, loudness dynamics and
sibilance. The original microphone signal and voice identity are preserved.

Capture a calibration, select **Reference Match**, and choose a reference at the same
sample rate. Use **Match Amount** or **Bypass** to compare against the calibrated
chain. Profiles can be saved and loaded as versioned JSON. The decoded reference sample stays
retained in processor memory (not saved with state) so **Recalibrate** can re-apply the match;
starting a new Reference Match or loading state/resetting clears the retained sample.

For step-by-step controls, see the [user guide](USER_GUIDE.md).
