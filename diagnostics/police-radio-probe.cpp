#include "vicehook-api.h"
#include "police-runtime.h"
#include "police-radio-events.h"
#include "police-capture.h"
#include "police-audio.h"
#include "dispatch-voice.h"
#include "police-match.h"
#include "police-sample-budget.h"
#include "police-voice-index.h"
#include "police-trace.h"
#include "dispatch-text-probe.h"
#include "dispatch-playback.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace {

constexpr std::uint32_t GAME_BUILD = 1794606036;
constexpr std::uintptr_t ENQUEUE_THUNK = 0x05F40140;
constexpr std::uintptr_t ENQUEUE_IMPORT = radio_subtitles::XAPU_ENQUEUE_IMPORT;
constexpr std::array<std::uint8_t, 6> ENQUEUE_THUNK_BYTES{0xFF, 0x25, 0x12, 0x40, 0x85, 0x00};
constexpr std::uint32_t ACTIVATE_VOICE = 1;
constexpr std::uint32_t DEACTIVATE_VOICE = 2;
constexpr std::uint32_t PROCESS_PACKET = 3;
constexpr std::uint32_t RESET_VOICE = 5;
constexpr std::uint32_t MIN_PACKET_BYTES = 32;
constexpr std::uint32_t MAX_PACKET_BYTES = 1275;
constexpr std::uint64_t FNV_OFFSET = 14695981039346656037ull;
constexpr std::uint64_t FNV_PRIME = 1099511628211ull;
constexpr ULONGLONG CAPTURE_MS = 120000;
constexpr DWORD CONTROL_POLL_MS = 100;
constexpr int KEY_DOWN = 0x8000;
constexpr std::size_t VOICE_SLOTS = 512;

constexpr std::size_t EVENT_SLOTS = 32;
constexpr char AUTOMATIC_MATCH_LOG_EXPORT[] = "policeRadioProbeLogsMatches";

struct Clip {
    std::uint64_t bank;
    std::uint32_t stream;
    std::uint32_t samples;
    std::uint32_t rate;
    const char* name;
};

struct Fingerprint {
    std::uint64_t hash;
    std::size_t clipIndex;
};

#include "police-radio-reference.inc"

// 布局来自 Larp 的 XApu 命令定义。只复制到音频包指针为止。
#pragma pack(push, 1)
using police_audio::CommandId;

struct ProcessPacket {
    CommandId id;
    float pitchRamp;
    float targetPitch;
    std::uint32_t firstFrame;
    std::uint32_t frameCount;
    std::uint32_t inputLength;
    const std::uint8_t* input;
};
#pragma pack(pop)
static_assert(offsetof(ProcessPacket, inputLength) == 40);
static_assert(offsetof(ProcessPacket, input) == 44);

struct OtherVoice {
    void* connection = nullptr;
    std::uint32_t decoderStream = 0;
    std::size_t size = 0;
    radio_subtitles::PoliceVoiceSample sample{};
};

using EnqueueCommand = HRESULT(WINAPI*)(void*, const CommandId*, std::uint32_t*);
using ConfigureOwner = void (WINAPI*)(police_runtime::Mode);
ConfigureOwner configureOwner = nullptr;
std::atomic<EnqueueCommand> originalEnqueue{nullptr};
std::atomic<unsigned> captureGeneration{0};
std::atomic<std::uint64_t> processedPackets{0};
std::atomic<std::uint64_t> unreadablePackets{0};
std::atomic<std::uint64_t> matchedClips{0};
radio_subtitles::PoliceMatch<VOICE_SLOTS, std::size(CLIPS)> clipMatches;
std::mutex matchMutex;
std::array<radio_subtitles::PoliceRadioEvent, EVENT_SLOTS> events{};
std::mutex eventMutex;
std::uint64_t eventSequence = 0;
std::array<OtherVoice, VOICE_SLOTS> otherVoices{};
std::mutex voiceMutex;
radio_subtitles::SampleBudget budget;
std::atomic<std::uint64_t> voiceSampleDuplicates{0};
std::atomic<std::uint64_t> voiceSampleBusy{0};
std::atomic<std::uint64_t> voiceSampleLimited{0};

