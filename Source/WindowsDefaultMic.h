#pragma once

#include <juce_core/juce_core.h>

namespace turdpolish::windows_audio
{
enum class DefaultMicResult { unavailable, ambiguous, failed, alreadyDefault, restored };

// Operates only on an active VB-CABLE recording endpoint. Call on the message
// thread after the standalone audio route is working.
DefaultMicResult restoreVbCableDefaultMic();

// Preserve the user's playback defaults across the optional VB-CABLE driver install.
bool capturePlaybackDefaults (const juce::File& snapshot);
bool restorePlaybackDefaults (const juce::File& snapshot, bool keepSnapshot);
}
