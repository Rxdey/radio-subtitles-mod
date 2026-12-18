#include "police-audio.h"
#ifndef RADIO_PUBLIC_BUILD
#include "police-runtime.h"
#include "police-trace.h"
#include "vicehook-api.h"

#include <atomic>
#include <cstdio>
#include <mutex>

namespace police_audio {
namespace {
using Dequeue = HRESULT(WINAPI*)(void*, Result*);
std::atomic<Dequeue> original{};
std::atomic<bool> installed{};
std::atomic<ULONGLONG> mixUntil{}, candidateUntil{}, pendingUntil{};
std::atomic<unsigned> drops{}, faults{};
std::mutex gate;
std::array<Window, 4> windows{};
std::array<Observation, 48> pool{};
struct Index { unsigned first; Observation* record; };
std::array<Index, 1024> signatures{};
unsigned scans{};

Index& bucket(unsigned first) { return signatures[(first * 2654435761u) >> 22]; }

bool copyResult(Result& dest, const Result* source) {
    __try {
        std::memcpy(&dest, source, sizeof(dest));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++faults;
        return false;
    }
}

Signature safeMeasure(const Result& result, bool planar = false) {
    __try {
        return measure(result, planar);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++faults;
        return {};
    }
}

void recordResult(void* connection, const Result& result, ULONGLONG now) {
    const std::unique_lock lock(gate, std::try_to_lock);
    if (!lock) { ++drops; return; }
    for (auto& entry : pool) {
        if (!entry.accepts(reinterpret_cast<std::uintptr_t>(connection), result.id) ||
            now - entry.queued >= OBSERVATION_MS) continue;
        entry.decoded = now;
        entry.output = reinterpret_cast<std::uintptr_t>(result.output);
        entry.frames = result.frames;
        entry.bytes = result.bytes;
        entry.error = result.error;
        entry.signal = safeMeasure(result);
        entry.scans = scans;
        if (result.frames && result.bytes == result.frames * 2 * sizeof(float))
            entry.planar = safeMeasure(result, true);
        for (const auto& signature : {entry.signal, entry.planar}) {
            if (!signature.hash) continue;
            auto& index = bucket(signature.first);
            if (index.record && index.record != &entry) ++drops;
            index = {signature.first, &entry};
            mixUntil = now + OBSERVATION_MS;
        }
        break;
    }
}

HRESULT WINAPI dequeue(void* connection, Result* output) {
    const auto status = original.load(std::memory_order_acquire)(connection, output);
    if (status != S_OK || !output || !police_runtime::diagnostics()) return status;
    const auto now = GetTickCount64();
    if (now >= pendingUntil.load(std::memory_order_relaxed)) return status;
    Result result{};
    if (copyResult(result, output) && result.id.kind == 3)
        recordResult(connection, result, now);
    return status;
}

// 混音槽可能被复用。要求同一短窗口内连续 16 个浮点样本完全相同，不单凭地址判定。
void scan(std::uintptr_t wave, unsigned sound, unsigned slot, const float* pcm, ULONGLONG now) {
    __try {
        for (unsigned i = 0; i + SIGNATURE_SIZE <= 256; ++i) {
            const auto first = std::bit_cast<unsigned>(pcm[i]);
            auto& index = bucket(first);
            if (!index.record || index.first != first) continue;
            auto& entry = *index.record;
            if (entry.mixed || now < entry.decoded || now - entry.queued >= OBSERVATION_MS) continue;
            const auto hash = fingerprint(pcm + i, 1);
            if (!hash || (hash != entry.signal.hash && hash != entry.planar.hash)) continue;
            entry.matchedStride = hash == entry.planar.hash || entry.bytes == entry.frames * sizeof(float) ? 1 : 2;
            entry.mixed = now;
            entry.wave = wave;
            entry.sound = sound;
            entry.slot = slot;
            entry.scans = scans - entry.scans;
            index = {};
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++faults;
    }
}

void report(const Observation& e) {
    char msg[560]{};
    std::snprintf(msg, sizeof(msg),
        "[PoliceAudio] source=%s officer=%llu nearbyLine=%llu queued=%llu decoded=%llu slotMatch=%llu "
        "decoder=%u packetSeq=%u context=%016llX hash=%016llX buffer=%016llX hr=%08lX "
        "frames=%u bytes=%u peak=%.6f signature=%d scans=%u wave=%016llX sound=%u slot=%u nearbySeq=%llu ageMs=%u windows=%u connection=%016llX stride=%u",
        e.officer ? "officer" : "candidate", e.officer, e.line, e.queued, e.decoded, e.mixed,
        e.id.stream, e.id.sequence, police_runtime::traceToken(e.id.context), e.packet,
        police_runtime::traceToken(e.output), static_cast<unsigned long>(e.error), e.frames, e.bytes,
        std::max(e.signal.peak, e.planar.peak), int(e.signal.hash || e.planar.hash), e.scans, police_runtime::traceToken(e.wave), e.sound, e.slot,
        e.nearbySeq, e.ageMs, e.overlaps, police_runtime::traceToken(e.connection), e.matchedStride);
    logLine(msg);
}

bool attach(std::uintptr_t game) {
    // 只使用已核对版本的游戏导入桩，不依赖启动器模块名或内部地址。
    constexpr std::array<BYTE, 6> expected{0xff, 0x25, 0x22, 0x40, 0x85, 0};
    std::array<BYTE, 6> actual{};
    auto* slot = reinterpret_cast<void* volatile*>(game + 0x06794148);
    auto* address = const_cast<void**>(slot);
    void* target{};
    MEMORY_BASIC_INFORMATION info{};
    if (!game || getGameVersion() != 1794606036 ||
        !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(game + 0x05f40120),
                           actual.data(), actual.size(), nullptr) || actual != expected ||
        !ReadProcessMemory(GetCurrentProcess(), address, &target, sizeof(target), nullptr) ||
        !target || !VirtualQuery(target, &info, sizeof(info)) || info.State != MEM_COMMIT ||
        (info.Protect & PAGE_GUARD) ||
        !(info.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
        return false;
    DWORD old{}, unused{};
    if (!VirtualProtect(address, sizeof(target), PAGE_READWRITE, &old)) return false;
    original.store(reinterpret_cast<Dequeue>(target), std::memory_order_release);
    const auto previous = InterlockedCompareExchangePointer(slot, reinterpret_cast<void*>(dequeue), target);
    if (!VirtualProtect(address, sizeof(target), old, &unused))
        logLine("[PoliceAudio] Failed to restore import protection.");
    return previous == target;
}
}

void install(std::uintptr_t game) {
    static const bool ready = attach(game);
    installed = ready;
    logLine(ready ? "[PoliceAudio] XApu result diagnostics ready." :
                    "[PoliceAudio] XApu result diagnostics unavailable. Subtitles unchanged.");
}

void reset() {
    const std::lock_guard lock(gate);
    signatures.fill({});
    pool.fill({});
    windows.fill({});
    pendingUntil = candidateUntil = mixUntil = 0;
}

void beginDispatch(std::uint64_t line, ULONGLONG now, std::uint64_t sequence) {
    if (!installed || !line || !police_runtime::diagnostics()) return;
    const std::unique_lock lock(gate, std::try_to_lock);
    if (!lock) { ++drops; return; }
    auto& oldest = *std::min_element(windows.begin(), windows.end(),
        [](const Window& a, const Window& b) { return a.start < b.start; });
    if (oldest.live(now)) ++drops;
    oldest = {line, now, sequence};
    candidateUntil = std::max(candidateUntil.load(), now + WINDOW_MS);
}

void queued(void* connection, const CommandId& id, std::uint64_t packet, std::uint64_t officer, ULONGLONG now) {
    if (!installed || (!officer && now >= candidateUntil) || !police_runtime::diagnostics()) return;
    const std::unique_lock lock(gate, std::try_to_lock);
    if (!lock) { ++drops; return; }
    const auto handle = reinterpret_cast<std::uintptr_t>(connection);
    Window* selected = nullptr;
    unsigned overlaps = 0;
    if (!officer) {
        // 重叠调度不能互相覆盖。一次解码只入池一次，并显式记录歧义。
        for (auto& window : windows) {
            if (!window.live(now)) continue;
            ++overlaps;
            if (!selected && window.reserve(handle, id.stream, now)) selected = &window;
        }
        if (!selected) return;
    }
    for (auto& entry : pool) {
        if (entry.connection) continue;
        pendingUntil = now + OBSERVATION_MS;
        entry = {handle, id, officer, selected ? selected->line : 0, packet, now};
        if (selected) {
            entry.nearbySeq = selected->sequence;
            entry.ageMs = static_cast<unsigned>(now - selected->start);
            entry.overlaps = overlaps;
        }
        return;
    }
    ++drops;
}

bool observingMix(ULONGLONG now) {
    return police_runtime::diagnostics() && now < mixUntil.load(std::memory_order_relaxed);
}

void observeFrame(std::uintptr_t wave, unsigned sound, unsigned slot, const float* pcm, ULONGLONG now) {
    const std::unique_lock lock(gate, std::try_to_lock);
    if (!lock) { ++drops; return; }
    ++scans;
    scan(wave, sound, slot, pcm, now);
}

void flush(ULONGLONG now) {
    // 只在诊断控制线程写日志。收集期间不阻塞音频线程。
    std::array<Observation, 48> done{};
    unsigned count = 0;
    {
        const std::lock_guard lock(gate);
        for (auto& entry : pool) {
            if (!entry.connection || now < entry.queued + OBSERVATION_MS) continue;
            for (const auto& signature : {entry.signal, entry.planar}) {
                auto& index = bucket(signature.first);
                if (index.record == &entry) index = {};
            }
            if (entry.decoded && !entry.mixed) entry.scans = scans - entry.scans;
            done[count++] = entry;
            entry = {};
        }
    }
    for (unsigned i = 0; i < count; ++i) report(done[i]);
    static ULONGLONG next{};
    if (now < next) return;
    next = now + 30000;
    const auto missed = drops.exchange(0), failed = faults.exchange(0);
    if (missed || failed) {
        char msg[128]{};
        std::snprintf(msg, sizeof(msg), "[PoliceAudio] tick=%llu drops=%u faults=%u", now, missed, failed);
        logLine(msg);
    }
}
}
#endif
