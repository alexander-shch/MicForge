# TurdPolish user guide

TurdPolish processes a microphone signal in a VST3 or AU host, or in the standalone app. Calibrate it with your own microphone, audition the result, then adjust the processing to taste.

For Discord and other Windows apps that select a microphone device, see
[standalone microphone routing](STANDALONE.md).

## Get started

1. Add TurdPolish to your microphone's effects chain in a compatible host. On Windows, install the entire `TurdPolish.vst3` bundle in `C:\Program Files\Common Files\VST3` and rescan plugins if needed.
2. Set your microphone to a comfortable recording level and avoid clipping. The Windows standalone app connects your devices automatically and shows the microphone name to select in your receiving app.
3. Press **Calibrate** to start the guided calibration. First record **room noise** for about 4 seconds. Stay quiet and keep the same mic gain you'll use for speech. Then read the **normal speech** script at your own pace, 15–30 cm from the mic, and click **Done** when finished. The speech recording stops automatically at 30 seconds. Finally, capture the optional **loud take** for about 5 seconds or choose **Skip Loud**. You can also choose **Retake Noise** or **Retake Speech** at this step.
4. Once analysis finishes, press **Play** in Session and switch **Before** and **After** under **Listen** to hear the result. Use **Level match** for a loudness-matched comparison. Open **Sound controls** to edit the processing chain. When your room, microphone position or interface gain changes, retake the affected take and press **Recalibrate** (it re-runs analysis from the stored takes without recording again, and re-applies Reference Match if you loaded a reference sample).

Click **Analyze & compare** or **Sound controls** to open or close that section. The collapsed Sound controls view shows the active chain in processing order. Select a processor there to open its controls. Closing a section only hides its controls. The input and output meters and session playback stay at the top.

## Header and meters

- **Help** opens this guide in plugin hosts. In the standalone app, it also offers **Check for updates**. The Windows app additionally offers **Signal Check** for live levels and device details.
- **Check for updates** compares your installed version with the latest published GitHub release. If a newer version is available, you can open its release page to download it. The app contacts GitHub only when you choose this action. Updates are installed manually.
- **Presets** in the top bar opens save and load actions, factory presets, and parameter undo and redo. Factory presets preserve input trim, gate settings and the learned noise profile. They reset creative effects, enable the limiter, return A/B to the processed signal and bypass Reference Match so the selected tone is audible. Undo and redo cover parameter changes during the current editor session. They do not restore captured audio or noise profiles.
- **Presets** also opens **Save current preset** and **Load preset**. A `.turdpolish` preset stores all plugin parameters, the learned noise profile, and any Reference Match settings. The file picker starts in `Documents/TurdPolish/Presets` when available. Captured session audio is stored separately with **Save WAVs**.
- **Reset** in **Sound controls** restores all parameter defaults, including EQ, and clears the active Reference Match. The learned noise profile is retained. Save a preset first if you want to keep the current match.
- **Calibrate** runs guided calibration for room noise, normal speech and an optional loud take. During capture it reads **Done** for speech and **Stop & Use** for the timed takes. The resulting settings and noise profile are saved with the host's plugin state; the raw takes stay in memory only and are not saved, so they do not survive a state reload or sample-rate change. A failed take or analysis leaves the previous result in place and shows the reason in the Input Analyzer.
- **Recalibrate** re-runs calibration from the takes already stored in memory, without recording again. It appears once the room noise and speech takes exist. If a Reference Match sample is loaded it is re-applied to the new calibration; otherwise the calibrated values stand alone.
- The input and output meters show signal level. Gain reduction shows attenuation from the dynamics processors. The footer shows the sample rate and processing state.

## Input Analyzer and listening

