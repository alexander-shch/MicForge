# MicForge

All-in-one voice processor VST3/AU for microphone channels (Elgato Wave Link, DAWs, etc.).
One plugin replaces gate + noise reduction + EQ + compressor + de-esser + limiter and
auto-tunes itself from an 8 second voice calibration.

See the [MicForge user guide](docs/USER_GUIDE.md) for a walkthrough of the controls,
visualizations, Reference Match and troubleshooting.

## Reference-guided tuning

Reference Match uses a clean mono recording to suggest EQ and dynamics settings for
your own calibrated microphone. It compares tonal balance, loudness dynamics and
sibilance. The original microphone signal and voice identity are preserved.

Capture a calibration, select **Reference Match**, and choose a reference at the same
sample rate. Use **Match Amount** or **Bypass** to compare against the calibrated
chain. Profiles can be saved and loaded as versioned JSON.

## Signal chain

```
Input -> Input Trim -> Pre-Open Gate -> Spectral Denoise -> EQ (HPF + 4 peaking bands + optional mid bell and high shelf)
      -> Compressor -> De-Esser -> Output Trim -> Lookahead Limiter -> Output
```

Everything is bypassable per module; every auto value can be tweaked by hand afterwards.

The **Dynamics** view in the input analyzer shows live input peak, the gate
sidechain envelope, and compressor input peak on a dBFS scale. Dotted lines mark
the thresholds of enabled processors. The compressor readout shows gain reduction.
Turn Dynamics off to return to the waveform. The EQ runs before the compressor
so EQ cuts and boosts influence its detector and gain reduction.

## The gate (emphasis: pop-free pre-open)

`SpeechGate` in `Source/Dsp.h` is an **anticipative lookahead gate**:

- The detector runs on the undelayed input, the audio path is delayed by `Lookahead`.
- Audio is delayed by `Lookahead` ms (default 20 ms) while the detector already sees the
  upcoming speech. When the envelope crosses the open threshold, the gain starts ramping
  from closed to 0 dB **before** that speech reaches the output.
- The gain ramp uses a smoothstep curve (`t^2 * (3 - 2t)`) — zero slope at both ends, no
  step changes, so there is no click/pop on open or close.
- With `Lookahead >= Attack` (auto sets 20 ms vs 15 ms) the gate is already fully open
  when the first speech sample arrives at the output, while the room noise fades up
  underneath it instead of being chopped in.
- Hysteresis (`Close threshold = Open threshold - Hysteresis`), `Hold` and `Release`
  keep quiet word tails from being cut off.
- The sidechain has a 100 Hz high-pass so rumble and desk thumps do not falsely open it.

Calibration sets the threshold between the measured noise floor and the softest speech
frames, sets range from measured SNR, and picks hold/release defaults.

## Calibration

1. Put the plugin on a Wave Link microphone channel (or any input) at **48 kHz**.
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

## Live Before/After compare

The **Before | After** switch in the Input Analyzer card toggles between the processed
chain and the raw input. The dry signal is replayed from a ring buffer delayed by the exact
same latency as the processed path (gate lookahead + STFT + limiter), so there is no timing
jump when switching, and a 15 ms equal-gain crossfade avoids clicks. In Before mode the
interface shows "chain bypassed", gain reduction reads 0.0 dB, and the footer status turns
amber. The state is saved as the `compareDry` parameter.

**Level match** (toggle next to Before/After, saved as `compareMatch`; off by default)
removes loudness bias from the comparison. In live monitoring the raw/processed RMS ratio
is tracked on speech-active blocks (~0.25 s time constant, 30 ms gain smoothing, linear gain
capped to 0.25–4x); if the raw side would peak above -0.07 dBFS at the matched level, both
sides are turned down by the same trim so they stay equally loud and neither clips. The
same idea applies to session playback: one gain pair is computed from the whole session
(`RMS(wet)/RMS(dry)` with the same range and peak-safety trim), so Before and After play at
the same loudness.

Use headphones in the Standalone app or on a second listen bus: toggling while monitoring
through speakers can feed back, or turn **Live Monitor** off. When Before is active, the
output meter shows the dry level.

Input Trim and Output Trim are dB parameters converted to linear gain (smoothed over 20 ms)
before multiplication, in both the live processor and `Pipeline`.

## Session & A/B audition

The **Session** card sits at the top of the window, so the flow reads top to bottom:
**record (Calibrate) -> see -> adjust -> save**.

- **Where the session comes from:** the calibration capture. There is no separate Record
  button — calibrating records 5-15 s of raw mic (pre-processing, mono) and, once analysis
  succeeds, installs it as the current session (raw + processed render through the same
  `Pipeline` used by the live chain, aligned by the chain latency). 6 ms edge fades keep
  both sides click-free. The processor's record API (`requestSessionStart/Stop` +
  `finalizeSession`, up to 60 s) remains for host/automation use and tests.
