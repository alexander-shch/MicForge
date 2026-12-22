# Calibration and reference tuning

## Calibration

1. Put the plugin on your microphone input in a compatible host, or use the standalone app.
2. Press **Calibrate**, speak normally at your usual distance/volume for 5-15 s
   (default 8 s) and leave **2-3 s of silence / natural pauses** in the recording.
3. Press **Stop & Analyze** early or let it finish automatically. Analysis and the first
   processed render run on a background thread so the editor stays responsive (the button
   shows `Analyzing...`); the result is picked up on the message thread when it finishes.

When analysis succeeds, the captured raw microphone audio becomes the **session**:
it is rendered through the freshly calibrated chain and is immediately ready to Play
in Before/After mode. Nothing is written to disk until you press **Save WAVs**.
If analysis fails (recording too short or no speech), no session is installed and the
previous session/calibration is left alone.

**Standalone app:** JUCE mutes the audio input by default when the app both reads and
writes the same device, to avoid feedback loops. On first launch a yellow bar above the
editor says *"Audio input is muted to avoid feedback loop"* with an **Unmute Input**
button; click it (or untick **Mute input** in **Settings…**). The setting is saved as
`shouldMuteInput` in `%APPDATA%\MicForge\MicForge.settings`. If the input is digital
silence for ~2 s, the Input Analyzer shows a "No input signal" hint and the footer shows
`No input signal · Standalone: "Unmute Input"`. This does not affect the VST3 build.

`Source/Calibration.cpp` analyzes the raw recording (before processing) and computes:

| Measurement | Used for |
|---|---|
| 10th / 80th percentile frame RMS, SNR | input trim (speech to -18 dBFS), gate range, denoise amount |
| 10 ms speech-band frames | gate open threshold, hysteresis, range |
| noise-frame average STFT power | spectral denoise noise profile |
| speech LTAS vs. reference speech curve | HPF cutoff + 4 EQ correction bands (conservative) |
| per-frame high-band ratio (5-11 kHz) | de-esser on/off, frequency, threshold, ratio, range |
| active-frame dynamics spread | compressor ratio, threshold, makeup gain |

Results are shown in the waveform + notes panel. The noise profile and parameters are
saved with the plugin state (`getStateInformation`), so a project/state reload restores
the calibration. The recording itself is not stored — only the noise PSD.

Waveform view overlays the recorded gate threshold (amber lines) relative to peak level.

## Reference-guided tuning

Reference Match uses a clean mono recording to suggest EQ and dynamics settings for
your own calibrated microphone. It compares tonal balance, loudness dynamics and
sibilance. The original microphone signal and voice identity are preserved.

Capture a calibration, select **Reference Match**, and choose a reference at the same
sample rate. Use **Match Amount** or **Bypass** to compare against the calibrated
chain. Profiles can be saved and loaded as versioned JSON.

For step-by-step controls, see the [user guide](USER_GUIDE.md).