- **Before** sends the dry microphone signal to the output, or plays the raw capture during session playback. **After** sends the processed signal, or plays the processed capture. The live comparison is latency-aligned and crossfaded to make switching smoother.
- **Level match** brings the two sides to similar loudness for comparison. Turn it off to hear the actual output level difference. Matching also applies to live comparison and may reduce both sides to prevent clipping.
- **Dynamics** shows live input peak, gate detector level and compressor input peak. Colored dotted lines mark the thresholds for enabled processors. Move the relevant threshold while speaking to see where the signal crosses it. The compressor receives the signal after EQ.
- **Curve** shows the reference, input and predicted EQ response after a reference is available. The response updates as you adjust EQ. Hover over a line to highlight it. The prediction shows EQ shaping and excludes dynamics processing.
- **Captured room noise**, **Captured speech**, and **Calibration SNR** come from the calibration takes. The live **Gate detector** trace instead shows the peak of the gate's filtered envelope, after input trim. Older saved calibrations without level readings can still process the microphone.
- **Output** shows the processed peak after live mute or session playback. **< -90 dBFS** means the peak is below the meter's display range. **Peak reduction** sums the compressor, de-esser, and limiter. The gate's attenuation is shown separately in **Dynamics**.

## Session

- **Play** auditions the most recent successful calibration: the session is your stored takes joined in order (room noise, normal speech, then the optional loud take if captured), separated by 250 ms of silence. **Loop** repeats it. The playhead follows playback.
- In the standalone app, click **Live** under the logo to stop the live feed and **Muted** to resume it. The device names beside the button show the input and output route. Hover over them for the receiving-app guidance. **Local monitor** in Session lets you hear the virtual microphone through the Windows playback device. In a plugin host, **Live Monitor** controls whether the live mic reaches the host output. Calibration still captures the raw input. See [standalone routing](STANDALONE.md) for device settings.
- Adjusting parameters rerenders the processed session in the background. The previous render remains available until the new one is ready.
- **Save WAVs** writes the raw and processed pair to `Documents/TurdPolish/Sessions`. Sessions are held in memory and replaced by the next successful calibration. Save the WAVs if you want to keep them.

## Reference Match

Reference Match suggests tonal and dynamics settings using a clean reference recording as a guide. Your microphone remains the audio source.

1. Open **Analyze & compare**, press **Reference Match**, and choose a clean mono WAV, FLAC or AIFF at the same sample rate as your mic session. Use clear speech without music, game sounds or clipping. If your calibration is saved but the session is gone, Reference Match offers to record eight seconds of your voice or load a saved raw WAV. Both options keep the existing calibration.
2. Open **Curve** to compare the reference and predicted EQ response. Select the EQ module to adjust the bands manually.
3. Use **Match Amount** to blend the suggested settings with your calibrated settings. At 0% the reference adjustment is removed. At 100% the full suggested adjustment is applied.
4. **Bypass** temporarily removes the reference adjustment so you can hear the calibrated chain. The Input Analyzer's Before/After comparison controls the whole chain independently.
5. **Profile** loads or saves a versioned JSON reference profile, or choose **Clear Reference Match** to remove the active match and its retained source. Clearing restores your calibrated chain without recording or recalibrating. Use **Presets** in the top bar to save or load the complete plugin settings. Check any warnings about invalid or corrected values.

If the reference is noisy, heavily compressed or clipped, the match may be unreliable or rejected. Try a cleaner recording. The match does not replace the noise profile captured from your microphone. The decoded reference sample is kept in memory while the plugin is open, so pressing **Recalibrate** re-applies the match to the freshly calibrated chain without picking the file again. Choose **Clear Reference Match** from **Profile** to return to the calibrated chain without recording again.

## Processing Chain

Select a row to open its controls. Each processing module has an **Enabled** switch. Drag knobs vertically, use the arrow keys when a knob has focus, double-click a knob to reset it, or double-click its value to type a number.

The processing chain has three groups. **Input cleanup** contains Gate, Denoise, Plosive Filter and De-Click. **Tone and dynamics** contains EQ, Dynamic EQ, Compressor and De-Esser. **Finishing** contains Gain Rider, Clarity and Room Echo Reduction. Dividers and headings separate the groups. Use the arrows to reorder processors within their group. Use **+** to add an inactive processor. The Limiter stays last. Input and output trim remain in Global.

