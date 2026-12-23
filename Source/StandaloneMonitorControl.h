#pragma once

#include <functional>

namespace juce { class Component; }

/** Small interface that lets the Windows standalone shell control local playback
    without making its translation unit include the processor's DSP implementation. */
class StandaloneMonitorControl
{
public:
    virtual ~StandaloneMonitorControl() = default;
    virtual void setLocalMonitorHandler (std::function<bool (bool)> handler) = 0;
    virtual bool setLocalMonitorEnabled (bool enabled) = 0;
    virtual bool isLocalMonitorEnabled() const noexcept = 0;
    virtual void setShortcutMenuHandler (std::function<void (juce::Component&)> handler) = 0;
    virtual void setSignalCheckHandler (std::function<void (juce::Component&)> handler) = 0;
};

class StandaloneShortcutTarget
{
public:
    enum class SuperstarResult { enabled, disabled, calibrationNeeded, busy };
    virtual ~StandaloneShortcutTarget() = default;
    virtual SuperstarResult toggleSuperstarFromShortcut() = 0;
};
