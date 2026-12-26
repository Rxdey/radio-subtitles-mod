#pragma once

#include "station-wheel.h"
#include "radio-bridge.h"

namespace radio_subtitles::local {

bool prepareNativeMixer(std::uintptr_t game);
bool recentNativeFrame(ULONGLONG now);
void routeNativeAudio(std::uintptr_t game, WheelResult status, const NativeTarget& target, bool paused);
ULONGLONG takeNativeFeed();
void WINAPI changeNativeFeed(ULONGLONG client, void* token, PullAudio fn);
void setResidentStatus(const wchar_t* status);
void bindNativeStream(MixerStream* stream);
void unbindNativeStream(MixerStream* stream);
const wchar_t* nativeAudioStatus();
// 发布第三方收音机使用的克隆电台声音编号，供音频线程识别非玩家声道。
void setNativeStationSource(std::uintptr_t manager, std::uintptr_t station, std::uintptr_t asset, WORD sound);

}
