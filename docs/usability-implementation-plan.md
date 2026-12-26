# Usability and reliability implementation plan

This plan turns the product audit into a staged backlog. Work proceeds in priority order. Each item must be reviewed, built, and tested before the next implementation begins. Hardware routing and external-app behavior require a separate manual verification pass.

## Ranked findings

Impact scores are relative estimates out of 10 based on functional failure risk, user harm or confusion, and recovery difficulty. They are grounded in the inspected code and exercised flows, not a user study.

| Rank | Score | Recommendation and reason | Status |
| --- | ---: | --- | --- |
| 1 | 10.0 | Keep session previews private by default because an unintended route could put audition audio into the virtual microphone. | Done |
| 2 | 9.8 | Preserve live microphone mute through reset and preset loads because reopening a live path can surprise users and create feedback. | Done |
| 3 | 9.6 | Recover input and output routes after device changes because a stale device can leave the core microphone path silent. | Done |
| 4 | 9.4 | Export with the latest completed processing state because the WAV must match the settings shown to the user. | Done |
| 5 | 9.2 | Separate live bypass from Before/After comparison because a listening control should not silently change live microphone processing. | Done |
| 6 | 9.0 | Confirm destructive reset and clear obsolete undo history because calibration takes and reference data cannot be restored by parameter undo. | Done |
| 7 | 8.8 | Put mic connection checks in the primary flow because users need to know whether the selected input and virtual output are usable. | Done |
| 8 | 8.6 | Offer Simple mode while retaining Advanced controls because the full processor surface otherwise exposes too many unfamiliar choices at once. | Done |
| 9 | 8.4 | Provide a short voice sample because users can hear Before/After without first recording calibration takes or managing WAV files. | Done |
| 10 | 8.1 | Report measured calibration problems because a user can act on clipping, weak speech level, or poor noise separation. | Done |
| 11 | 7.9 | Add bounded plain-language sound controls because common changes should not require tuning several DSP parameters. | Done |
| 12 | 7.6 | Make mic status and the main setup action prominent because the first useful step should be visible without exploring panels. | Done |
| 13 | 7.4 | Pair meter values with next steps because decibels and loudness units alone do not tell a new user how to recover. | Done |
| 14 | 7.2 | Enable keyboard access and visible focus because Advanced sliders were previously skipped by keyboard navigation. | Done |
| 15 | 7.0 | Distinguish Mic check, Voice test, and Set up mic because they validate routing, record a sample, and perform guided setup respectively. | Done |

## Audit summary

### Strong points

- The app separates live microphone output from private session audition, and the standalone preview path has automated coverage.
- A first-time user has a short sample path and a guided setup path, while detailed processing remains available in Advanced mode.
- The visual system uses a consistent dark surface with a restrained orange action color. Minimum-width and wide-layout snapshots show the primary controls fitting without overlap.
- Reset, export, input recovery, and comparison behavior have focused regression coverage in the workspace test suite.

### Weak points found and addressed

- Preview routing could expose a private audition to the virtual microphone. It is now private by default and covered by tests.
- Reset could discard calibration and reference state without a clear warning. Confirmation now explains what is removed and retained.
- The separate Mic check and short sample actions had similar names, and the empty-session hint omitted the quick path. The labels and hint now distinguish both routes.
- Advanced controls were not keyboard reachable, and custom combo/toggle styling did not show focus. Keyboard access and visible focus indicators are now present.
- The empty-session message sat over a dotted waveform placeholder. The placeholder line was removed and the current snapshot was rechecked.

### Remaining verification limits

- Physical microphone selection, device disconnect/reconnect, virtual-microphone delivery to another app, and real playback feedback were not exercised on hardware.
- Snapshot checks cover 800×640 and 1366×768 layouts. Other host scaling, high-DPI configurations, and unusual plugin windows remain unverified.

## Stage 1 — Protect microphone state and output

1. [x] Preserve the current live microphone mute state when resetting sound settings or loading a preset. Add regression tests.
2. [x] Keep session previews private by default so they cannot reach the virtual microphone unintentionally. Define and test an explicit broadcast path if one remains available.
3. [x] Ensure WAV export uses the latest completed processing settings, or visibly waits for the update before exporting.
4. [x] Improve device disconnect and reconnect recovery while respecting deliberate Windows audio-device choices.
5. [x] Separate live processing bypass from the Before/After controls used to compare a recording.
6. [x] Make reset behavior clear and keep Undo/Redo limited to recoverable parameter changes. Confirm before clearing calibration/reference data, explain which saved microphone data remains, and clear the undo history after reset.

## Stage 2 — Simplify the everyday flow

7. [x] Add a beginner-friendly Simple mode while retaining the existing detailed controls in Advanced mode.
8. [x] Bring microphone connection checks into the primary flow and explain which virtual microphone to select in other applications.
9. [x] Add a short private voice test that can be replayed as Original and Processed without recalibration or file management.
10. [x] Improve calibration completion feedback using measurements the app actually collects.
11. [x] Add a small set of bounded, plain-language sound controls backed by the existing processors.

## Stage 3 — Refine presentation and feedback

12. [x] Improve hierarchy so microphone status and the main next action are immediately apparent.
13. [x] Pair technical meters with accurate, actionable guidance.
14. [x] Improve readability, contrast, keyboard focus, and scaling behavior.
15. [x] Clarify labels and terminology throughout the everyday flow.

## Per-change acceptance checks

- Re-read changed code and review the diff for unintended behavior.
- Build the affected targets from this workspace.
- Run focused tests and the relevant existing test suite.
- Add regression coverage for defects before considering the item complete.
- Report hardware-dependent behavior as unverified when it was not exercised on a physical device.
