# Interface reference

## Interface

- **Header:** logo, **Help** (opens the user guide on GitHub), **Presets**, **Reference Match**, **Reset** (restores parameter defaults and clears the active Reference Match while keeping the learned noise profile), **Recalibrate** (re-runs analysis from the stored takes and re-applies Reference Match if a reference sample is loaded; enabled once room noise + speech takes exist) and **Calibrate / Stop & Use / Analyzing...**.
- **Live** and **Muted** sit under the logo in the standalone app. Click to switch states. **Help → Signal Check** shows audio device details in the Windows app.
- **Session card:** Play/Stop, Loop, Save WAVs, Load WAV, session waveform with playhead and status
  line, plus **Live Monitor** in the plugin or **Local monitor** in the standalone app.
- **Input Analyzer card:** Before/After switch, Level match toggle, live-input waveform before calibration /
  calibration capture waveform after it, with the gate threshold overlay, Noise Floor /
  Speech Level / SNR readouts. During
  the guided calibration the waveform area shows the current step (room noise, normal speech,
  loud take), its prompt, and the live take waveform. The speech step ends when you click
  **Done**, with a 30-second limit. After the speech take it
  shows the loud-take step with four buttons: **Retake Noise**, **Retake Speech**, **Capture
  Loud / Retake Loud**, and **Skip Loud / Analyze With Loud**.
  The centered calibration modal uses larger text for prompts and controls and expands
  to fit each step within the available editor space.
- **Meter strip:** input level, output level and total gain reduction (compressor +
  de-esser + limiter), with the "Before" state forcing gain reduction to 0.
- **Processing Chain:** module list with enable dots; click a row to open its processor.
- **Processor panel:** module description, Enabled switch, rotary dials with typed value
  boxes. Drag vertically, use arrow keys when focused, double-click a dial to reset it to
  default, or double-click the value box to type. The panel keeps a minimum height for
  readable controls and scrolls internally when the window is too short to show them all.
- **Profile menu:** load or save a reference profile and clear the active Reference Match.
  Clearing the match restores the calibrated chain without recording or recalibrating.
- **Footer:** sample rate / channel layout and chain state
  (`Live processing active`, `Live processing bypassed`, session playback, `No input signal`, etc.).

## Manual controls

Tabs: Gate, Denoise, EQ, Compressor, De-Esser, Reverb, Limiter, Global. Each module has an
Enabled toggle and standard controls. Recalibrating replaces the settings generated
by calibration, including any Reference Match overlay (the overlay is re-applied
automatically when a reference sample is loaded). The two optional EQ bands remain under
manual control.

The visual EQ includes an optional **5 - Mid bell** (500–1,500 Hz) and
**6 - High shelf** (6–16 kHz). Select a band from the menu or click its dot,
then enable it or drag the dot to adjust it. Reference Match continues to fit
the original four bands. The optional bands remain available for manual adjustments.

The [user guide](USER_GUIDE.md) covers the visual EQ, dynamics, presets, and troubleshooting in more detail.
