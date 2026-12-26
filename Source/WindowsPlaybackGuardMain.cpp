#include "WindowsDefaultMic.h"

// Used by the installer around the optional VB-CABLE driver installation.
int wmain (int argc, wchar_t** argv)
{
    if (argc != 3) return 2;
    const juce::String action (argv[1]);
    const juce::String path (argv[2]);
    if (! juce::File::isAbsolutePath (path)) return 2;
    const juce::File snapshot { path };
    if (action == "capture")
    {
        snapshot.deleteFile();
        return turdpolish::windows_audio::capturePlaybackDefaults (snapshot) ? 0 : 1;
    }
    if (action == "restore")
        return turdpolish::windows_audio::restorePlaybackDefaults (snapshot, true) ? 0 : 1;
    return 2;
}
