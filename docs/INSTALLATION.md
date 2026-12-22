# Installation

Download the Windows standalone executable or VST3 ZIP from the [latest GitHub release](https://github.com/alexander-shch/MicForge/releases/latest). The standalone executable can run directly.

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
