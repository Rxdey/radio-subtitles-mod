#include "dispatch-playback.h"
#include "police-trace.h"
#include "police-audio.h"
#include "dispatch-voice.h"
#include "dispatch-case.h"

#include "police-radio-events.h"
#include "police-runtime.h"
#include "vicehook-api.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <intrin.h>
#include <mutex>
#include <string_view>

namespace {

using radio_subtitles::PoliceDispatchEvent;
using radio_subtitles::POLICE_DISPATCH_TEXT_BYTES;

constexpr std::uintptr_t HASH_TEXT_RVA = 0x04DB9200;
constexpr std::uintptr_t INITIALIZE_RETURN_RVA = 0x01A207AC;
constexpr std::size_t COMMAND_SOUND_HASH = 0x70;
constexpr std::uint32_t SCANNER_SPEECH_SOUND = 0x9D8B0A7C;
constexpr std::size_t COMMAND_TEXT_HASH = 0x138;
constexpr unsigned VOICE_STARTED = 1;
constexpr ULONGLONG LINE_CACHE_MS = 20000;
constexpr std::size_t LINE_SLOTS = 32;
constexpr std::size_t EVENT_SLOTS = 32;
constexpr std::array<std::uint8_t, 16> HASH_TEXT_BYTES{
    0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
    0x48, 0x83, 0xEC, 0x78
};

using HashText = std::uint64_t (WINAPI*)(const char*, std::size_t);
using InitVoice = void (WINAPI*)(void*, void*, const void*);
using UpdateVoice = unsigned (WINAPI*)(void*);
using Text = std::array<char, POLICE_DISPATCH_TEXT_BYTES>;

struct VoiceHooks {
    std::atomic<InitVoice> init{nullptr};
    std::atomic<UpdateVoice> update{nullptr};
};

struct Line {
    std::uint64_t hash = 0;
    ULONGLONG recordedAt = 0;
    Text text{};
    DispatchSelection selection{};
    std::uint64_t id = 0;
};

struct Voice {
    void* address = nullptr;
    Line line{};
    std::uint64_t controller = 0;
    std::uint64_t command = 0;
    ULONGLONG boundAt = 0;
    bool alternate = false;
    bool ambiguous = false;
    unsigned observedUpdates = 0;
    unsigned lastState = 0;
    bool playerDispatch = false;
};

std::uintptr_t imageBase = 0;
std::atomic<HashText> hashText{nullptr};
VoiceHooks normalVoice;
VoiceHooks alternateVoice;
std::mutex mutex;
std::array<Line, LINE_SLOTS> lines{};
std::array<Voice, LINE_SLOTS> voices{};
std::array<PoliceDispatchEvent, EVENT_SLOTS> events{};
std::uint64_t lineSequence = 0;
std::uint64_t eventSequence = 0;
std::atomic<bool> pendingVoices{false};

template<typename T>
bool readValue(const void* address, T& value) {
    SIZE_T copied = 0;
    return ReadProcessMemory(GetCurrentProcess(), address, &value, sizeof(value), &copied) &&
        copied == sizeof(value);
}

// 只记录观察到的生命周期，不将超时推断为用户实际听到了播报。
struct Unstarted {
    std::uint64_t line{};
    ULONGLONG bound{};
    unsigned updates{};
    unsigned state{};
};

void logUnstarted(const Unstarted& item, const char* reason, ULONGLONG now) {
    if (!item.line || !police_runtime::diagnostics()) return;
    char message[180]{};
    std::snprintf(message, sizeof(message),
        "[PoliceUnstarted] tick=%llu line=%llu bound=%llu result=%s updates=%u lastState=%u",
        now, item.line, item.bound, reason, item.updates, item.state);
    logLine(message);
}

Unstarted retire(Voice& voice) {
    voice.address = nullptr;
    return {voice.line.id, voice.boundAt, voice.observedUpdates, voice.lastState};
}

void bindVoice(void* voice, void* controller, const void* command, std::uintptr_t caller, bool alternate) {
    if (!police_runtime::enabled() || caller != imageBase + INITIALIZE_RETURN_RVA || !command) {
        return;
    }

    const auto* bytes = static_cast<const std::uint8_t*>(command);
    std::uint32_t sound = 0;
    std::uint64_t hash = 0;
    const bool hasSound = readValue(bytes + COMMAND_SOUND_HASH, sound);
    const bool isScanner = hasSound && sound == SCANNER_SPEECH_SOUND;
    const bool hasText = !isScanner || readValue(bytes + COMMAND_TEXT_HASH, hash);
    if (!hasSound || !hasText) {
        logLine("[PoliceDispatchPlayback] Could not read the scanner sound and text IDs.");
    }

    dispatch_case::Params params{};
    if (isScanner && hasText && !dispatch_case::readParams(reinterpret_cast<std::uintptr_t>(command), params)) {
        logLine("[PoliceDispatchPlayback] Cannot read parameters, using ambient channel.");
        params = {};
    }
    Unstarted replaced{}, expired{};
    std::unique_lock lock(mutex);
    const auto now = GetTickCount64();
    for (auto& record : voices) {
        if (voice && record.address == voice) {
            replaced = retire(record);
        }
    }
    // 正文可能在其他通道复用，广播音效 ID 用于确认这是警用调度语音。
    if (!isScanner || !hasText) {
        lock.unlock();
        logUnstarted(replaced, "reused", now);
        return;
    }
    const char* result = "no-text-match";
    std::uint64_t lineId = 0;
    for (std::uint64_t index = 0; index < std::min<std::uint64_t>(lineSequence, lines.size()); ++index) {
        const auto& line = lines[(lineSequence - index - 1) % LINE_SLOTS];
        if (line.hash != hash || now - line.recordedAt >= LINE_CACHE_MS) {
            continue;
        }

        // 只绑定由调度器实际创建、且正文 ID 能对上的音频任务。
        const auto slot = std::find_if(voices.begin(), voices.end(), [&](const Voice& item) {
            return !item.address || now - item.line.recordedAt >= LINE_CACHE_MS;
        });
        lineId = line.id;
        result = "slots-full";
        if (slot != voices.end()) {
            if (slot->address) expired = retire(*slot);
            result = "bound";
            *slot = {voice, line, reinterpret_cast<std::uintptr_t>(controller),
                     reinterpret_cast<std::uintptr_t>(command), now, alternate};
            slot->playerDispatch = dispatch_case::isPlayerDispatch(params);
            // 同一正文可能在缓存期内由多次构造产生。保留播放逻辑，诊断时标出歧义。
            if (police_runtime::diagnostics()) {
                slot->ambiguous = std::any_of(lines.begin(), lines.end(), [&](const Line& other) {
                    return other.id && other.id != line.id && other.hash == hash &&
                        now - other.recordedAt < LINE_CACHE_MS;
                });
            }
            pendingVoices.store(true, std::memory_order_release);
        }
        break;
    }
    lock.unlock();
    logUnstarted(replaced, "reused", now);
    logUnstarted(expired, "expired", now);
    // 已创建但没有启动的任务也保留记录，和字幕层的过滤分开统计。
    if (police_runtime::diagnostics()) {
#ifndef RADIO_PUBLIC_BUILD
        if (!alternate && std::string_view(result) == "bound") dispatch_voice::bind(voice, lineId, now, controller, command);
#endif
        char message[240]{};
        std::snprintf(message, sizeof(message),
            "[PoliceTask] tick=%llu line=%llu textHash=0x%016llX task=%016llX result=%s",
            now, lineId, hash, police_runtime::traceToken(reinterpret_cast<std::uintptr_t>(voice)), result);
        logLine(message);
    }
}

std::uint32_t estimateDispatchDuration(std::string_view text) {
    std::uint32_t words = 0;
    std::uint32_t pauses = 0;
    bool atWordStart = true;
    for (const char character : text) {
        const bool space = character == ' ' || character == '\t' || character == '\n';
        if (!space && atWordStart) {
            ++words;
        }
        if (character == ',' || character == ';' || character == '.' || character == '?' || character == '!') {
            ++pauses;
        }
        atWordStart = space;
    }
    // 语速和标点停顿均为估算，额外预留听清与阅读的时间。
    return std::clamp(1100u + words * 390u + pauses * 140u, 2000u, 11500u);
}

void finishUpdate(void* voice, unsigned state) {
    if (!voice || !police_runtime::enabled() || !pendingVoices.load(std::memory_order_acquire)) return;
    if (state != VOICE_STARTED) {
        // 非启动状态只做尽力采集，音频线程不等待诊断锁。
        if (!police_runtime::diagnostics()) return;
        const std::unique_lock lock(mutex, std::try_to_lock);
        if (!lock.owns_lock()) return;
        for (auto& record : voices) {
            if (record.address != voice) continue;
            ++record.observedUpdates;
            record.lastState = state;
            break;
        }
        return;
    }

    PoliceDispatchEvent shown{};
    Unstarted expired{};
    police_runtime::DispatchTrace trace{};
    {
        const std::lock_guard lock(mutex);
        const auto now = GetTickCount64();
        for (auto& record : voices) {
            if (record.address != voice) {
                if (!police_runtime::diagnostics() && record.address && now - record.line.recordedAt >= LINE_CACHE_MS)
                    record.address = nullptr;
                continue;
            }
            if (now - record.line.recordedAt >= LINE_CACHE_MS) {
                expired = retire(record);
                continue;
            }

            shown.sequence = ++eventSequence;
            shown.startedAt = now;
            shown.text = record.line.text;
            shown.playerDispatch = record.playerDispatch;
            if (police_runtime::diagnostics()) {
                const auto& line = record.line;
                trace = {line.id, line.hash, line.recordedAt, record.boundAt, record.controller, record.command,
                         line.selection, record.alternate, record.ambiguous};
            }
            shown.durationMs = estimateDispatchDuration(shown.text.data());
            events[(shown.sequence - 1) % EVENT_SLOTS] = shown;
            record.address = nullptr;
        }
        pendingVoices.store(
            std::any_of(voices.begin(), voices.end(), [](const Voice& item) { return item.address != nullptr; }),
            std::memory_order_relaxed);
    }

    logUnstarted(expired, "expired", GetTickCount64());
    if (shown.sequence && police_runtime::diagnostics()) {
#ifndef RADIO_PUBLIC_BUILD
        police_audio::beginDispatch(trace.line, shown.startedAt, shown.sequence);
#endif
        char message[POLICE_DISPATCH_TEXT_BYTES + 90]{};
        std::snprintf(message, sizeof(message), "[PoliceDispatchPlayback] Started: %s", shown.text.data());
        logLine(message);
        const auto event = police_runtime::formatDispatchTrace(trace, shown.sequence, shown.startedAt,
            shown.durationMs, reinterpret_cast<std::uintptr_t>(voice));
        logLine(event.data());
    }
}

void WINAPI initializeNormalVoice(void* voice, void* controller, const void* command) {
    const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
#ifndef RADIO_PUBLIC_BUILD
    // 相同地址复用于其他语音时，先清除上一条调度的跟踪。
    dispatch_voice::bind(voice, 0, GetTickCount64());
#endif
    normalVoice.init.load(std::memory_order_acquire)(voice, controller, command);
    bindVoice(voice, controller, command, caller, false);
}

void WINAPI initializeAlternateVoice(void* voice, void* controller, const void* command) {
    const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    alternateVoice.init.load(std::memory_order_acquire)(voice, controller, command);
    bindVoice(voice, controller, command, caller, true);
}

unsigned WINAPI updateNormalVoice(void* voice) {
    const unsigned state = normalVoice.update.load(std::memory_order_acquire)(voice);
#ifndef RADIO_PUBLIC_BUILD
    dispatch_voice::update(voice, state);
#endif
    finishUpdate(voice, state);
    return state;
}

unsigned WINAPI updateAlternateVoice(void* voice) {
    const unsigned state = alternateVoice.update.load(std::memory_order_acquire)(voice);
    finishUpdate(voice, state);
    return state;
}

template<typename Fn>
bool replaceSlot(std::uintptr_t slotRva, std::uintptr_t originalRva, Fn callback, std::atomic<Fn>& original) {
    auto* const slot = reinterpret_cast<void* volatile*>(imageBase + slotRva);
    const auto expected = reinterpret_cast<void*>(imageBase + originalRva);
    void* value = nullptr;
    if (!readValue(const_cast<void**>(slot), value) || value != expected) {
        return false;
    }
    DWORD protection = 0;
    if (!VirtualProtect(const_cast<void**>(slot), sizeof(*slot), PAGE_READWRITE, &protection)) {
        return false;
    }

    original.store(reinterpret_cast<Fn>(expected), std::memory_order_release);
    const auto previous = InterlockedCompareExchangePointer(slot, reinterpret_cast<void*>(callback), expected);
    DWORD unused = 0;
    if (!VirtualProtect(const_cast<void**>(slot), sizeof(*slot), protection, &unused)) {
        logLine("[PoliceDispatchPlayback] Could not restore the voice method table protection.");
    }
    return previous == expected;
}

}

