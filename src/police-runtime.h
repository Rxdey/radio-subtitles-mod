#pragma once

#include <Windows.h>
#include <atomic>

namespace police_runtime {

// 禁用时音频线程直接调用游戏原函数，诊断仅在字幕启用时可用。
enum class Mode { Off, Subtitles, Diagnostics };
inline std::atomic<Mode> mode{Mode::Off};
inline bool enabled() { return mode.load(std::memory_order_relaxed) != Mode::Off; }
inline bool diagnostics() { return mode.load(std::memory_order_relaxed) == Mode::Diagnostics; }
inline constexpr Mode allowedMode(Mode requested) {
#ifdef RADIO_PUBLIC_BUILD
    return requested == Mode::Diagnostics ? Mode::Subtitles : requested;
#else
    return requested;
#endif
}
inline Mode select(bool subtitles, bool police, bool capture) {
    if (!subtitles || !police) return Mode::Off;
    return allowedMode(capture ? Mode::Diagnostics : Mode::Subtitles);
}

void configure(HMODULE module, Mode next);

}
