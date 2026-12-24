# Installation

Download the Windows standalone executable or VST3 ZIP from the [latest GitHub release](https://github.com/alexander-shch/TurdPolish/releases/latest). The standalone executable can run directly.

The Windows setup executable installs the standalone app for your account. Starting
TurdPolish at sign-in is selected by default. The optional VB-CABLE driver is offered
by default when the installer detects that it is not already installed. Installing
the driver needs administrator approval and a Windows restart. On the next launch,
TurdPolish attempts to configure the cable and enable live mic output. If Windows offers
several input choices, select the microphone you want TurdPolish to process. This can be
a physical mic or a software microphone. See [standalone microphone routing](STANDALONE.md)
for device settings, optional rename and licensing details.

## Install VST3 on Windows

Select **Install TurdPolish VST3 for compatible audio apps** in the Windows installer and approve the Windows administrator prompt. Rescan plugins in your audio app if needed. Windows lists **TurdPolish VST3** separately under Installed apps, so you can keep or uninstall it independently of the standalone app.

To install from the VST3 ZIP:

1. Extract the ZIP and copy the entire `TurdPolish.vst3` bundle to
   `C:\Program Files\Common Files\VST3\TurdPolish.vst3`. Windows may require administrator access.
2. Rescan plugins in your VST3 host if TurdPolish does not appear automatically.
3. Add **TurdPolish** to the microphone or audio track's effects chain.

For a local build, the bundle is in `build\TurdPolish_artefacts\Release\VST3\`.
The repository's `install-vst3.ps1` script can install that build from an elevated PowerShell.

On macOS, build with CMake to produce VST3 and AU (`TurdPolish.component`) formats
for compatible hosts.

For a local build, see the [developer guide](DEVELOPER_GUIDE.md). For plugin controls, see the [user guide](USER_GUIDE.md).