- **Play / Loop**: auditions the session instead of the live mic. Toggle **Before | After**
  while it plays to compare raw vs processed with a 15 ms equal-gain crossfade
  (click-free). **Before** plays the raw capture; **After** plays the processed render.
  With **Level match** on, both sides play at matched loudness and are trimmed together if
  required so the raw side cannot clip. The session waveform's playhead follows playback.
  If the session was captured at a different sample rate than the host is running
  (e.g. 48 kHz capture, 44.1 kHz host), Play converts raw and processed with a 32-tap
  windowed-sinc resampler once on the message thread so playback runs at the host rate
  with no pitch shift or aliasing.
- **Live tweaking**: after a session exists, any parameter change re-renders the processed
  side ~180 ms after the last tweak, on a background thread. The finished render replaces
  the processed side atomically (stale renders from before a recalibration are discarded);
  while it runs the previous render keeps playing. Press Play again (or keep Loop on) to
  hear the new chain on the same voice.
- **Save WAVs**: the explicit save step — writes the current raw + processed pair to
  `Documents/MicForge/Sessions` as `micforge-<timestamp>-raw.wav` and
  `micforge-<timestamp>-processed.wav` (session sample rate, mono, 24-bit). Writing runs on
  a background thread (button shows `Saving...`, status line reports the result).
  Calibration adoption never writes files on its own. `saveSessionWavs()` remains as the
  synchronous API for host/tests.
- **Live Monitor** switch: when on, the live mic feeds the plugin output as usual. Turn it
  off to mute live monitoring while auditioning a session (useful in the Standalone app or
  on speakers to avoid feedback); session playback still plays at full level. Calibration
  capture always uses the raw mic input regardless of this switch.

Sessions live in memory only (not saved in plugin state); the WAV pair on disk is the
durable copy. Recalibrating replaces the session.

## Interface

- **Header:** logo, **Help** (opens the user guide on GitHub), **Reset** (restores every parameter to its default,
  keeping the learned noise profile) and **Calibrate / Stop & Analyze**.
- **Session card:** Play/Stop, Loop, Save WAVs, session waveform with playhead and status
  line, plus the Live Monitor switch.
- **Input Analyzer card:** Before/After switch, Level match toggle, live-input waveform before calibration /
  calibration capture waveform after it, with the gate threshold overlay, Noise Floor /
  Speech Level / SNR readouts, and the capture-length selector (5-15 s).
- **Meter strip:** input level, output level and total gain reduction (compressor +
  de-esser + limiter), with the "Before" state forcing gain reduction to 0.
- **Processing Chain:** module list with enable dots; click a row to open its processor.
- **Processor panel:** module description, Enabled switch, rotary dials with typed value
  boxes. Drag vertically, use arrow keys when focused, double-click a dial to reset it to
  default, or double-click the value box to type.
- **Footer:** sample rate / channel layout and chain state
  (`After · chain restored`, `Before · chain bypassed`, session playback, `No input signal`, etc.).

## Manual controls

Tabs: Gate, Denoise, EQ, Compressor, De-Esser, Limiter, Global. Each module has an
Enabled toggle and standard controls. Recalibrating replaces the settings generated
by calibration. The two optional EQ bands remain under manual control.

The visual EQ includes an optional **5 - Mid bell** (500–1,500 Hz) and
**6 - High shelf** (6–16 kHz). Select a band from the menu or click its dot,
then enable it or drag the dot to adjust it. Reference Match continues to fit
the original four bands. The optional bands remain available for manual adjustments.

## Latency

Reported to host (`setLatencySamples`), at 48 kHz with defaults:

| Stage | Samples | ms |
|---|---|---|
| Gate lookahead | 960 | 20.0 |
| Spectral denoise STFT (1024/256) | 1023 | 21.3 |
| Limiter lookahead | 240 | 5.0 |
| **Total** | **2223** | **46.3** |

Latency is constant regardless of which modules are toggled. Wave Link does not
compensate plugin latency, so ~46 ms lip-sync offset applies to video capture; you can
lower gate lookahead (or set 0) in Gate settings if needed.

## Build (Windows)

Requirements: CMake, Visual Studio 2019/2022 C++ build tools (this machine: VS 2019 BuildTools).

```powershell
cmake -S . -B build -G "Visual Studio 16 2019" -A x64
cmake --build build --config Release --parallel
```

Outputs:
- `build/MicForge_artefacts/Release/VST3/MicForge.vst3`
- `build/MicForge_artefacts/Release/Standalone/MicForge.exe`