Pitch Correction, Voice FX and Reverb live in the **Effects** card on the standalone Superstar screen. Open **I'm a Superstar** to add or edit them. Select **×** on an effect's row to remove it. Its settings are kept if you add it again. In a plugin host, the Effects card appears below the processing controls. Standalone creative effects are audible while Superstar is active. These effects work without calibration.

### Gate

The gate reduces sound between phrases. Set **Threshold** near the level where speech should open the gate. **Hysteresis** keeps the closing threshold below the opening threshold. **Range** sets how much the closed gate attenuates. **Attack**, **Hold** and **Release** control how it opens and closes. **Lookahead** delays the audio so the gate can open in advance. **Sidechain HPF** filters low frequencies from the detector to reduce false openings from rumble.

When guided calibration detects clicks in the room noise take, it uses their level to set both the opening threshold and the closed Range. The Range calculation allows for input trim and compressor makeup.

If word beginnings or endings disappear, lower the threshold or increase hold and release. In **Dynamics**, compare the amber **Gate detector** trace with the bright opening line and the dimmer closing line. The raw input trace is before input trim and sidechain filtering. **Holding** and **Releasing** explain why some audio can still pass below the opening threshold. When **Closed**, the displayed reduction should match **Range**. Compressor makeup gain comes later and can raise the level of any audio the closed gate still passes.

### Denoise

Denoise estimates a noise floor automatically when no calibration profile is available. A captured profile can improve consistency in a stable room. Raise **Amount** for more reduction. Lower it if speech sounds watery or metallic.

**Noise mode** selects Balanced, Fan, Keyboard or Room. These modes weight the learned spectral profile by frequency. Keyboard mode also works best with a clean noise capture containing representative key clicks.

### Plosive Filter

Reduces low-frequency bursts from P and B sounds. Increase Amount gradually and check that low notes remain natural.

### De-Click

Suppresses isolated sample spikes. Sensitivity controls how readily a spike is replaced. High settings may soften bright consonants.

### Clarity

Adds a gentle high-frequency presence boost. Use a light setting if the voice already sounds bright.

### Room Echo Reduction

Reduces the level of decaying tails using a short and long envelope comparison. This can help mild room reflections. It cannot fully remove reverberation from a recording.

### Pitch Correction

For monophonic singing, select a key, scale and correction strength. Chromatic mode allows every note. Enabling correction adds 40 ms of nominal latency, which is reported to the host. Unvoiced or uncertain input is left at its delayed original pitch.

### Voice FX

Choose Radio, Telephone, Robot or Cinematic and adjust Mix. Off leaves the voice unchanged. Pitch Correction and Voice FX can be used together.

### EQ

The high-pass filter (**HPF**) removes low-frequency energy below its cutoff. The four main bell bands adjust the tone at a chosen frequency. **Gain** boosts or cuts, **Frequency** moves the center, and **Q** controls width. A higher Q makes a narrower adjustment.

Select a band in the menu or click its dot on the graph. Drag a dot horizontally to change frequency and vertically to change gain. The labels above the graph describe common sound regions such as rumble, boxiness, nasal tone, presence and air. Their boundaries are approximate.

The optional **5 - Mid bell** and **6 - High shelf** provide extra manual shaping. Enable them individually. The shelf affects frequencies above its transition. Reference Match fits the four main bands; the optional bands remain under manual control.

### Dynamic EQ

A downward dynamic bell cuts a frequency range only when the band detector exceeds **Threshold**. Set **Frequency** to the troublesome area and **Q** to its width. **Max cut** limits the attenuation. For a starting point, try 350 Hz and 2–4 dB of cut for intermittent low-mid buildup. The detector measures the band before the cut, in dBFS.

### Gain Rider

The rider slowly adjusts the overall level toward **Target**, measured as RMS dBFS. **Max gain** limits both boost and cut. **Response** controls how slowly the gain follows speech, with faster reduction than boost. **Noise floor** prevents the rider from turning up quiet background sound. It holds its gain through short pauses and gradually returns to unity in silence. Try a target of -18 dBFS, a 6 dB limit and a 1.5 s response.

