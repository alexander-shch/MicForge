#pragma once

#include <juce_core/juce_core.h>

namespace micforge::routing
{
inline bool isVbCablePlayback (const juce::String& name)
{
    return name.containsIgnoreCase ("CABLE Input")
        && (name.containsIgnoreCase ("VB-Audio") || name.containsIgnoreCase ("Virtual Cable"));
}

inline bool isVbCableRecording (const juce::String& name)
{
    return (name.containsIgnoreCase ("CABLE Output") || name.containsIgnoreCase ("MicForge Microphone"))
        && (name.containsIgnoreCase ("VB-Audio") || name.containsIgnoreCase ("Virtual Cable")
            || name.equalsIgnoreCase ("MicForge Microphone"));
}

inline bool isMicrophoneCandidate (const juce::String& name)
{
    return name.isNotEmpty()
        && ! name.containsIgnoreCase ("CABLE")
        && ! name.containsIgnoreCase ("VB-Audio")
        && ! name.containsIgnoreCase ("virtual")
        && ! isVbCableRecording (name)
        && ! name.containsIgnoreCase ("stereo mix")
        && ! name.containsIgnoreCase ("loopback")
        && ! name.containsIgnoreCase ("what u hear");
}

// Prefer the current physical input. If Windows made the cable the default,
// select a replacement only when there is exactly one plausible input.
inline juce::String chooseMicrophone (const juce::String& current, const juce::StringArray& inputs)
{
    if (isMicrophoneCandidate (current) && inputs.contains (current)) return current;
    juce::String candidate;
    for (const auto& input : inputs)
    {
        if (! isMicrophoneCandidate (input)) continue;
        if (candidate.isNotEmpty()) return {};
        candidate = input;
    }
    return candidate;
}
}