Tests:
```powershell
.\build\Release\MicForgeTests.exe            # DSP: gate pre-open, STFT reconstruction, limiter, calibration analysis
.\build\Release\MicForgeProcessorTest.exe    # processor flow, async calibration/refresh/save, state, A/B align + level match, mono<->stereo layout, live input diagnostics, session playback (loop, SR mismatch, mid-block end, monitor off), Live Monitor, calibration cancel/failure, UI snapshots
.\build\Release\MicForgeIntegrationTest.exe  # real voice: clipper/voices/Recording (76).wav via calibration (= session) -> WAV export -> Before/After audition + level match
```

`MicForgeIntegrationTest` looks for `../clipper/voices/Recording (76).wav` relative to the
project (or takes a WAV path as `argv[1]`); it prints `INTEGRATION SKIPPED` and exits 0 if
the fixture is absent. It exercises the 21.5-29.5 s calibration window and the 40.0-50.0 s
session window of that recording, and checks the exported raw/processed WAVs (level, limiter
ceiling, pause noise reduction, gate not chopping speech, A/B difference) and the Before/After
playback match. Session exports from tests go to `build/session_test` and
`build/integration_sessions` (override folder via `MICFORGE_SESSION_DIR`).

## GitHub releases (Windows x64)

Every push to `main` runs the **Windows release** workflow. It builds the standalone
app and VST3 and runs the DSP and processor tests. After the tests pass, release-worthy
commits publish a GitHub Release with a semantic version tag such as `v0.1.1`.
JUCE is checked out from the pinned submodule revision.

Use Conventional Commits to choose the next version automatically.

| Commit example | Version change |
|---|---|
| `fix(eq): restore defaults on reset` | Patch, such as 0.1.0 to 0.1.1 |
| `feat: add preset browser` | Minor, such as 0.1.1 to 0.2.0 |
| `feat!: change preset format` | Major, such as 0.2.0 to 1.0.0 |

A `BREAKING CHANGE:` footer also triggers a major release. Performance changes,
refactors, reverts and legacy unstructured commits receive a patch release.
Documentation, CI, build, test, style and chore commits alone do not publish a release.
The highest change level since the previous version tag wins. Before the first
version tag, the workflow uses the base version in `CMakeLists.txt`.

The calculated version is embedded in the build and used for the tag, download
names and grouped release notes. Each release contains a standalone `.exe`, a VST3
`.zip`, and `SHA256SUMS.txt`. A manually pushed `vX.Y.Z` tag also publishes that
exact version after the tests pass.
Extract the ZIP and copy the entire `MicForge.vst3` folder to
`C:\Program Files\Common Files\VST3` on Windows, then rescan plugins in your host.
The executable can be run directly. Windows may show a warning for unsigned builds.

For a build without publishing, run **Windows release** from the Actions tab.
Its downloadable artifact contains the same files. To package an existing local
Release build, run `./tools/package-windows.ps1 -Version 0.1.0`.

## Install into Wave Link (Windows)

1. Copy `build\MicForge_artefacts\Release\VST3\MicForge.vst3` to
   `C:\Program Files\Common Files\VST3\MicForge.vst3` (run `install-vst3.ps1` as admin).
2. In Wave Link: Preferences -> **Rescan Folders**.
3. Open your mic channel's Audio Effects -> add **MicForge** (one effect replaces all
   the others).
4. Keep the Wave device at 48 kHz; Wave Link's VST processing expects it.
5. Discord/OBS keep using the Wave Link MicrophoneFX output as before.

macOS: re-run CMake on macOS; the same `CMakeLists.txt` also builds an AU
(`MicForge.component`) which Wave Link uses on macOS per Elgato's docs.

## Current limitations / next steps

- EQ matching is heuristic (target speech curve + local resonance detection) and
  deliberately conservative; treat it as a good starting point, then tweak.
- Calibration only sees audio while the plugin is processing. In a host that suspends
  the plugin when idle, keep a signal or use the Standalone app to calibrate offline.
- No preset browser yet (host presets/state only); one in-memory session at a time — the
  calibration capture (5-15 s) in the UI, or up to 60 s via the processor record API.
- Live tweaking while a session is loaded updates the processed side after a short debounce
  (~180 ms), on a background thread; during the render the previous processed render keeps
  playing.
- The denoiser is a STFT spectral-subtraction design; it trades some latency for quality.
- All mono/stereo bus layouts are accepted (mono->mono, mono->stereo, stereo->mono,
  stereo->stereo); a mono input feeding a stereo output is mirrored to both channels, and
  stereo channels are processed as dual-mono (detectors use the channel average). Intended
  for a single microphone channel.
