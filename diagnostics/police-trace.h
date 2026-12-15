#pragma once

#include "dispatch-playback.h"

#include <array>
#include <cstdio>

namespace police_runtime {

// 同一进程中的相同值产生相同标记，零代表未提供。标记相等只用于排查，不能证明同一任务。
inline std::uint64_t traceToken(std::uint64_t value) {
    if (!value) return 0;
    static const char marker = 0;
    value ^= reinterpret_cast<std::uintptr_t>(&marker);
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
    return value ^ (value >> 31);
}

struct DispatchTrace {
    std::uint64_t line;
    std::uint64_t hash;
    std::uint64_t formattedAt;
    std::uint64_t boundAt;
    std::uint64_t controller;
    std::uint64_t command;
    DispatchSelection selection;
    bool alternate;
    bool ambiguous;
};

inline std::array<char, 512> formatDispatchTrace(const DispatchTrace& trace, std::uint64_t sequence,
        std::uint64_t tick, unsigned duration, std::uint64_t task) {
    std::array<char, 512> message{};
    const auto& selection = trace.selection;
    const int written = std::snprintf(message.data(), message.size(),
        "[PoliceDispatchPlayback] seq=%llu tick=%llu duration=%u line=%llu textHash=0x%016llX "
        "formatted=%llu bound=%llu selection=%s rule=0x%08X variant=%d route=%s "
        "task=%016llX controller=%016llX command=%016llX durationKind=estimate",
        sequence, tick, duration, trace.line, trace.hash, trace.formattedAt, trace.boundAt,
        trace.ambiguous ? "ambiguous" : selection.known ? "observed" : "unknown",
        selection.rule, selection.variant, trace.alternate ? "alternate" : "normal",
        traceToken(task), traceToken(trace.controller), traceToken(trace.command));
    if (written < 0 || static_cast<std::size_t>(written) >= message.size()) {
        std::snprintf(message.data(), message.size(), "[PoliceDispatchPlayback] Trace formatting failed seq=%llu", sequence);
    }
    return message;
}

}
