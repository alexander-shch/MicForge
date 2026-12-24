# Developer guide

TurdPolish uses C++17, JUCE and CMake. The JUCE source is pinned in `third_party/JUCE`.

## Source map

- `Source/PluginProcessor.*` hosts the live processing, state, calibration and session jobs.
- `Source/PluginEditor.*` implements the editor and its visual controls.
- `Source/Dsp.h` and `Source/Pipeline.h` contain the DSP stages and offline processing chain.
- `Source/Calibration.*` analyzes captures and proposes settings.
- `Source/ReferenceMatch.h` and `Source/ReferenceOverlay.h` implement reference fitting and the parameter overlay.
- `Source/Parameters.h` defines the host parameters.
- `Tests/` contains DSP, processor and integration tests.

## Build and test

Requirements include CMake 3.22 or newer and Visual Studio 2019 or 2022 C++ build tools.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```

For Visual Studio 2019, use `Visual Studio 16 2019` as the generator.

Outputs:
- `build/TurdPolish_artefacts/Release/VST3/TurdPolish.vst3`
- `build/TurdPolish_artefacts/Release/Standalone/TurdPolish.exe`

Tests:
```powershell
.\build\Release\TurdPolishTests.exe            # DSP: gate pre-open, STFT reconstruction, limiter, legacy + guided (3-take) calibration analysis, reference fixtures, standalone routing
.\build\Release\TurdPolishProcessorTest.exe    # processor flow, guided takes + per-take retake + Recalibrate, async calibration/refresh/save, retained-reference re-apply, state, A/B align + level match, mono<->stereo layout, live input diagnostics, session playback (loop, SR mismatch, mid-block end, monitor off), Live Monitor, per-take rejection/cancel/failure, UI snapshots + guided UI walk (JUCE_MODAL_LOOPS_PERMITTED=1 on this target only)
.\build\Release\TurdPolishIntegrationTest.exe  # real voice: clipper/voices/Recording (76).wav as three guided takes (noise slices + 21.5..29.5 s speech + loud 21.5..26.5 s) -> session -> WAV export -> Before/After audition + level match
```

`TurdPolishIntegrationTest` looks for `../clipper/voices/Recording (76).wav` relative to the
project (or takes a WAV path as `argv[1]`); it prints `INTEGRATION SKIPPED` and exits 0 if
the fixture is absent. It exercises the 21.5-29.5 s calibration window and the 40.0-50.0 s
session window of that recording, and checks the exported raw/processed WAVs (level, limiter
ceiling, pause noise reduction, gate not chopping speech, A/B difference) and the Before/After
playback match. Session exports from tests go to `build/session_test` and
`build/integration_sessions` (override folder via `TURDPOLISH_SESSION_DIR`).

GitHub Actions runs the DSP and processor tests on pull requests to `main`, pushes to
`main`, version tags, and manual runs. It also builds the Windows installer and runs
`tools/test-installer.ps1`, which installs, launches and removes the app in a temporary
per-user folder. The smoke test skips VB-CABLE installation because that driver can
request administrator approval and a restart.

## Further reading

- [Processing architecture](ARCHITECTURE.md)
- [Calibration and reference tuning](CALIBRATION.md)
- [Sessions and A/B comparison](SESSIONS.md)
- [Release process](RELEASING.md)

To build the Windows setup locally, install Inno Setup 6 and run
`./tools/build-installer.ps1 -Version X.Y.Z` after building the Release standalone and VST3.
