#pragma once
#include <Windows.h>
#include <cstdint>

namespace radio_subtitles::local {
bool probeActive();
void toggleProbe();
void pollRadioProbe(std::uintptr_t game, ULONGLONG now, bool tuned, bool paused);
}
