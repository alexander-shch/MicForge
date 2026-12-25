#pragma once
#include "Parameters.h"
#include <utility>

namespace turdpolish
{
struct FactoryPreset
{
    const char* name;
    float lowMid, presence, air, compThreshold, compRatio, makeup, deessThreshold;
    float riderTarget, riderRange, clarity;
    bool rider, dynamic, pitch;
    int fx;
};

inline const std::array<FactoryPreset, 5>& factoryPresets()
{
    static const std::array<FactoryPreset, 5> presets {{
        { "Discord",       -2,  1, 0, -22, 3.0f, 3, -28, -18, 4, .15f, true, true, false, 0 },
        { "Streaming",     -2,  2, 1, -21, 2.5f, 2, -27, -18, 5, .25f, true, true, false, 0 },
        { "Narration",     -1,  1, 1, -24, 2.0f, 2, -30, -20, 3, .10f, true, false, false, 0 },
        { "Clean speech",  0,  0, 0, -20, 2.0f, 0, -28, -18, 0, 0, false, false, false, 0 },
        { "Singing",       -1,  1, 1, -22, 2.5f, 2, -26, -18, 2, .10f, false, true, true, 0 }
    }};
    return presets;
}
} // namespace turdpolish
