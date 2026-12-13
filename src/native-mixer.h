#pragma once

#include "station-wheel.h"
#include "mixer-stream.h"

namespace radio_subtitles::local {

bool prepareNativeMixer(std::uintptr_t game);
bool recentNativeFrame(ULONGLONG now);
void routeNativeAudio(std::uintptr_t game, WheelResult status, const NativeTarget& target, bool paused);
void bindNativeStream(MixerStream* stream);
void unbindNativeStream(MixerStream* stream);
const wchar_t* nativeAudioStatus();

}
