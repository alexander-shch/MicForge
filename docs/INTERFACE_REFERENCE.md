# Interface reference

## Interface

- **Header:** logo, **Help** (opens the user guide on GitHub), **Presets**, **Reference Match**, **Reset** (restores parameter defaults and clears the active Reference Match while keeping the learned noise profile) and **Calibrate / Stop & Analyze**.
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

The [user guide](USER_GUIDE.md) covers the visual EQ, dynamics, presets, and troubleshooting in more detail.
