# Release process

Pull requests into `main` and every push to `main` run the **Windows release** workflow.
It builds the standalone app and VST3, runs the DSP and processor tests, and smoke-tests
the installed app without installing the audio driver. A release-worthy push to `main`
publishes a GitHub Release after the checks pass, with a semantic version tag such as
`v0.1.1`.
JUCE is checked out from the pinned submodule revision.

Windows CI caches the JUCE source archive by its pinned Git revision and caches
MSVC compilation results with sccache through GitHub Actions. The workflow uses
Ninja Multi-Config so CMake can invoke the compiler cache. The build log includes
cache statistics. A new JUCE revision or compiler toolchain may require a cold
build. GitHub limits cache visibility by branch, so the first build on `main` can
also be cold after a pull request. The bundled VB-CABLE archive is already in
the repository and is verified before packaging.

Use Conventional Commits to choose the next version automatically.

| Commit example | Version change |
|---|---|
| `fix(eq): restore defaults on reset` | Patch, such as 0.1.0 to 0.1.1 |
| `feat: add preset browser` | Minor, such as 0.1.1 to 0.2.0 |
| `feat!: change preset format` | Major, such as 0.2.0 to 1.0.0 |

A `BREAKING CHANGE:` footer also triggers a major release. Performance changes,
refactors, reverts and legacy unstructured commits receive a patch release.
Documentation, CI, build, test, style and chore commits alone do not publish a release.
The highest change level since the previous version tag wins. Before the first
version tag, the workflow uses the base version in `CMakeLists.txt`.

The calculated version is embedded in the build and used for the tag, download
names and grouped release notes. Each release contains a standalone `.exe`, a Windows
setup `.exe`, a VST3 `.zip`, and `SHA256SUMS.txt`. A manually pushed `vX.Y.Z` tag also publishes that
exact version after the tests pass.
Extract the ZIP and follow the [installation guide](INSTALLATION.md).
The executable can be run directly. Windows may show a warning for unsigned builds.

For a build without publishing, run **Windows release** from the Actions tab.
Its downloadable artifact contains the same files. To package an existing local
Release build, run `./tools/package-windows.ps1 -Version 0.1.0`.

The Windows installer bundles the unmodified VB-Audio VB-CABLE package. The build
script verifies its pinned SHA-256 and the setup executable's Authenticode signature.
The automated install smoke test skips the driver task because installing an audio
driver can require administrator approval and a Windows restart. It verifies the
per-user app installation, launch and uninstall path.
When updating the package, review [VB-Audio's licensing terms](https://vb-audio.com/Services/licensing.htm),
update the archive and hash in `tools/build-installer.ps1`, and retest driver installation.
