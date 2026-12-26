#pragma once

#include <functional>
#include <juce_core/juce_core.h>

namespace juce { class Component; }

struct StandaloneMicStatus
{
    juce::String message, action;
    bool inputMuted = false;
    juce::String inputDevice, outputDevice;
};

/** Small interface that lets the Windows standalone shell control local playback
    without making its translation unit include the processor's DSP implementation. */
class StandaloneMonitorControl
{
public:
    using SessionPreviewBlockHandler = std::function<void (const float* const*, int, int)>;
    virtual ~StandaloneMonitorControl() = default;
    virtual void setLocalMonitorHandler (std::function<bool (bool)> handler) = 0;
    virtual bool setLocalMonitorEnabled (bool enabled) = 0;
    virtual bool isLocalMonitorEnabled() const noexcept = 0;
    virtual void setSessionPreviewHandler (std::function<bool (bool)> handler) = 0;
    virtual void setSessionPreviewBlockHandler (SessionPreviewBlockHandler handler) = 0;
    virtual bool setPrivateSessionPreviewEnabled (bool enabled) = 0;
    virtual void setShortcutMenuHandler (std::function<void (juce::Component&)> handler) = 0;
    virtual void setSignalCheckHandler (std::function<void (juce::Component&)> handler) = 0;
    virtual void setMicStatusHandlers (std::function<StandaloneMicStatus()> read,
                                       std::function<void (juce::Component&)> recover) = 0;
};

class StandaloneShortcutTarget
{
public:
    enum class SuperstarResult { enabled, disabled, unavailable, busy };
    virtual ~StandaloneShortcutTarget() = default;
    virtual SuperstarResult toggleSuperstarFromShortcut() = 0;
};