void expireDispatchTasks() {
    if (!pendingVoices.load(std::memory_order_acquire)) return;
    std::array<Unstarted, LINE_SLOTS> expired{};
    std::size_t count = 0;
    {
        const std::lock_guard lock(mutex);
        const auto now = GetTickCount64();
        bool pending = false;
        for (auto& item : voices) {
            if (!item.address) continue;
            if (now - item.line.recordedAt >= LINE_CACHE_MS) expired[count++] = retire(item);
            else pending = true;
        }
        pendingVoices.store(pending, std::memory_order_release);
    }
    for (std::size_t i = 0; i < count; ++i) logUnstarted(expired[i], "expired", GetTickCount64());
}

void installDispatchPlayback(std::uintptr_t gameBase) {
    imageBase = gameBase;
    std::array<std::uint8_t, HASH_TEXT_BYTES.size()> signature{};
    if (!readValue(reinterpret_cast<const void*>(imageBase + HASH_TEXT_RVA), signature) ||
        signature != HASH_TEXT_BYTES) {
        logLine("[PoliceDispatchPlayback] Text ID function signature does not match.");
        return;
    }

    const bool normal = replaceSlot(0x0631D348, 0x00127DA0, updateNormalVoice, normalVoice.update) &&
        replaceSlot(0x0631D378, 0x01A61FD0, initializeNormalVoice, normalVoice.init);
    const bool alternate = replaceSlot(0x0631D3E8, 0x02AA4BF0, updateAlternateVoice, alternateVoice.update) &&
        replaceSlot(0x0631D418, 0x02AA50B0, initializeAlternateVoice, alternateVoice.init);
    if (normal || alternate) {
        hashText.store(reinterpret_cast<HashText>(imageBase + HASH_TEXT_RVA), std::memory_order_release);
    }

    char message[160]{};
    std::snprintf(message, sizeof(message), "[PoliceDispatchPlayback] Voice task observers: %s / %s.",
        normal ? "ready" : "unavailable", alternate ? "ready" : "unavailable");
    logLine(message);
}

