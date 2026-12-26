#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <cstring>
#include "ModuleOrder.h"

namespace turdpolish
{
namespace pid
{
inline constexpr const char* inputGain = "inputGain";
inline constexpr const char* outputGain = "outputGain";
inline constexpr const char* gateEnabled = "gateEnabled";
inline constexpr const char* gateThreshold = "gateThreshold";
inline constexpr const char* gateCloseOffset = "gateCloseOffset";
inline constexpr const char* gateRange = "gateRange";
inline constexpr const char* gateAttack = "gateAttack";
inline constexpr const char* gateHold = "gateHold";
inline constexpr const char* gateRelease = "gateRelease";
inline constexpr const char* gateLookahead = "gateLookahead";
inline constexpr const char* gateScFreq = "gateScFreq";
inline constexpr const char* nrEnabled = "nrEnabled";
inline constexpr const char* nrStrength = "nrStrength";
inline constexpr const char* eqEnabled = "eqEnabled";
inline constexpr const char* eqHpfFreq = "eqHpfFreq";
inline constexpr const char* eqFreq[4] = { "eq1Freq", "eq2Freq", "eq3Freq", "eq4Freq" };
inline constexpr const char* eqGain[4] = { "eq1Gain", "eq2Gain", "eq3Gain", "eq4Gain" };
inline constexpr const char* eqQ[4] = { "eq1Q", "eq2Q", "eq3Q", "eq4Q" };
inline constexpr const char* extraEqEnabled[2] = { "eq5Enabled", "eq6Enabled" };
inline constexpr const char* extraEqFreq[2] = { "eq5Freq", "eq6Freq" };
inline constexpr const char* extraEqGain[2] = { "eq5Gain", "eq6Gain" };
inline constexpr const char* extraEqQ[2] = { "eq5Q", "eq6Q" };
inline constexpr const char* compEnabled = "compEnabled";
inline constexpr const char* compThreshold = "compThreshold";
inline constexpr const char* compRatio = "compRatio";
inline constexpr const char* compAttack = "compAttack";
inline constexpr const char* compRelease = "compRelease";
inline constexpr const char* compMakeup = "compMakeup";
inline constexpr const char* compKnee = "compKnee";
inline constexpr const char* deessEnabled = "deessEnabled";
inline constexpr const char* deessFreq = "deessFreq";
inline constexpr const char* deessThreshold = "deessThreshold";
inline constexpr const char* deessRatio = "deessRatio";
inline constexpr const char* deessMaxReduction = "deessMaxReduction";
inline constexpr const char* limiterEnabled = "limiterEnabled";
inline constexpr const char* limiterCeiling = "limiterCeiling";
inline constexpr const char* reverbEnabled = "reverbEnabled";
inline constexpr const char* reverbSize = "reverbSize";
inline constexpr const char* reverbMix = "reverbMix";
inline constexpr const char* calSeconds = "calSeconds";
inline constexpr const char* compareDry = "compareDry";
inline constexpr const char* compareMatch = "compareMatch";
inline constexpr const char* monitorEnabled = "monitorEnabled";
inline constexpr const char* liveBypass = "liveBypass";
inline constexpr const char* referenceAmount = "referenceAmount";
inline constexpr const char* referenceBypass = "referenceBypass";
inline constexpr const char* dynamicEqEnabled = "dynamicEqEnabled";
inline constexpr const char* dynamicEqFreq = "dynamicEqFreq";
inline constexpr const char* dynamicEqQ = "dynamicEqQ";
inline constexpr const char* dynamicEqThreshold = "dynamicEqThreshold";
inline constexpr const char* dynamicEqRange = "dynamicEqRange";
inline constexpr const char* riderEnabled = "riderEnabled";
inline constexpr const char* riderTarget = "riderTarget";
inline constexpr const char* riderRange = "riderRange";
inline constexpr const char* riderResponse = "riderResponse";
inline constexpr const char* riderFloor = "riderFloor";
inline constexpr const char* plosiveEnabled = "plosiveEnabled";
inline constexpr const char* plosiveAmount = "plosiveAmount";
inline constexpr const char* clickEnabled = "clickEnabled";
inline constexpr const char* clickAmount = "clickAmount";
inline constexpr const char* clarityEnabled = "clarityEnabled";
inline constexpr const char* clarityAmount = "clarityAmount";
inline constexpr const char* echoEnabled = "echoEnabled";
inline constexpr const char* echoAmount = "echoAmount";
inline constexpr const char* noiseMode = "noiseMode";
inline constexpr const char* pitchEnabled = "pitchEnabled";
inline constexpr const char* pitchStrength = "pitchStrength";
inline constexpr const char* pitchKey = "pitchKey";
inline constexpr const char* pitchScale = "pitchScale";
inline constexpr const char* fxEnabled = "fxEnabled";
inline constexpr const char* fxMode = "fxMode";
inline constexpr const char* fxAmount = "fxAmount";
inline constexpr const char* chainOrder = "chainOrder";
} // namespace pid

inline const char* moduleEnabledId (int index) noexcept
{
    constexpr const char* ids[moduleCount] { pid::gateEnabled, pid::nrEnabled, pid::plosiveEnabled,
        pid::clickEnabled, pid::clarityEnabled, pid::echoEnabled, pid::eqEnabled, pid::dynamicEqEnabled,
        pid::compEnabled, pid::deessEnabled, pid::riderEnabled, pid::pitchEnabled, pid::fxEnabled,
        pid::reverbEnabled, pid::limiterEnabled };
    return index >= 0 && index < moduleCount ? ids[index] : nullptr;
}

using APVTS = juce::AudioProcessorValueTreeState;

struct ParamInfo
{
    const char* id;
    const char* name;
    float min, max, def, step;
    const char* unit;
    const char* group;
};

// One shared table that drives parameter creation and the editor's knob layout.
inline const std::vector<ParamInfo>& getParamTable()
{
    static const std::vector<ParamInfo> table = {
        { pid::inputGain,      "Input Trim",    -24.0f, 24.0f,  0.0f, 0.1f, "dB", "Global" },
        { pid::outputGain,     "Output Trim",   -12.0f, 12.0f,  0.0f, 0.1f, "dB", "Global" },

        { pid::gateThreshold,  "Threshold",     -80.0f,  0.0f, -40.0f, 0.1f, "dB", "Gate" },
        { pid::gateCloseOffset,"Hysteresis",      1.0f, 12.0f,  4.0f, 0.1f, "dB", "Gate" },
        { pid::gateRange,      "Range",           0.0f, 80.0f, 40.0f, 0.5f, "dB", "Gate" },
        { pid::gateAttack,     "Attack",          1.0f, 50.0f, 15.0f, 0.5f, "ms", "Gate" },
        { pid::gateHold,       "Hold",            0.0f, 500.0f,120.0f, 1.0f, "ms", "Gate" },
        { pid::gateRelease,    "Release",        10.0f, 1000.0f,180.0f, 1.0f, "ms", "Gate" },
        { pid::gateLookahead,  "Lookahead",       0.0f, 50.0f, 20.0f, 0.5f, "ms", "Gate" },
        { pid::gateScFreq,     "Sidechain HPF",  30.0f, 300.0f,100.0f, 1.0f, "Hz", "Gate" },

        { pid::nrStrength,     "Amount",          0.0f,  1.0f,  0.5f, 0.01f, "",  "Denoise" },

        { pid::eqHpfFreq,      "HPF",            20.0f, 200.0f, 80.0f, 1.0f, "Hz", "EQ" },
        { pid::eqFreq[0],      "B1 Freq",        60.0f, 350.0f,180.0f, 1.0f, "Hz", "EQ" },
        { pid::eqGain[0],      "B1 Gain",       -12.0f, 12.0f,  0.0f, 0.1f, "dB", "EQ" },
        { pid::eqQ[0],         "B1 Q",            0.3f,  5.0f,  1.0f, 0.01f,"",   "EQ" },
        { pid::eqFreq[1],      "B2 Freq",       250.0f,1500.0f,450.0f, 1.0f, "Hz", "EQ" },
        { pid::eqGain[1],      "B2 Gain",       -12.0f, 12.0f,  0.0f, 0.1f, "dB", "EQ" },
        { pid::eqQ[1],         "B2 Q",            0.3f,  5.0f,  1.2f, 0.01f,"",   "EQ" },
        { pid::eqFreq[2],      "B3 Freq",      1000.0f,6000.0f,2800.0f,1.0f, "Hz", "EQ" },
        { pid::eqGain[2],      "B3 Gain",       -12.0f, 12.0f,  0.0f, 0.1f, "dB", "EQ" },
        { pid::eqQ[2],         "B3 Q",            0.3f,  5.0f,  1.0f, 0.01f,"",   "EQ" },
        { pid::eqFreq[3],      "B4 Freq",      4000.0f,16000.0f,8000.0f,1.0f,"Hz", "EQ" },
        { pid::eqGain[3],      "B4 Gain",       -12.0f, 12.0f,  0.0f, 0.1f, "dB", "EQ" },
        { pid::eqQ[3],         "B4 Q",            0.3f,  5.0f,  0.8f, 0.01f,"",   "EQ" },

        { pid::compThreshold,  "Threshold",     -60.0f,  0.0f, -20.0f, 0.1f, "dB", "Compressor" },
        { pid::compRatio,      "Ratio",           1.0f, 10.0f,  3.0f, 0.1f, ":1", "Compressor" },
        { pid::compAttack,     "Attack",          0.5f,100.0f, 20.0f, 0.5f, "ms", "Compressor" },
        { pid::compRelease,    "Release",        10.0f,1000.0f,150.0f, 1.0f, "ms", "Compressor" },
        { pid::compMakeup,     "Makeup",          0.0f, 24.0f,  0.0f, 0.1f, "dB", "Compressor" },
        { pid::compKnee,       "Knee",            0.0f, 12.0f,  6.0f, 0.1f, "dB", "Compressor" },

        { pid::deessFreq,      "Frequency",    3000.0f,10000.0f,6500.0f,10.0f,"Hz", "De-Esser" },
        { pid::deessThreshold, "Threshold",     -60.0f, -5.0f, -28.0f, 0.1f, "dB", "De-Esser" },
        { pid::deessRatio,     "Ratio",           1.0f, 10.0f,  4.0f, 0.1f, ":1", "De-Esser" },
        { pid::deessMaxReduction,"Max Reduction", 0.0f, 18.0f,  6.0f, 0.1f, "dB", "De-Esser" },

        { pid::limiterCeiling, "Ceiling",        -6.0f,  0.0f, -1.0f, 0.1f, "dB", "Limiter" },
        { pid::reverbSize,     "Size",           0.0f,100.0f, 25.0f, 1.0f, "%",  "Reverb" },
        { pid::reverbMix,      "Dry/Wet",        0.0f, 12.0f,  5.0f, 0.1f, "%",  "Reverb" },
        { pid::calSeconds,     "Cal Length",      5.0f, 15.0f,  8.0f, 1.0f, "s",  "Calibration" },
        { pid::dynamicEqFreq, "Frequency", 120.0f, 6000.0f, 350.0f, 1.0f, "Hz", "Dynamic EQ" },
        { pid::dynamicEqQ, "Q", 0.3f, 5.0f, 1.2f, 0.01f, "", "Dynamic EQ" },
        { pid::dynamicEqThreshold, "Threshold", -60.0f, 0.0f, -26.0f, 0.1f, "dB", "Dynamic EQ" },
        { pid::dynamicEqRange, "Max cut", 0.0f, 12.0f, 4.0f, 0.1f, "dB", "Dynamic EQ" },
        { pid::riderTarget, "Target", -30.0f, -10.0f, -18.0f, 0.1f, "dB", "Gain Rider" },
        { pid::riderRange, "Max gain", 0.0f, 12.0f, 6.0f, 0.1f, "dB", "Gain Rider" },
        { pid::riderResponse, "Response", 0.25f, 5.0f, 1.5f, 0.05f, "s", "Gain Rider" },
        { pid::riderFloor, "Noise floor", -70.0f, -30.0f, -50.0f, 0.1f, "dB", "Gain Rider" },
        { pid::plosiveAmount, "Amount", 0, 1, .5f, .01f, "", "Plosive Filter" },
        { pid::clickAmount, "Sensitivity", 0, 1, .5f, .01f, "", "De-Click" },
        { pid::clarityAmount, "Amount", 0, 1, .35f, .01f, "", "Clarity" },
        { pid::echoAmount, "Amount", 0, 1, .4f, .01f, "", "Room Echo Reduction" },
        { pid::noiseMode, "Noise mode", 0, 3, 0, 1, "", "Denoise" },
        { pid::pitchStrength, "Strength", 0, 1, .7f, .01f, "", "Pitch Correction" },
        { pid::pitchKey, "Key", 0, 11, 0, 1, "", "Pitch Correction" },
        { pid::pitchScale, "Scale", 0, 2, 0, 1, "", "Pitch Correction" },
        { pid::fxMode, "Effect", 0, 4, 0, 1, "", "Voice FX" },
        { pid::fxAmount, "Mix", 0, 1, .5f, .01f, "", "Voice FX" },
        { pid::chainOrder, "Processor order", 0, 5, 0, 1, "", "Global" },
    };
    return table;
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;
    auto addFloat = [&] (const char* id, const char* name, float mn, float mx, float def, float step, const char* unit)
    {
        juce::NormalisableRange<float> range (mn, mx, step);
        juce::AudioParameterFloatAttributes attrs;
        attrs = attrs.withLabel (unit);
        params.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, range, def, attrs));
    };
    auto addBool = [&] (const char* id, const char* name, bool def)
    {
        params.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def));
    };

    addFloat (pid::inputGain, "Input Trim", -24.0f, 24.0f, 0.0f, 0.1f, "dB");
    addFloat (pid::outputGain, "Output Trim", -12.0f, 12.0f, 0.0f, 0.1f, "dB");

    addBool (pid::gateEnabled, "Gate Enabled", true);
    addFloat (pid::gateThreshold, "Gate Threshold", -80.0f, 0.0f, -45.0f, 0.1f, "dB");
    addFloat (pid::gateCloseOffset, "Gate Hysteresis", 1.0f, 12.0f, 4.0f, 0.1f, "dB");
    addFloat (pid::gateRange, "Gate Range", 0.0f, 80.0f, 40.0f, 0.5f, "dB");
    addFloat (pid::gateAttack, "Gate Attack", 1.0f, 50.0f, 15.0f, 0.5f, "ms");
    addFloat (pid::gateHold, "Gate Hold", 0.0f, 500.0f, 120.0f, 1.0f, "ms");
    addFloat (pid::gateRelease, "Gate Release", 10.0f, 1000.0f, 180.0f, 1.0f, "ms");
    addFloat (pid::gateLookahead, "Gate Lookahead", 0.0f, 50.0f, 20.0f, 0.5f, "ms");
    addFloat (pid::gateScFreq, "Gate Sidechain HPF", 30.0f, 300.0f, 100.0f, 1.0f, "Hz");

    addBool (pid::nrEnabled, "Denoise Enabled", true);
    addFloat (pid::nrStrength, "Denoise Amount", 0.0f, 1.0f, 0.5f, 0.01f, "");

    addBool (pid::eqEnabled, "EQ Enabled", true);
    addFloat (pid::eqHpfFreq, "EQ HPF", 20.0f, 200.0f, 80.0f, 1.0f, "Hz");
    const float fMin[4] = { 60.0f, 250.0f, 1000.0f, 4000.0f };
    const float fMax[4] = { 350.0f, 1500.0f, 6000.0f, 16000.0f };
    const float fDef[4] = { 180.0f, 450.0f, 2800.0f, 8000.0f };
    const float qDef[4] = { 1.0f, 1.2f, 1.0f, 0.8f };
    for (int i = 0; i < 4; ++i)
    {
        addFloat (pid::eqFreq[i], ("EQ Band " + juce::String (i + 1) + " Freq").toRawUTF8(), fMin[i], fMax[i], fDef[i], 1.0f, "Hz");
        addFloat (pid::eqGain[i], ("EQ Band " + juce::String (i + 1) + " Gain").toRawUTF8(), -12.0f, 12.0f, 0.0f, 0.1f, "dB");
        addFloat (pid::eqQ[i], ("EQ Band " + juce::String (i + 1) + " Q").toRawUTF8(), 0.3f, 5.0f, qDef[i], 0.01f, "");
    }

    addBool (pid::compEnabled, "Compressor Enabled", true);
    addFloat (pid::compThreshold, "Comp Threshold", -60.0f, 0.0f, -20.0f, 0.1f, "dB");
    addFloat (pid::compRatio, "Comp Ratio", 1.0f, 10.0f, 3.0f, 0.1f, ":1");
    addFloat (pid::compAttack, "Comp Attack", 0.5f, 100.0f, 20.0f, 0.5f, "ms");
    addFloat (pid::compRelease, "Comp Release", 10.0f, 1000.0f, 150.0f, 1.0f, "ms");
    addFloat (pid::compMakeup, "Comp Makeup", 0.0f, 24.0f, 0.0f, 0.1f, "dB");
    addFloat (pid::compKnee, "Comp Knee", 0.0f, 12.0f, 6.0f, 0.1f, "dB");

    addBool (pid::deessEnabled, "De-Esser Enabled", true);
    addFloat (pid::deessFreq, "De-Esser Frequency", 3000.0f, 10000.0f, 6500.0f, 10.0f, "Hz");
    addFloat (pid::deessThreshold, "De-Esser Threshold", -60.0f, -5.0f, -28.0f, 0.1f, "dB");
    addFloat (pid::deessRatio, "De-Esser Ratio", 1.0f, 10.0f, 4.0f, 0.1f, ":1");
    addFloat (pid::deessMaxReduction, "De-Esser Max Reduction", 0.0f, 18.0f, 6.0f, 0.1f, "dB");

    addBool (pid::limiterEnabled, "Limiter Enabled", true);
    addFloat (pid::limiterCeiling, "Limiter Ceiling", -6.0f, 0.0f, -1.0f, 0.1f, "dB");

    addFloat (pid::calSeconds, "Calibration Length", 5.0f, 15.0f, 8.0f, 1.0f, "s");
    addBool (pid::compareDry, "A/B Compare Original", false);
    addBool (pid::compareMatch, "A/B Level Match", false);
    addBool (pid::monitorEnabled, "Live Monitor", true);
    addFloat (pid::referenceAmount, "Reference Match Amount", 0.0f, 100.0f, 100.0f, 0.1f, "%");
    addBool (pid::referenceBypass, "Bypass Reference Match", false);

    // Append new parameters to preserve existing host parameter indices.
    addBool (pid::extraEqEnabled[0], "EQ 5 Mid Enabled", false);
    addFloat (pid::extraEqFreq[0], "EQ 5 Mid Frequency", 500, 1500, 850, 1, "Hz");
    addFloat (pid::extraEqGain[0], "EQ 5 Mid Gain", -12, 12, 0, .1f, "dB");
    addFloat (pid::extraEqQ[0], "EQ 5 Mid Q", .3f, 5, 1, .01f, "");
    addBool (pid::extraEqEnabled[1], "EQ 6 High Shelf Enabled", false);
    addFloat (pid::extraEqFreq[1], "EQ 6 High Shelf Frequency", 6000, 16000, 10000, 1, "Hz");
    addFloat (pid::extraEqGain[1], "EQ 6 High Shelf Gain", -12, 12, 0, .1f, "dB");
    addFloat (pid::extraEqQ[1], "EQ 6 High Shelf Q", .5f, 1.2f, .707f, .001f, "");

    addBool (pid::reverbEnabled, "Reverb Enabled", false);
    for (const auto& info : getParamTable())
        if (std::strcmp (info.id, pid::reverbSize) == 0 || std::strcmp (info.id, pid::reverbMix) == 0)
            addFloat (info.id, std::strcmp (info.id, pid::reverbSize) == 0 ? "Reverb Size" : "Reverb Dry/Wet",
                      info.min, info.max, info.def, info.step, info.unit);

    // Append new host parameters to preserve existing parameter indices.
    addBool (pid::dynamicEqEnabled, "Dynamic EQ Enabled", false);
    addBool (pid::riderEnabled, "Gain Rider Enabled", false);
    for (const auto& info : getParamTable())
        if (juce::String (info.group) == "Dynamic EQ" || juce::String (info.group) == "Gain Rider")
            addFloat (info.id, info.name, info.min, info.max, info.def, info.step, info.unit);

    for (const auto& pair : { std::pair { pid::plosiveEnabled, "Plosive Filter Enabled" },
                              std::pair { pid::clickEnabled, "De-Click Enabled" },
                              std::pair { pid::clarityEnabled, "Clarity Enabled" },
                              std::pair { pid::echoEnabled, "Room Echo Reduction Enabled" },
                              std::pair { pid::pitchEnabled, "Pitch Correction Enabled" },
                              std::pair { pid::fxEnabled, "Voice FX Enabled" } })
        addBool (pair.first, pair.second, false);
    for (const auto& info : getParamTable())
        if (std::strcmp (info.id, pid::plosiveAmount) == 0 || std::strcmp (info.id, pid::clickAmount) == 0 || std::strcmp (info.id, pid::clarityAmount) == 0
            || std::strcmp (info.id, pid::echoAmount) == 0 || std::strcmp (info.id, pid::noiseMode) == 0 || std::strcmp (info.id, pid::pitchStrength) == 0
            || std::strcmp (info.id, pid::pitchKey) == 0 || std::strcmp (info.id, pid::pitchScale) == 0 || std::strcmp (info.id, pid::fxMode) == 0
            || std::strcmp (info.id, pid::fxAmount) == 0 || std::strcmp (info.id, pid::chainOrder) == 0)
            addFloat (info.id, info.name, info.min, info.max, info.def, info.step, info.unit);

    // Keep existing host parameter indices stable when adding movable modules.
    for (int i = 0; i < moduleCount; ++i)
        addFloat (modulePositionIds[(size_t) i], (juce::String (moduleNames[(size_t) i]) + " Position").toRawUTF8(),
                  0, moduleCount - 1, (float) defaultModulePositions[(size_t) i], 1, "");
    addBool (pid::liveBypass, "Live Processing Bypass", false);
    return { params.begin(), params.end() };
}

} // namespace turdpolish
