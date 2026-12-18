#pragma once
#include "native-mixer.h"

namespace radio_subtitles::local {

struct WaveSlots {
    float* data{};
    unsigned sound{}, left{}, right{}, channels{};
};
bool readWaveSlots(std::uintptr_t game, std::uintptr_t wave, WaveSlots& slots) noexcept;

enum class FrameResult { Other, Rejected, Silence, Written };
FrameResult mixNativeFrame(std::uintptr_t game, const NativeTarget& target,
                           std::uintptr_t wave, AudioFeed stream, ULONGLONG now = GetTickCount64()) noexcept;

}
