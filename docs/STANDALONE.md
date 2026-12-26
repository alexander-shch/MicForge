# Standalone microphone routing on Windows

The standalone app processes your microphone continuously. A virtual audio cable
exposes the processed signal as a recording device that Discord, Windows and other
apps can select. The VST3 and AU plugins remain available for hosts that support them.

## Set up the virtual microphone

1. In the Windows installer, leave **Install VB-CABLE by VB-Audio** selected.
   Windows requests administrator approval for the driver. Restart Windows when
   prompted. If VB-CABLE is already installed, the installer skips this step.
   The portable executable still requires a separately installed virtual cable.
2. Launch TurdPolish. It sets up the virtual microphone automatically. If it needs
   you to pick an input, click **Choose microphone** and select the microphone you
   want TurdPolish to process. This can be a physical mic or a software microphone.
   TurdPolish filters its own VB-CABLE endpoints and common loopback inputs from this
   list. A working custom setup is kept on ordinary updates.
3. Use the microphone name shown beside **Live** in Discord or Sound Recorder.
   The standard name is **CABLE Output (VB-Audio Virtual Cable)**. Keep TurdPolish
   running while you use it.

Click **Live** to mute and **Muted** to unmute. If TurdPolish needs help connecting,
the button under the logo shows the action to take.

During the optional VB-CABLE installation, Setup saves the existing Windows
playback defaults and restores them if the driver switches them to CABLE Input.
It also checks again on the first TurdPolish launch after a restart. If Windows
playback is already set to CABLE Input, choose your speakers or headphones in
**Windows Settings → System → Sound → Output**. TurdPolish itself should still
output to CABLE Input and use your physical microphone as its input.

## Windows startup and the default microphone

When using VB-CABLE, TurdPolish retries the saved microphone and cable route if
Windows is still starting its audio devices. It keeps the input muted while the
route is unavailable and restores the previous mute state after reconnecting.
It also selects the active **CABLE Output** as the Windows default recording and
communications microphone during the first minute after the route is ready.
This changes the system-wide recording default. It leaves the playback default
alone. Apps with their own microphone selection may still need to be set to
CABLE Output once, and some apps need to be restarted to pick up a change.

To turn off automatic Windows default selection, right-click the TurdPolish tray
icon, open **Virtual microphone setup**, and uncheck **Use VB-CABLE as Windows
default microphone**. This leaves the current Windows default unchanged. You can
choose another default in Windows Sound settings. TurdPolish will still retry
its saved virtual route. If Windows cannot change the default, choose CABLE
Output in Sound settings or directly in the receiving app.

## Audio settings and troubleshooting

Open **Help → Signal Check** to see live levels and the devices TurdPolish uses.
TurdPolish sends audio to **CABLE Input**. The receiving app listens to
**CABLE Output**. If the output meter moves but the recording stays silent,
check the receiving app's microphone selection.

Turn on **Local monitor** in the standalone app to hear a copy through the current
Windows default playback device while TurdPolish keeps sending the virtual microphone
to CABLE Input. It reads the CABLE Output signal, so session playback is audible too.
This setting is off by default. If you change the Windows default playback device
while local monitoring is on, turn local monitoring off and on again to reconnect it.
Use headphones to avoid feedback from speakers into your microphone.

To configure the route again, right-click the TurdPolish tray icon and choose
**Virtual microphone setup** → **Route to installed VB-CABLE**. For another virtual cable,
select its playback endpoint as the TurdPolish output and its recording endpoint
in the receiving app. Keep the mic unmuted.

The names are from VB-CABLE. Other virtual cables use their own playback and recording
device names. If no cable is installed, TurdPolish cannot create a Windows recording
endpoint by itself. A TurdPolish-branded endpoint would require a separately developed
and signed Windows audio driver. See [Microsoft's driver signing requirements](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/kernel-mode-code-signing-requirements--windows-vista-and-later-).

VB-CABLE is donationware by [VB-Audio](https://www.vb-cable.com/). Donations are
welcome. See [VB-Audio's distribution and licensing terms](https://vb-audio.com/Services/licensing.htm).
Uninstalling TurdPolish leaves the shared VB-CABLE driver installed. Remove it using
VB-Audio's setup utility if you no longer need it.

## If viewers hear your voice twice on Discord

**Local monitor** controls the extra copy sent to Windows playback. Turning it
off leaves the virtual microphone active so Discord voice can still hear you.
Check **Help → Signal Check** and confirm the processed output is CABLE Input.
In **Discord → User Settings → Voice & Video**, select CABLE Output as the
input and your headphones as the output.

If Discord shows **Screen 1** below the call controls, you are sharing the
entire display. Stop that share and choose the game under **Applications** in
the screen-share picker. Keep stream audio enabled for the game. Whole-screen
capture can include audio outside the game, depending on the capture mode.
If the game cannot be shared as an application, try sharing without audio to
confirm whether the stream audio is the second path.

To isolate the stream copy, briefly mute **Live** in TurdPolish while someone
checks the stream audio. If the stream still carries your voice, check the
game's voice chat and microphone monitoring settings. Disable them for a test.
Also check the recording device's **Listen to this device** setting in Windows
Sound and turn it off if enabled. If the stream becomes quiet when Live is muted,
check whether the game or another app is playing the virtual microphone back.
Share the game window with audio disabled for a quick confirmation of the
stream path. Keep Discord voice connected during these checks.

## I'm a Superstar

Turn on **I'm a Superstar** for a warmer
singing sound with saturation, vocal doubling and an echo that gets quieter
while you sing. **Dry/Wet** blends your speaking sound with the singing preset.
Superstar works with or without mic calibration.
Turn it off to return to your speaking controls and settings.

## Rename the microphone in Windows

Right-click the TurdPolish tray icon and choose **Rename virtual microphone**.
In the Recording tab, open **CABLE Output** → **Properties** and change the name
to **TurdPolish Microphone**. Keep the playback device **CABLE Input** unchanged so
TurdPolish can find it automatically. Restart Discord if its device list is stale.
Windows may still display the VB-Audio adapter name alongside the endpoint name.
The shortcut opens Windows Sound settings for a manual rename. The installer does
not rename the driver or endpoint automatically. The name is optional and has no
effect on routing.

## Tray and startup

- **Keyboard shortcuts** in the header or tray menu shows each global shortcut. Choose an
  action to change its key or set it to **Off**. Shortcuts stay active while
  TurdPolish is open, including when its window is hidden.

| Action | Default shortcut |
| --- | --- |
| Mute or unmute the live mic | Ctrl+Alt+F9 |
| Show the TurdPolish window | Ctrl+Alt+F10 |
| Turn Superstar on or off | Ctrl+Alt+F11 |

- Closing or minimizing the window hides it in the notification area while audio
  continues. Click the tray icon to reopen it.
- Right-click the icon for audio settings, virtual microphone setup and **Exit TurdPolish**.
  Exit fully before installing an update.
- The Windows installer offers a **Start TurdPolish in the notification area when I
  sign in** option. Enable it during installation to start processing after sign-in.
- Settings are saved when the window is hidden or the app exits. Use **Presets** to
  save and load named processing settings.
