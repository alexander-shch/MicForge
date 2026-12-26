# Sessions and A/B comparison

## Live bypass

**Live bypass** in the Session card switches the live microphone to raw input. The raw
signal is delayed to match the processed path and crossfaded over 15 ms. The footer shows
"Live processing bypassed" and peak reduction reads 0.0 dB while bypass is active.

**Before** and **After** select raw or processed session playback. **Level match**
uses the recorded session to bring the two versions to similar loudness and can trim
both versions when needed to prevent clipping.

Use headphones in the Standalone app or on a second listen bus: toggling while monitoring
through speakers can feed back. To mute the live feed, click **Live** in the standalone
app or turn **Live Monitor** off in the plugin. The output meter shows the raw live
level while Live bypass is active.

Input Trim and Output Trim are dB parameters converted to linear gain (smoothed over 20 ms)
before multiplication, in both the live processor and `Pipeline`.

## Session & A/B audition

The **Session** card sits at the top of the window, so the flow reads top to bottom:
**record (Calibrate) -> see -> adjust -> save**.

- **Where the session comes from:** the guided calibration takes. There is no separate Record
  button — calibrating captures three independent raw mic takes (pre-processing, mono):
  room noise (4 s target), normal speech (until **Done** or 30 s), and an optional loud take (5 s). Once
  analysis succeeds, the stored takes are concatenated into the session as
  `noise + 250 ms silence + speech [+ 250 ms silence + loud]`, with 5 ms fades on each
  segment, and installed as the current session (raw + processed render through the same
  `Pipeline` used by the live chain, aligned by the chain latency); 6 ms edge fades keep
  both sides click-free. The waveform envelope is computed from the same concatenated
  session. **Recalibrate** rebuilds and reinstalls this session from the stored takes without
  recording. The takes live in processor memory only (not in state/presets) and are cleared
  by state load, sample-rate change, **Reset**, or a new full **Calibrate** run. The
  processor's record API (`requestSessionStart/Stop` + `finalizeSession`, up to 60 s) remains
  for host/automation use and tests.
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
  `Documents/TurdPolish/Sessions` as `turdpolish-<timestamp>-raw.wav` and
  `turdpolish-<timestamp>-processed.wav` (session sample rate, mono, 24-bit). Writing runs on
  a background thread (button shows `Saving...`, status line reports the result).
  Calibration adoption never writes files on its own. `saveSessionWavs()` remains as the
  synchronous API for host/tests.
- **Load WAV**: open a saved `-raw.wav` to restore the mic audio for A/B playback and
  Reference Match. TurdPolish renders the After version with your current chain. Loading a
  WAV keeps the existing calibration and does not recreate the separate wizard takes.
- Click **Live** in the standalone app to stop the live feed to the selected output.
  In a plugin host, use **Live Monitor** to control the live feed. Session playback
  and raw calibration capture still work while the live feed is muted.

Sessions live in memory only (not saved in plugin state); the WAV pair on disk is the
durable copy. Recalibrating replaces the session.

See the [user guide](USER_GUIDE.md) for listening controls.
