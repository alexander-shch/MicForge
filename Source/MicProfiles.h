#pragma once
#include <juce_data_structures/juce_data_structures.h>

namespace turdpolish
{
/** Named microphone profiles stored in the standalone application's settings. */
class MicProfiles
{
public:
    explicit MicProfiles (juce::PropertySet& settingsIn) : settings (settingsIn) {}
    bool save (const juce::String& mic, const juce::XmlElement& preset)
    {
        if (mic.isEmpty()) return false;
        const auto key = keyFor (mic);
        settings.setValue (key + ".name", mic);
        settings.setValue (key + ".preset", preset.toString());
        return true;
    }
    std::unique_ptr<juce::XmlElement> load (const juce::String& mic) const
    {
        if (mic.isEmpty()) return {};
        const auto key = keyFor (mic);
        if (settings.getValue (key + ".name") != mic) return {};
        auto xml = juce::parseXML (settings.getValue (key + ".preset"));
        return xml != nullptr && xml->hasTagName ("TurdPolishPreset") ? std::move (xml) : nullptr;
    }
    void remove (const juce::String& mic)
    {
        if (mic.isEmpty()) return;
        const auto key = keyFor (mic);
        if (settings.getValue (key + ".name") != mic) return;
        settings.removeValue (key + ".name"); settings.removeValue (key + ".preset");
    }
private:
    static juce::String keyFor (const juce::String& mic) { return "micProfile." + juce::String (mic.hashCode64()); }
    juce::PropertySet& settings;
};
} // namespace turdpolish
