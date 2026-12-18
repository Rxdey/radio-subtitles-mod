#pragma once

#include <Windows.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace radio_subtitles {

inline constexpr std::uintptr_t XAPU_ENQUEUE_IMPORT = 0x06794158;
inline constexpr char POLICE_EVENT_EXPORT[] = "readPoliceRadioEventsV2";

struct PoliceRadioEvent {
    std::uint64_t sequence;
    ULONGLONG startedAt;
    std::uint32_t durationMs;
    const char* name;  // 指向游戏进程内持续加载的诊断模块。
    std::uint64_t bank = 0;
    std::uint32_t stream = 0;
};

using ReadPoliceEvents = unsigned (WINAPI*)(std::uint64_t afterSequence, PoliceRadioEvent* output, unsigned capacity);

inline constexpr char POLICE_WANTED_EXPORT[] = "reportPoliceRadioWanted";
using ReportPoliceWanted = void (WINAPI*)(ULONGLONG now, BOOL wanted);

inline constexpr char POLICE_DISPATCH_EVENT_EXPORT[] = "readPoliceDispatchEventsV2";
inline constexpr std::size_t POLICE_DISPATCH_TEXT_BYTES = 1024;

struct PoliceDispatchEvent {
    std::uint64_t sequence;
    ULONGLONG startedAt;
    std::uint32_t durationMs;
    std::array<char, POLICE_DISPATCH_TEXT_BYTES> text;
    bool playerDispatch = false;
};

using ReadPoliceDispatchEvents = unsigned (WINAPI*)(
    std::uint64_t afterSequence, PoliceDispatchEvent* output, unsigned capacity);

}