### Compressor

The compressor reduces louder passages. **Threshold** sets the level where compression begins, **Ratio** sets the strength, and **Knee** softens the transition. **Attack** and **Release** control how quickly gain reduction changes. **Makeup** adds level afterward. Watch the gain reduction meter and the Dynamics threshold while adjusting.

When the gate is active, TurdPolish slows compressor recovery briefly during Gate Hold and the audible part of the closing fade. This helps keep background hiss from swelling between phrases. Once the gate has turned the signal well down, or speech returns, normal compressor recovery resumes.

Open the **Compressor** panel and turn **Ratio** to see how the response changes. A steady input well below the threshold keeps its level before makeup gain. Above the threshold, a higher ratio flattens the curve. For an input 8 dB above the threshold, 2:1 leaves 4 dB above it, while 8:1 leaves 1 dB above it. Turn **Makeup** to see the final output lift relative to both the compressed curve and the original input. The quiet and loud examples show the net change. The curve shows steady levels; use the Dynamics viewer to see how quickly the actual reduction changes while you speak.

### De-Esser

The de-esser reduces harsh s and sh sounds. **Frequency** selects the high-frequency region to detect, **Threshold** sets when reduction starts, **Ratio** controls its strength, and **Max Reduction** limits how much it can reduce. Lower the reduction if speech starts to sound lispy.

### Reverb

Optional short room ambience, off by default. Enable it and start with **Dry/Wet** at 5%.
Raise **Size** for a slightly longer decay. **Dry/Wet** ranges from 0% to 12% to keep the effect subtle.

### Limiter

The lookahead limiter controls final peaks. **Ceiling** sets the maximum output level in dBFS while the limiter is enabled. If it is working constantly, lower Output Trim or compressor makeup.

### Global

**Input Trim** changes the level entering the chain and affects gate and compressor behavior. **Output Trim** changes the level just before the limiter. Use the meters to leave headroom and avoid clipping upstream.

## Loudness and activity

The Loudness tile shows integrated LUFS and an estimated four-times oversampled true peak. Click the meter card to reset the accumulated readings. These are monitoring estimates and are not a certified loudness measurement.

Open **Analyze & compare → Activity** for the last 30 seconds of raw input. Amber marks clipping, and the other bars distinguish active and quiet input using the gate threshold.

## Microphone profiles on Windows

Right-click the tray icon and open **Virtual microphone setup → Microphone profiles**. Save or load settings for the current input device there. Enable **Auto restore on microphone change** to save the previous device's settings and restore a saved profile for the newly selected device. Automatic restoration preserves the live mute and A/B selection. Profiles are stored in the standalone app settings.

## Troubleshooting

- **No sound or calibration fails** Check the host's input routing, whether the host is processing the plugin, and the standalone input mute setting. The room noise take needs signal above digital silence at the same gain as the speech take; the speech take needs at least 1 s of normal speech; a loud take is rejected if it clips - lower the interface gain and retake it, or skip it. If a take went wrong, use **Retake Noise / Retake Speech / Retake Loud** in the loud-take step and analyze again.
- **Recalibrate is missing or greyed out** It needs both the room noise and the normal speech takes in memory. Capture them with **Calibrate** (stored takes are cleared by loading a project/state, changing the sample rate, or **Reset**).
- **The reference curve or settings seem unchanged** Confirm that matching completed, Reference Match Bypass is off and Match Amount is above 0%. Enable EQ to see its contribution to the predicted curve.
- **Speech sounds chopped** Lower the gate threshold or lengthen hold and release. Check the detector in Dynamics.
- **The sound is louder after processing** Turn on Level match for an unbiased comparison, then adjust Output Trim for the level you need.
- **Feedback or doubled audio** Use headphones and turn off Live Monitor while playing a session if needed. Check for duplicate monitoring in your host.
- **Timing feels delayed** TurdPolish uses lookahead and spectral processing, which add latency. Lower Gate Lookahead if necessary and check your host's latency compensation.