bool isForegroundGame() {
    DWORD processId = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &processId);
    return processId == GetCurrentProcessId();
}

bool probeKeyDown() {
    return (GetAsyncKeyState(VK_CONTROL) & KEY_DOWN) && (GetAsyncKeyState(VK_SHIFT) & KEY_DOWN) &&
        (GetAsyncKeyState(VK_F4) & KEY_DOWN) && isForegroundGame();
}

std::uint64_t packetFingerprint(const CommandId* command, CommandId& id) {
    if (!command) {
        return 0;
    }

    // 音频线程只读取同步传入的包。遇到无法读取的命令时交还原函数处理。
    __try {
        std::memcpy(&id, command, sizeof(id));
        if (id.kind != PROCESS_PACKET) {
            return 0;
        }
        ProcessPacket packet{};
        std::memcpy(&packet, command, sizeof(packet));
        if (!packet.input || packet.inputLength < MIN_PACKET_BYTES || packet.inputLength > MAX_PACKET_BYTES) {
            return 0;
        }
        std::uint64_t hash = FNV_OFFSET;
        for (std::uint32_t index = 0; index < packet.inputLength; ++index) {
            hash = (hash ^ packet.input[index]) * FNV_PRIME;
        }
        return hash;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        unreadablePackets.fetch_add(1, std::memory_order_relaxed);
        return 0;
    }
}

bool shouldLogClip(const Fingerprint& fingerprint, void* connection,
                   std::uint32_t decoderStream, ULONGLONG now) {
    const std::lock_guard lock(matchMutex);
    return clipMatches.accept(connection, decoderStream, fingerprint.clipIndex, fingerprint.hash, now);
}

