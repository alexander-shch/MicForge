# Standalone microphone routing on Windows

The standalone app processes your microphone continuously. A virtual audio cable
exposes the processed signal as a recording device that Discord, Windows and other
apps can select. The VST3 and AU plugins remain available for hosts that support them.

## Set up the virtual microphone

1. In the Windows installer, leave **Install VB-CABLE by VB-Audio** selected.
   Windows requests administrator approval for the driver. Restart Windows when
   prompted. If VB-CABLE is already installed, the installer skips this step.
   The portable executable still requires a separately installed virtual cable.
2. Launch MicForge. Right-click its icon in the Windows notification area and choose
   **Virtual microphone setup** → **Route to installed VB-CABLE**.
3. Open **Audio settings** from the tray menu and select your physical microphone
   as the input. The output should be **CABLE Input**. If using another virtual cable,
   select its playback endpoint as the output and unmute input in the settings.
4. Calibrate and adjust MicForge. In Discord, Windows Sound settings or another app,
   select **CABLE Output** as the microphone. Keep MicForge running.

The names are from VB-CABLE. Other virtual cables use their own playback and recording
device names. If no cable is installed, MicForge cannot create a Windows recording
endpoint by itself. A MicForge-branded endpoint would require a separately developed
and signed Windows audio driver. See [Microsoft's driver signing requirements](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/kernel-mode-code-signing-requirements--windows-vista-and-later-).

VB-CABLE is donationware by [VB-Audio](https://www.vb-cable.com/). Donations are
welcome. See [VB-Audio's distribution and licensing terms](https://vb-audio.com/Services/licensing.htm).
Uninstalling MicForge leaves the shared VB-CABLE driver installed. Remove it using
VB-Audio's setup utility if you no longer need it.

## Rename the microphone in Windows

Right-click the MicForge tray icon and choose **Rename virtual microphone**.
In the Recording tab, open **CABLE Output** → **Properties** and change the name
to **MicForge Microphone**. Keep the playback device **CABLE Input** unchanged so
MicForge can find it automatically. Restart Discord if its device list is stale.
Windows may still display the VB-Audio adapter name alongside the endpoint name.

## Tray and startup

- Closing or minimizing the window hides it in the notification area while audio
  continues. Click the tray icon to reopen it.
- Right-click the icon for audio settings, virtual microphone setup and **Exit MicForge**.
  Exit fully before installing an update.
- The Windows installer offers a **Start MicForge in the notification area when I
  sign in** option. Enable it during installation to start processing after sign-in.
- Settings are saved when the window is hidden or the app exits. Use **Presets** to
  save and load named processing settings.

If the receiving app has no signal, check that MicForge is running, the physical
microphone is selected, input is unmuted, and the receiving app uses the cable's
recording endpoint. Avoid routing the cable back into MicForge or monitoring it
through speakers to prevent feedback.