void rememberDispatchText(const char* text, DispatchSelection selection) {
    const auto hash = hashText.load(std::memory_order_acquire);
    const auto length = std::strlen(text);
    if (!hash || !length || length >= POLICE_DISPATCH_TEXT_BYTES) {
        return;
    }

    const auto key = hash(text, length);
    std::unique_lock lock(mutex);
    auto& record = lines[lineSequence++ % LINE_SLOTS];
    record.hash = key;
    record.selection = selection;
    record.id = lineSequence;
    record.recordedAt = GetTickCount64();
    std::memcpy(record.text.data(), text, length + 1);
    const auto line = record.id;
    const auto tick = record.recordedAt;
    lock.unlock();
    if (police_runtime::diagnostics()) {
        char message[200]{};
        std::snprintf(message, sizeof(message),
            "[PoliceLine] tick=%llu line=%llu textHash=0x%016llX rule=0x%08X variant=%d known=%u",
            tick, line, key, selection.rule, selection.variant, static_cast<unsigned>(selection.known));
        logLine(message);
    }
}

extern "C" __declspec(dllexport) unsigned WINAPI readPoliceDispatchEventsV2(
    std::uint64_t afterSequence, PoliceDispatchEvent* output, unsigned capacity) {
    if (!output || !capacity) {
        return 0;
    }

    const std::lock_guard lock(mutex);
    if (afterSequence >= eventSequence) {
        return 0;
    }
    const auto first = std::max(afterSequence, eventSequence - std::min<std::uint64_t>(eventSequence, EVENT_SLOTS));
    const auto count = static_cast<unsigned>(std::min<std::uint64_t>(eventSequence - first, capacity));
    for (unsigned index = 0; index < count; ++index) {
        output[index] = events[(first + index) % EVENT_SLOTS];
    }
    return count;
}
