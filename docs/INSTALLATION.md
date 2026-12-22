# Installation

Download the Windows standalone executable or VST3 ZIP from the [latest GitHub release](https://github.com/alexander-shch/MicForge/releases/latest). The standalone executable can run directly.

The Windows setup executable installs the standalone app for your account. Sign-in
startup and the optional VB-CABLE driver are selected by default. The driver needs
administrator approval and a Windows restart. On the next launch, MicForge attempts
to configure the cable and enable live mic output. Select a physical microphone if
Windows offers several choices. See [standalone microphone routing](STANDALONE.md)
for the device settings, optional rename and licensing details.

## Install VST3 on Windows

1. Extract the ZIP and copy the entire `MicForge.vst3` bundle to
   `C:\Program Files\Common Files\VST3\MicForge.vst3`. Windows may require administrator access.
2. Rescan plugins in your VST3 host if MicForge does not appear automatically.
3. Add **MicForge** to the microphone or audio track's effects chain.

For a local build, the bundle is in `build\MicForge_artefacts\Release\VST3\`.
The repository's `install-vst3.ps1` script can install that build from an elevated PowerShell.

On macOS, build with CMake to produce VST3 and AU (`MicForge.component`) formats
for compatible hosts.

For a local build, see the [developer guide](DEVELOPER_GUIDE.md). For plugin controls, see the [user guide](USER_GUIDE.md).