void collectVoiceSample(void* connection, const CommandId& id, std::uint64_t hash, bool inReference) {
    if (!hash && id.kind != ACTIVATE_VOICE && id.kind != DEACTIVATE_VOICE && id.kind != RESET_VOICE) {
        return;
    }

    // 保留每个解码流开头的三个不同指纹，并标出哪些进入了已知索引。
    const std::unique_lock lock(voiceMutex, std::try_to_lock);
    if (!lock.owns_lock()) {
        voiceSampleBusy.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    const auto key = (reinterpret_cast<std::uintptr_t>(connection) >> 4) + id.stream;
    auto& voice = otherVoices[key % otherVoices.size()];
    if (id.kind != PROCESS_PACKET || voice.connection != connection || voice.decoderStream != id.stream) {
        voice = {connection, id.stream};
    }
    auto& sample = voice.sample;
    if (!hash || voice.size == sample.hashes.size() ||
        std::find(sample.hashes.begin(), sample.hashes.end(), hash) != sample.hashes.end()) {
        return;
    }

    const auto now = GetTickCount64();
    if (!voice.size) {
        sample.firstPacketAt = now;
    }
    if (inReference) {
        sample.referenceMask |= 1u << voice.size;
    }
    sample.hashes[voice.size++] = hash;
    if (voice.size != sample.hashes.size()) {
        return;
    }

    using Decision = radio_subtitles::SampleBudget::Decision;
    switch (budget.take(sample, now)) {
    case Decision::Duplicate:
        voiceSampleDuplicates.fetch_add(1, std::memory_order_relaxed);
        return;
    case Decision::Limited:
        voiceSampleLimited.fetch_add(1, std::memory_order_relaxed);
        return;
    case Decision::Accept:
        break;
    }
    sample.sampledAt = now;
    sample.connection = connection;
    sample.context = id.context;
    sample.decoder = id.stream;
    sample.packetSequence = id.sequence;
    radio_subtitles::recordPoliceVoiceSample(sample);
}

std::uint64_t publishClip(const Clip& clip, ULONGLONG now) {
    const std::lock_guard lock(eventMutex);
    const auto durationMs = static_cast<std::uint32_t>(static_cast<std::uint64_t>(clip.samples) * 1000 / clip.rate);
    auto& event = events[eventSequence % EVENT_SLOTS];
    event = {++eventSequence, now, durationMs, clip.name, clip.bank, clip.stream};
    return event.sequence;
}

HRESULT WINAPI observeEnqueue(void* connection, const CommandId* command, std::uint32_t* total) {
    const auto enqueue = originalEnqueue.load(std::memory_order_acquire);
    if (!police_runtime::enabled()) return enqueue(connection, command, total);
    const auto generation = captureGeneration.load(std::memory_order_acquire);
    CommandId id{};
    const auto hash = packetFingerprint(command, id);
    const auto status = enqueue(connection, command, total);
    if (FAILED(status)) {
        return status;
    }

    const bool capturing = generation && generation == captureGeneration.load(std::memory_order_relaxed);
    bool inReference = false;
#ifndef RADIO_PUBLIC_BUILD
    bool tracked = false;
#endif
    if (id.kind == ACTIVATE_VOICE || id.kind == DEACTIVATE_VOICE || id.kind == RESET_VOICE) {
        const std::lock_guard lock(matchMutex);
        clipMatches.reset(connection, id.stream);
    }
    if (hash) {
        if (capturing) {
            processedPackets.fetch_add(1, std::memory_order_relaxed);
        }
        const auto* match = std::lower_bound(std::begin(FINGERPRINTS), std::end(FINGERPRINTS), hash,
            [](const Fingerprint& candidate, std::uint64_t value) { return candidate.hash < value; });
        inReference = match != std::end(FINGERPRINTS) && match->hash == hash;
        if (inReference) {
            const auto now = GetTickCount64();
            if (shouldLogClip(*match, connection, id.stream, now)) {
                const auto& clip = CLIPS[match->clipIndex];
                const auto sequence = publishClip(clip, now);
                if (capturing) {
                    matchedClips.fetch_add(1, std::memory_order_relaxed);
                }
                if (!police_runtime::diagnostics()) return status;
#ifndef RADIO_PUBLIC_BUILD
                police_audio::queued(connection, id, hash, sequence, now);
                tracked = true;
#endif
                const auto resource = police_runtime::lookupVoiceBank(clip.bank);
                const auto duration = static_cast<unsigned>(static_cast<std::uint64_t>(clip.samples) * 1000 / clip.rate);
                char message[640]{};
                std::snprintf(message, sizeof(message),
                    "[PoliceRadioProbe] decoder match: %s bank=0x%llX stream=0x%08X decoder=%u samples=%u rate=%u "
                    "seq=%llu tick=%llu connection=%p duration=%u container=0x%08X voiceHash=0x%08X group=G%u "
                    "packetSeq=%u packetContext=%016llX",
                    clip.name, static_cast<unsigned long long>(clip.bank), clip.stream, id.stream,
                    clip.samples, clip.rate, sequence, now, connection, duration, resource.container, resource.voice,
                    resource.group, id.sequence, police_runtime::traceToken(id.context));
                logLine(message);
            }
        }
    }

    if (police_runtime::diagnostics()) {
#ifndef RADIO_PUBLIC_BUILD
        if (hash && !tracked) police_audio::queued(connection, id, hash, 0, GetTickCount64());
#endif
        collectVoiceSample(connection, id, hash, inReference);
    }
    return status;
}

void reportCapture() {
    char message[144]{};
    std::snprintf(message, sizeof(message), "[PoliceRadioProbe] Capture ended: packets=%llu matches=%llu unreadable=%llu.",
        static_cast<unsigned long long>(processedPackets.load(std::memory_order_relaxed)),
        static_cast<unsigned long long>(matchedClips.load(std::memory_order_relaxed)),
        static_cast<unsigned long long>(unreadablePackets.load(std::memory_order_relaxed)));
    logLine(message);
}

DWORD WINAPI captureControl(void*) {
    unsigned generation = 0;
    ULONGLONG expiresAt = 0;
    bool wasPressed = false;
    auto nextSummary = GetTickCount64() + CAPTURE_MS;
    std::uint64_t lastBusy = 0;
    std::uint64_t lastLimited = 0, lastDuplicates = 0;
    while (true) {
        const auto now = GetTickCount64();
        if (!police_runtime::diagnostics()) {
            wasPressed = false;
            Sleep(CONTROL_POLL_MS);
            continue;
        }
        const bool pressed = probeKeyDown();
        if (pressed && !wasPressed) {
            if (captureGeneration.exchange(0, std::memory_order_relaxed)) {
                reportCapture();
            }
            processedPackets.store(0, std::memory_order_relaxed);
            matchedClips.store(0, std::memory_order_relaxed);
            unreadablePackets.store(0, std::memory_order_relaxed);
            captureGeneration.store(++generation, std::memory_order_release);
            expiresAt = now + CAPTURE_MS;
            logLine("[PoliceRadioProbe] Capture active for 120 seconds. Ctrl+Shift+F4 starts a new capture.");
        } else if (now >= expiresAt && captureGeneration.exchange(0, std::memory_order_relaxed)) {
            reportCapture();
        }
#ifndef RADIO_PUBLIC_BUILD
        dispatch_voice::flush(now);
        police_audio::flush(now);
#endif
        expireDispatchTasks();
        radio_subtitles::flushPoliceCapture(now, captureGeneration.load(std::memory_order_relaxed) != 0);
        if (now >= nextSummary) {
            const auto busy = voiceSampleBusy.load(std::memory_order_relaxed);
            const auto limited = voiceSampleLimited.load(std::memory_order_relaxed);
            const auto duplicates = voiceSampleDuplicates.load(std::memory_order_relaxed);
            if (busy != lastBusy || limited != lastLimited || duplicates != lastDuplicates) {
                char message[224]{};
                std::snprintf(message, sizeof(message),
                    "[PoliceRadioCapture] sampling limits tick=%llu busy=%llu rateLimited=%llu sinceTick=%llu duplicates=%llu",
                    now, busy - lastBusy, limited - lastLimited, nextSummary - CAPTURE_MS, duplicates - lastDuplicates);
                logLine(message);
            }
            nextSummary = now + CAPTURE_MS;
            lastBusy = busy;
            lastLimited = limited;
            lastDuplicates = duplicates;
        }
        wasPressed = pressed;
        Sleep(CONTROL_POLL_MS);
    }
}

void installProbe(HMODULE moduleHandle, bool attach) {
    const auto base = reinterpret_cast<std::uintptr_t>(getGameBase());
    std::array<std::uint8_t, ENQUEUE_THUNK_BYTES.size()> thunk{};
    if (getGameVersion() != GAME_BUILD || !base ||
        !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(base + ENQUEUE_THUNK),
                           thunk.data(), thunk.size(), nullptr) || thunk != ENQUEUE_THUNK_BYTES) {
        logLine("[PoliceRadioProbe] Unsupported game build or XApu import signature.");
        return;
    }
    auto* slot = reinterpret_cast<void* volatile*>(base + ENQUEUE_IMPORT);
    void* target = nullptr;
    MEMORY_BASIC_INFORMATION targetInfo{};
    if (!ReadProcessMemory(GetCurrentProcess(), const_cast<void**>(slot), &target, sizeof(target), nullptr) ||
        !target || !VirtualQuery(target, &targetInfo, sizeof(targetInfo)) ||
        targetInfo.State != MEM_COMMIT ||
        (targetInfo.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) == 0) {
        logLine("[PoliceRadioProbe] The original XApu import is unavailable.");
        return;
    }

    // 热重载后复用驻留的音频回调，避免同一条语音被处理两次。
    if (targetInfo.Type == MEM_IMAGE &&
        GetProcAddress(static_cast<HMODULE>(targetInfo.AllocationBase), AUTOMATIC_MATCH_LOG_EXPORT)) {
        configureOwner = reinterpret_cast<ConfigureOwner>(GetProcAddress(
            static_cast<HMODULE>(targetInfo.AllocationBase), "configurePoliceRadioV1"));
        if (!configureOwner) logLine("[PoliceRadioProbe] Remove legacy police-radio-probe.asi and restart.");
        return;
    }

    if (!attach) return;

    // Insert 可重载其他模组。诊断回调仍可能在音频线程执行，因此保留本模块到进程结束。
    HMODULE pinned = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                           reinterpret_cast<LPCWSTR>(moduleHandle), &pinned)) {
        logLine("[PoliceRadioProbe] Could not retain the diagnostic module.");
        return;
    }

    DWORD protection = 0;
    if (!VirtualProtect(const_cast<void**>(slot), sizeof(*slot), PAGE_READWRITE, &protection)) {
        logLine("[PoliceRadioProbe] Could not open the XApu import slot.");
        return;
    }
    originalEnqueue.store(reinterpret_cast<EnqueueCommand>(target), std::memory_order_release);
    const auto replacement = reinterpret_cast<void*>(observeEnqueue);
    const auto previous = InterlockedCompareExchangePointer(slot, replacement, target);
    DWORD unused = 0;
    if (!VirtualProtect(const_cast<void**>(slot), sizeof(*slot), protection, &unused)) {
        logLine("[PoliceRadioProbe] Could not restore the XApu import page protection.");
    }
    if (previous != target) {
        logLine("[PoliceRadioProbe] The XApu import changed before installation.");
        return;
    }

    installDispatchPlayback(base);
    installDispatchTextProbe(base, captureGeneration);
    logLine("[PoliceRadioProbe] Integrated police radio ready.");
}

}

