#pragma once
#include "native-mixer.h"

namespace radio_subtitles::local {

enum class FrameResult { Other, Rejected, Silence, Written };
FrameResult mixNativeFrame(std::uintptr_t game, const NativeTarget& target,
                           std::uintptr_t wave, MixerStream* stream, ULONGLONG now = GetTickCount64()) noexcept;

}
