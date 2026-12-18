#include "dispatch-voice.h"
#ifndef RADIO_PUBLIC_BUILD
#include "police-runtime.h"
#include "police-trace.h"
#include "vicehook-api.h"
#include <MinHook.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <mutex>

namespace dispatch_voice {
namespace {
using Address = std::uintptr_t;
using End = Address (WINAPI*)(void*, unsigned);
End original{};
constexpr ULONGLONG TIMEOUT_MS = 45000;
struct Sample {
    Address instance{}, owner{}, extra{};
    unsigned state{}, result{};
    bool operator==(const Sample&) const = default;
};
struct Watch {
    Address task{};
    std::uint64_t line{}, bound{};
    Sample sample{};
    unsigned outer{UINT_MAX};
};
struct Event {
    Watch watch;
    const char* phase;
    ULONGLONG tick;
    unsigned reason;
};
std::mutex gate;
std::array<Watch, 32> watches{};
std::array<Event, 128> events{};
size_t count{};
std::atomic<unsigned> lost{};
std::atomic<bool> ready{}, active{};

// 只在游戏自己的更新/结束调用期间读取。后台线程只处理副本。
bool snapshot(Address task, Sample& s) {
    __try {
        s.instance = *reinterpret_cast<const Address*>(task + 0x260);
        if (!s.instance) return true;
        s.state = *reinterpret_cast<const unsigned*>(s.instance + 0x214);
        if (s.state > 6) return false;
        if (s.state == 6) s.result = *reinterpret_cast<const unsigned*>(s.instance + 0x218);
        s.owner = *reinterpret_cast<const Address*>(s.instance + 0x1c8);
        s.extra = *reinterpret_cast<const Address*>(s.instance + 0x1d0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void emit(const Watch& w, const char* phase, ULONGLONG now, unsigned reason = 0) {
    if (count < events.size()) events[count++] = {w, phase, now, reason};
    else ++lost;
}

Watch ending(Address instance, unsigned reason) {
    const std::unique_lock lock(gate, std::try_to_lock);
    if (!lock) { ++lost; return {}; }
    for (auto& w : watches) {
        if (!w.task || w.sample.instance != instance) continue;
        Sample last{};
        const auto now = GetTickCount64();
        // 结束入口参数是拟写入的结果，不能把它冒充为已读取的最终字段。
        if (!snapshot(w.task, last) || last.instance != instance) { emit(w, "detached", now); w = {}; return {}; }
        else {
            w.sample = last;
            emit(w, last.state == 6 ? "finished" : "ending", now, reason);
        }
        const auto saved = w;
        w = {};
        return last.state != 6 ? saved : Watch{};
    }
    return {};
}

Address WINAPI endVoice(void* instance, unsigned reason) {
    Watch saved{};
    if (instance && active.load(std::memory_order_relaxed) && police_runtime::diagnostics())
        saved = ending(reinterpret_cast<Address>(instance), reason);
    const auto value = original(instance, reason);
    if (saved.task && police_runtime::diagnostics()) {
        Sample finalState{};
        const bool confirmed = snapshot(saved.task, finalState) && finalState.instance == saved.sample.instance &&
            finalState.state == 6 && finalState.result == reason;
        if (confirmed) saved.sample = finalState;
        const std::unique_lock lock(gate, std::try_to_lock);
        if (lock) emit(saved, confirmed ? "finished" : "unconfirmed", GetTickCount64(), reason);
        else ++lost;
    }
    return value;
}

void report(const Event& event) {
    const auto& w = event.watch;
    const auto& s = w.sample;
    using police_runtime::traceToken;
    char msg[420]{};
    std::snprintf(msg, sizeof(msg),
        "[PoliceVoice] tick=%llu line=%llu bound=%llu task=%016llX phase=%s outer=%u instance=%016llX "
        "state=%u result=%u reason=%u owner=%016llX extra=%016llX",
        event.tick, w.line, w.bound, traceToken(w.task), event.phase, w.outer, traceToken(s.instance),
        s.state, s.result, event.reason, traceToken(s.owner), traceToken(s.extra));
    logLine(msg);
}
}

void install(Address game) {
    if (ready || !game || getGameVersion() != 1794606036) return;
    constexpr std::array<BYTE, 12> expected{0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xec,0x28,0x48,0x89,0xce};
    auto* entry = reinterpret_cast<void*>(game + 0x9a11b0);
    std::array<BYTE, 12> bytes{};
    if (!ReadProcessMemory(GetCurrentProcess(), entry, bytes.data(), bytes.size(), nullptr) || bytes != expected) {
        logLine("[PoliceVoice] Unsupported end function. Skipping instance diagnostics.");
        return;
    }
    auto status = MH_Initialize();
    if (status == MH_OK || status == MH_ERROR_ALREADY_INITIALIZED)
        status = MH_CreateHook(entry, reinterpret_cast<void*>(endVoice), reinterpret_cast<void**>(&original));
    if (status == MH_OK) status = MH_EnableHook(entry);
    if (status != MH_OK) {
        logLine("[PoliceVoice] End observer unavailable.");
        logLine(MH_StatusToString(status));
        return;
    }
    ready = true;
    logLine("[PoliceVoice] Instance observer ready.");
}

void bind(void* task, std::uint64_t line, ULONGLONG now) {
    if (!ready || !task || !police_runtime::diagnostics()) return;
    const std::lock_guard lock(gate);
    const auto key = reinterpret_cast<Address>(task);
    Watch* freeSlot = nullptr;
    for (auto& w : watches) {
        if (w.task == key) { emit(w, "reused", now); w = {}; }
        if (!w.task && !freeSlot) freeSlot = &w;
    }
    if (!line) return;
    if (!freeSlot) { ++lost; return; }
    *freeSlot = {key, line, now};
    active = true;
}

void update(void* task, unsigned outer) {
    if (!task || !active.load(std::memory_order_relaxed) || !police_runtime::diagnostics()) return;
    const std::unique_lock lock(gate, std::try_to_lock);
    if (!lock) { ++lost; return; }
    for (auto& w : watches) {
        if (w.task != reinterpret_cast<Address>(task)) continue;
        Sample next{};
        const auto now = GetTickCount64();
        if (!snapshot(w.task, next)) { emit(w, "invalid", now); w = {}; return; }
        if (w.outer == outer && w.sample == next) return;
        w.sample = next;
        w.outer = outer;
        const bool done = next.state == 6;
        emit(w, done ? "finished" : "update", now);
        if (done || outer == 2) w = {};
        return;
    }
}

void reset() {
    const std::lock_guard lock(gate);
    active = false;
    watches.fill({});
    lost = 0;
    count = 0;
}

void flush(ULONGLONG now) {
    std::array<Event, 128> copy;
    size_t size;
    {
        const std::lock_guard lock(gate);
        bool pending = false;
        for (auto& w : watches) {
            if (!w.task) continue;
            if (now >= w.bound + TIMEOUT_MS) { emit(w, "timeout", now); w = {}; }
            else pending = true;
        }
        active = pending;
        size = count;
        std::copy_n(events.begin(), size, copy.begin());
        count = 0;
    }
    for (size_t i = 0; i < size; ++i) report(copy[i]);
    if (const auto dropped = lost.exchange(0)) {
        char msg[96]{};
        std::snprintf(msg, sizeof(msg), "[PoliceVoice] tick=%llu drops=%u", now, dropped);
        logLine(msg);
    }
}
}
#endif
