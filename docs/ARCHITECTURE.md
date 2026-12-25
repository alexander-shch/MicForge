# Processing architecture

## Signal chain

```
Input -> Input Trim -> Pre-Open Gate -> Spectral Denoise -> EQ (HPF + 4 peaking bands + optional mid bell and high shelf)
      -> Dynamic EQ -> Compressor -> De-Esser -> Gain Rider -> Output Trim -> Reverb -> Lookahead Limiter -> Output
```

Optional speech cleanup runs after denoise. The EQ, compressor and de-esser blocks can be reordered through the Global control. Gain Rider, Pitch Correction and Voice FX follow them. Pitch Correction adds 40 ms of nominal delay when enabled, and the host latency and A/B alignment include that delay.

Loudness metering uses K-weighting, a 400 ms window, absolute and relative gating, and a four-times oversampled peak estimate. The meter is intended for monitoring.

Dynamic EQ is a single downward bell with a band-limited, stereo-linked detector. Its gain is smoothed and coefficients are updated at a fixed sample interval. The Gain Rider follows speech RMS slowly, limits boost and cut, and holds its gain during short pauses. Both are off by default and add no lookahead.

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

Guided calibration measures the room noise in its own take (median STFT power, click-aware
gate detector: the threshold is kept above click level so keyboard/mouse clicks do not open
the gate), sets the threshold between the measured noise floor and the softest speech frames,
sets range from measured SNR, and picks hold/release defaults. The optional loud take is used
only to fit compressor and limiter (closed loop over the real `Compressor` + `Limiter`); EQ,
HPF, de-esser and noise statistics always come from the noise and speech takes.

## Latency

Reported to host (`setLatencySamples`), at 48 kHz with defaults:

| Stage | Samples | ms |
|---|---|---|
| Gate lookahead | 960 | 20.0 |
| Spectral denoise STFT (1024/256) | 1023 | 21.3 |
| Limiter lookahead | 240 | 5.0 |
| **Total** | **2223** | **46.3** |

Latency is constant regardless of which modules are toggled. Hosts without plugin
latency compensation may introduce a ~46 ms offset at 48 kHz. You can lower gate
lookahead in Gate settings if needed.

## Usage notes and limitations

- EQ matching is heuristic (target speech curve + local resonance detection) and
  deliberately conservative; treat it as a good starting point, then tweak.
- Calibration only sees audio while the plugin is processing. In a host that suspends
  the plugin when idle, keep a signal or use the Standalone app to calibrate offline.
- **Presets** saves and loads `.turdpolish` files. There is no built-in preset library.
  One session is held in memory at a time: in the UI it is the concatenation of the stored
  guided-calibration takes (room noise 4 s + 250 ms gap + speech 5-15 s [+ 250 ms gap +
  loud 5 s]), or up to 60 s via the processor record API.
- Live tweaking while a session is loaded updates the processed side after a short debounce
  (~180 ms), on a background thread; during the render the previous processed render keeps
  playing.
- The denoiser is a STFT spectral-subtraction design; it trades some latency for quality.
- All mono/stereo bus layouts are accepted (mono->mono, mono->stereo, stereo->mono,
  stereo->stereo); a mono input feeding a stereo output is mirrored to both channels, and
  stereo channels are processed as dual-mono (detectors use the channel average). Intended
  for a single microphone channel.

See the [developer guide](DEVELOPER_GUIDE.md) for source locations and build instructions.
