#pragma once

#include <array>
#include <algorithm>

namespace turdpolish
{
enum class Module : int
{
    gate, denoise, plosive, click, clarity, echo, eq, dynamicEq, compressor,
    deEsser, rider, pitch, voiceFx, reverb, limiter, count
};

inline constexpr int moduleCount = (int) Module::count;
inline constexpr std::array<const char*, moduleCount> moduleNames {
    "Gate", "Denoise", "Plosive Filter", "De-Click", "Clarity", "Room Echo Reduction",
    "EQ", "Dynamic EQ", "Compressor", "De-Esser", "Gain Rider", "Pitch Correction",
    "Voice FX", "Reverb", "Limiter"
};
inline constexpr std::array<const char*, moduleCount> modulePositionIds {
    "modulePosition0", "modulePosition1", "modulePosition2", "modulePosition3", "modulePosition4",
    "modulePosition5", "modulePosition6", "modulePosition7", "modulePosition8", "modulePosition9",
    "modulePosition10", "modulePosition11", "modulePosition12", "modulePosition13", "modulePosition14"
};
using ModuleOrder = std::array<int, moduleCount>;
inline constexpr ModuleOrder defaultModuleOrder { 0, 1, 2, 3, 6, 7, 8, 9, 10, 4, 5, 11, 12, 13, 14 };
inline constexpr ModuleOrder defaultModulePositions { 0, 1, 2, 3, 9, 10, 4, 5, 6, 7, 8, 11, 12, 13, 14 };
inline constexpr ModuleOrder previousDefaultModulePositions { 0, 1, 2, 3, 10, 11, 4, 5, 6, 7, 8, 9, 12, 13, 14 };
inline constexpr std::array<int, 6> groupStarts { 0, 4, 8, 11, 14, 15 };
inline constexpr std::array<const char*, 5> moduleGroupNames { "Input cleanup", "Tone and dynamics", "Finishing", "Effects", "Final safety" };

inline int moduleGroup (int id) noexcept
{
    const int position = defaultModulePositions[(size_t) id];
    return position < 4 ? 0 : position < 8 ? 1 : position < 11 ? 2 : position < 14 ? 3 : 4;
}

// Position parameters can temporarily overlap during host automation. Break ties by module ID.
inline ModuleOrder resolveModuleOrder (const ModuleOrder& positions, int legacyOrder) noexcept
{
    auto result = defaultModuleOrder;
    if ((positions == defaultModulePositions || positions == previousDefaultModulePositions)
        && legacyOrder > 0 && legacyOrder < 6)
    {
        constexpr int legacy[6][4] { {6,7,8,9}, {6,7,9,8}, {8,6,7,9},
                                     {8,9,6,7}, {9,6,7,8}, {9,8,6,7} };
        std::copy_n (legacy[legacyOrder], 4, result.begin() + 4);
        return result;
    }
    for (int i = 1; i < moduleCount; ++i)
    {
        const int id = result[(size_t) i];
        int j = i;
        while (j > 0 && moduleGroup (result[(size_t) (j - 1)]) == moduleGroup (id)
               && positions[(size_t) result[(size_t) (j - 1)]] > positions[(size_t) id])
        {
            result[(size_t) j] = result[(size_t) (j - 1)];
            --j;
        }
        result[(size_t) j] = id;
    }
    return result;
}
} // namespace turdpolish
