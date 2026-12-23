# Standalone microphone routing on Windows

The standalone app processes your microphone continuously. A virtual audio cable
exposes the processed signal as a recording device that Discord, Windows and other
apps can select. The VST3 and AU plugins remain available for hosts that support them.

## Set up the virtual microphone

1. In the Windows installer, leave **Install VB-CABLE by VB-Audio** selected.
   Windows requests administrator approval for the driver. Restart Windows when
   prompted. If VB-CABLE is already installed, the installer skips this step.
   The portable executable still requires a separately installed virtual cable.
2. Launch MicForge after the restart. When the installer added VB-CABLE, MicForge
   configures the cable and unmutes the mic on its next launch. A fresh
   profile also tries this automatically when VB-CABLE is available. If Windows has
   several possible microphones and the current input is a virtual cable, select
   your physical microphone in Audio settings to finish setup. Existing custom
   routing is preserved on ordinary updates.
3. Check **Options** → **Audio/MIDI Settings** or **Audio settings** in the tray
   menu. Use the settings below. In Discord or Sound Recorder, select **CABLE Output**
   as the microphone. Keep MicForge running.

| Setting | Select |
| --- | --- |
| MicForge input | Your physical microphone |
| MicForge output | **CABLE Input (VB-Audio Virtual Cable)** |
| MicForge mic control (under the logo) | **Mute mic** means the mic is live. If it says **Mic muted**, click to unmute. |
| MicForge **Local monitor** | Optional; off by default |
| Discord / Sound Recorder input | **CABLE Output (VB-Audio Virtual Cable)** |

Open **Signal check** beside the mute and keyboard-shortcut buttons for live input
and processed-output meters, the selected audio devices, and the expected device in
Discord or another recorder. **Set up VB-CABLE** applies MicForge's standard virtual
microphone route. The check cannot see which microphone the receiving app selected,
so confirm **CABLE Output** in that app if MicForge's output meter is moving but the
recording stays silent.

**Mute mic** stops the live mic feed to the selected output. The button changes
to **Mic muted** while muted, and the input meter can still move. The
separate **Mute audio input** checkbox in Audio/MIDI Settings must be off too.
Calibrate and adjust the gate if speech is too quiet to open it.

Turn on **Local monitor** in the standalone app to hear a copy through the current
Windows default playback device while MicForge keeps sending the virtual microphone
to CABLE Input. It reads the CABLE Output signal, so session playback is audible too.
This setting is off by default. If you change the Windows default playback device
while local monitoring is on, turn local monitoring off and on again to reconnect it.
Use headphones to avoid feedback from speakers into your microphone.

To configure the route again, right-click the MicForge tray icon and choose
**Virtual microphone setup** → **Route to installed VB-CABLE**. MicForge also
unmutes the mic when this route succeeds. For another virtual cable,
select its playback endpoint as the MicForge output and its recording endpoint
in the receiving app. Keep the mic unmuted.

The names are from VB-CABLE. Other virtual cables use their own playback and recording
device names. If no cable is installed, MicForge cannot create a Windows recording
endpoint by itself. A MicForge-branded endpoint would require a separately developed
and signed Windows audio driver. See [Microsoft's driver signing requirements](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/kernel-mode-code-signing-requirements--windows-vista-and-later-).

VB-CABLE is donationware by [VB-Audio](https://www.vb-cable.com/). Donations are
welcome. See [VB-Audio's distribution and licensing terms](https://vb-audio.com/Services/licensing.htm).
Uninstalling MicForge leaves the shared VB-CABLE driver installed. Remove it using
VB-Audio's setup utility if you no longer need it.

## I'm a Superstar

Complete mic calibration to unlock **I'm a Superstar**. Turn it on for a warmer
singing sound with saturation, vocal doubling and an echo that gets quieter
while you sing. **Dry/Wet** blends your calibrated mic with the singing preset.
Turn it off to return to your speaking controls and settings.

## Rename the microphone in Windows

Right-click the MicForge tray icon and choose **Rename virtual microphone**.
In the Recording tab, open **CABLE Output** → **Properties** and change the name
to **MicForge Microphone**. Keep the playback device **CABLE Input** unchanged so
MicForge can find it automatically. Restart Discord if its device list is stale.
Windows may still display the VB-Audio adapter name alongside the endpoint name.
The shortcut opens Windows Sound settings for a manual rename. The installer does
not rename the driver or endpoint automatically. The name is optional and has no
effect on routing.

## Tray and startup

- **Keyboard shortcuts** beside the mute button or in the tray menu shows each global shortcut. Choose an
  action to change its key or set it to **Off**. Shortcuts stay active while
  MicForge is open, including when its window is hidden.

| Action | Default shortcut |
| --- | --- |
| Mute or unmute the live mic | Ctrl+Alt+F9 |
| Show the MicForge window | Ctrl+Alt+F10 |
| Turn Superstar on or off | Ctrl+Alt+F11 |

- Closing or minimizing the window hides it in the notification area while audio
  continues. Click the tray icon to reopen it.
- Right-click the icon for audio settings, virtual microphone setup and **Exit MicForge**.
  Exit fully before installing an update.
- The Windows installer offers a **Start MicForge in the notification area when I
  sign in** option. Enable it during installation to start processing after sign-in.
- Settings are saved when the window is hidden or the app exits. Use **Presets** to
  save and load named processing settings.

If the receiving app has no signal, check the table above, then speak and watch
MicForge's output meter. If input moves but output stays near silence, click
**Mic muted** if shown, check **Mute audio input**, and temporarily disable the gate
to test its threshold. Restart the receiving app if its device list is stale.
Avoid routing the cable back into MicForge or monitoring it through speakers to
prevent feedback.
