#pragma once

#include <array>

namespace crystal::controls {
inline constexpr std::array articulationNames{"Strike", "Rub"};
inline constexpr std::array pitchNames{"Standard A440", "Bowl Tuning"};
inline constexpr int keyswitchBase = 12;
inline constexpr int defaultViewLow = keyswitchBase;
inline constexpr int defaultViewHigh = 83;

inline int articulationForKey(int note)
{
    const auto slot = note - keyswitchBase;
    return slot >= 0 && slot < int(articulationNames.size()) ? slot : -1;
}
}
