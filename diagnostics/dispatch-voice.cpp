#include "dispatch-voice.h"
#include "dispatch-case.h"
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
using BuildReport = Address (WINAPI*)(void*, Address, Address, Address);
using Advance = Address (WINAPI*)(void*);
BuildReport originalBuild{};
Advance originalAdvance{};
Address gameBase{};
std::atomic<unsigned> readFailures{};

Address WINAPI buildReport(void* report, Address text, Address args, Address kind) {
    const auto previous = dispatch_case::current;
    dispatch_case::Context context{};
    if (police_runtime::diagnostics() &&
        !dispatch_case::readContext(gameBase, reinterpret_cast<Address>(report), context)) {
        ++readFailures;
        context = {};
    }
    dispatch_case::current = context;
    const auto result = originalBuild(report, text, args, kind);
    dispatch_case::current = previous;
    return result;
}

void logRoute(Address task, std::uint64_t line, ULONGLONG now, const void* controller, const void* command) {
    const auto& ctx = dispatch_case::current;
    const bool linked = controller && ctx.controller == reinterpret_cast<Address>(controller);
    dispatch_case::Params params{};
    const bool valid = dispatch_case::readParams(reinterpret_cast<Address>(command), params);
    if (!valid) ++readFailures;
    const auto& p = params.values;
    char msg[340]{};
    std::snprintf(msg, sizeof(msg),
        "[PoliceRoute] tick=%llu line=%llu bound=%llu task=%016llX linked=%d incident=%d "
        "category=%u selector=%u paramCount=%d params=%08X,%08X,%08X,%08X",
        now, line, now, police_runtime::traceToken(task), int(linked), linked ? ctx.incident : dispatch_case::UNKNOWN,
        linked ? ctx.category : UINT_MAX, linked ? ctx.selector : UINT_MAX,
        valid ? static_cast<int>(params.count) : -1, p[0], p[1], p[2], p[3]);
    logLine(msg);
}


constexpr ULONGLONG TIMEOUT_MS = 45000;
struct Sample {
    Address instance{}, owner{}, extra{};
    unsigned state{}, result{}, clockValue{}, flags{};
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
        s.flags = *reinterpret_cast<const BYTE*>(s.instance + 0x2ac);
        if (s.state == 5) s.clockValue = *reinterpret_cast<const unsigned*>(s.instance + 0x248);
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

// 外层任务在状态 3 后可能不再回调。这里单独记录游戏切到 5 的时间，不能据此断言可听。
Address WINAPI advanceVoice(void* instance) {
    const auto value = originalAdvance(instance);
    if (!instance || !active.load(std::memory_order_relaxed) || !police_runtime::diagnostics()) return value;
    const auto now = GetTickCount64();
    const std::unique_lock lock(gate, std::try_to_lock);
    if (!lock) { ++lost; return value; }
    for (auto& w : watches) {
        if (!w.task || w.sample.instance != reinterpret_cast<Address>(instance)) continue;
        Sample next{};
        if (!snapshot(w.task, next)) { ++readFailures; break; }
        if (next.instance == w.sample.instance && next.state == 5 && w.sample.state != 5) {
            w.sample = next;
            emit(w, "transition5", now);
        }
        break;
    }
    return value;
}

template<class Fn, size_t N>
bool attach(Address entry, const BYTE (&signature)[N], Fn callback, Fn& trampoline) {
    auto* target = reinterpret_cast<void*>(entry);
    BYTE bytes[N]{};
    if (!ReadProcessMemory(GetCurrentProcess(), target, bytes, N, nullptr) ||
        !std::equal(std::begin(signature), std::end(signature), bytes)) {
        logLine("[PoliceVoice] Optional observer signature mismatch.");
        return false;
    }
    auto status = MH_CreateHook(target, reinterpret_cast<void*>(callback), reinterpret_cast<void**>(&trampoline));
    if (status == MH_OK) status = MH_EnableHook(target);
    if (status == MH_OK) return true;
    logLine(MH_StatusToString(status));
    return false;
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
        "state=%u result=%u reason=%u owner=%016llX extra=%016llX flags=%02X clockValue=%u",
        event.tick, w.line, w.bound, traceToken(w.task), event.phase, w.outer, traceToken(s.instance),
        s.state, s.result, event.reason, traceToken(s.owner), traceToken(s.extra), s.flags, s.clockValue);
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
    gameBase = game;
    constexpr BYTE buildSig[]{0x41,0x57,0x41,0x56,0x56,0x57,0x53,0x48,0x81,0xec,0x10,0x02,0,0};
    constexpr BYTE advanceSig[]{0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x58};
    const bool cases = attach(game + 0x1a205c0, buildSig, buildReport, originalBuild);
    const bool transitions = attach(game + 0x2a935e0, advanceSig, advanceVoice, originalAdvance);
    logLine(cases ? "[PoliceRoute] Report observer ready." : "[PoliceRoute] Report observer unavailable.");
    logLine(transitions ? "[PoliceVoice] Stage 5 observer ready." : "[PoliceVoice] Stage 5 observer unavailable.");
    ready = true;
    logLine("[PoliceVoice] Instance observer ready.");
}

void bind(void* task, std::uint64_t line, ULONGLONG now, const void* controller, const void* command) {
    if (!ready || !task || !police_runtime::diagnostics()) return;
    const auto key = reinterpret_cast<Address>(task);
    if (line && command) logRoute(key, line, now, controller, command);
    const std::lock_guard lock(gate);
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
    if (const auto failed = readFailures.exchange(0)) {
        char msg[100]{};
        std::snprintf(msg, sizeof(msg), "[PoliceRoute] tick=%llu readFailures=%u", now, failed);
        logLine(msg);
    }
    if (const auto dropped = lost.exchange(0)) {
        char msg[96]{};
        std::snprintf(msg, sizeof(msg), "[PoliceVoice] tick=%llu drops=%u", now, dropped);
        logLine(msg);
    }
}
}
#endif