extern "C" __declspec(dllexport) void WINAPI reportPoliceRadioWanted(ULONGLONG now, BOOL wanted) {
    radio_subtitles::reportPoliceWantedForCapture(now, wanted != FALSE);
}

extern "C" __declspec(dllexport) BOOL policeRadioProbeLogsMatches() {
    return TRUE;
}

extern "C" __declspec(dllexport) unsigned WINAPI readPoliceRadioEventsV2(
    std::uint64_t afterSequence, radio_subtitles::PoliceRadioEvent* output, unsigned capacity) {
    if (!output || !capacity) {
        return 0;
    }
    const std::lock_guard lock(eventMutex);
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

extern "C" __declspec(dllexport) void WINAPI configurePoliceRadioV1(police_runtime::Mode next) {
    static bool workerStarted = false;
    police_runtime::mode.store(police_runtime::allowedMode(next));
    if (!police_runtime::diagnostics()) {
        captureGeneration.store(0);
#ifndef RADIO_PUBLIC_BUILD
        dispatch_voice::reset();
        police_audio::reset();
#endif
        return;
    }
#ifndef RADIO_PUBLIC_BUILD
    if (originalEnqueue.load()) {
        const auto game = reinterpret_cast<std::uintptr_t>(getGameBase());
        police_audio::install(game);
        dispatch_voice::install(game);
    }
#endif
    // 普通玩家不会启动采样线程，只有显式启用诊断时才需要它。
    if (!workerStarted) {
        const HANDLE control = CreateThread(nullptr, 0, captureControl, nullptr, 0, nullptr);
        if (!control) {
            logLine("[PoliceRadioProbe] Could not start capture controls.");
            police_runtime::mode.store(police_runtime::Mode::Subtitles);
            return;
        }
        CloseHandle(control);
        workerStarted = true;
    }
}

void police_runtime::configure(HMODULE module, Mode next) {
    static bool initialized = false;
    next = allowedMode(next);
    if (!initialized) {
        // 即使新配置已关闭警用字幕，也要通知 Insert 之前仍驻留的旧回调。
        installProbe(module, next != Mode::Off);
        initialized = configureOwner || next != Mode::Off;
    }
    if (configureOwner) {
        mode.store(next);
        configureOwner(next);
    } else if (originalEnqueue.load()) {
        configurePoliceRadioV1(next);
    }
}
