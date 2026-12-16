#include "police-capture.h"
#include "vicehook-api.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <mutex>

namespace radio_subtitles {
namespace {

constexpr ULONGLONG PRE_ROLL_MS = 10000;
constexpr ULONGLONG POST_ROLL_MS = 12000;
// 每秒补充 200 组额度，最多突发 50 组。缓冲覆盖通缉前十秒及控制线程轮询间隔。
constexpr std::size_t SAMPLE_SLOTS = 2304;

std::atomic<ULONGLONG> lastWantedAt{0};
std::atomic<std::uint64_t> skippedWrites{0};
std::mutex sampleMutex;
std::array<PoliceVoiceSample, SAMPLE_SLOTS> samples{};
std::uint64_t sampleCount = 0;

void logVoiceSample(const PoliceVoiceSample& sample, std::uint64_t sequence) {
    char message[400]{};
    std::snprintf(message, sizeof(message),
        "[PoliceRadioCapture] sample=%llu tick=%llu first=%llu decoder=%u packet=%u "
        "connection=%p context=0x%016llX referenceMask=0x%X packets=%016llX,%016llX,%016llX",
        sequence, sample.sampledAt, sample.firstPacketAt, sample.decoder, sample.packetSequence,
        sample.connection, sample.context, sample.referenceMask, sample.hashes[0], sample.hashes[1],
        sample.hashes[2]);
    logLine(message);
}

}

void recordPoliceVoiceSample(const PoliceVoiceSample& sample) {
    // 音频线程只写有界缓冲，日志由诊断线程输出。
    const std::unique_lock lock(sampleMutex, std::try_to_lock);
    if (!lock.owns_lock()) {
        skippedWrites.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    samples[sampleCount++ % SAMPLE_SLOTS] = sample;
}

void reportPoliceWantedForCapture(ULONGLONG now, bool wanted) {
    if (wanted) {
        lastWantedAt.store(now, std::memory_order_relaxed);
    }
}

void flushPoliceCapture(ULONGLONG now, bool manual) {
    const auto wantedAt = lastWantedAt.load(std::memory_order_relaxed);
    const bool automatic = wantedAt && (wantedAt > now || now - wantedAt < POST_ROLL_MS);
    const bool active = automatic || manual;
    // 以下状态只由诊断线程使用。自动和手动窗口重叠时，每个样本只输出一次。
    static bool wasActive = false;
    static bool wasAutomatic = false;
    static std::uint64_t nextSample = 0;
    static std::uint64_t firstSkipped = 0;
    static std::uint64_t overwritten = 0;
    if (!active && !wasActive) {
        return;
    }

    if (automatic != wasAutomatic) {
        char message[128]{};
        std::snprintf(message, sizeof(message), "[PoliceRadioCapture] automatic=%s tick=%llu lastWanted=%llu",
            automatic ? "start" : "end", now, wantedAt);
        logLine(message);
    }
    if (!wasActive) {
        firstSkipped = skippedWrites.load(std::memory_order_relaxed);
        overwritten = 0;
    }

    static std::array<PoliceVoiceSample, SAMPLE_SLOTS> batch{};
    std::uint64_t batchStart = 0;
    std::uint64_t batchEnd = 0;
    {
        const std::lock_guard lock(sampleMutex);
        const auto oldest = sampleCount - std::min<std::uint64_t>(sampleCount, SAMPLE_SLOTS);
        if (wasActive && nextSample < oldest) {
            overwritten += oldest - nextSample;
        }
        batchStart = std::max(nextSample, oldest);
        if (!wasActive) {
            const auto since = now - std::min(now, PRE_ROLL_MS);
            while (batchStart < sampleCount && samples[batchStart % SAMPLE_SLOTS].sampledAt < since) {
                ++batchStart;
            }
        }
        batchEnd = sampleCount;
        for (auto index = batchStart; index < batchEnd; ++index) {
            batch[index - batchStart] = samples[index % SAMPLE_SLOTS];
        }
        nextSample = batchEnd;
    }
    for (auto index = batchStart; index < batchEnd; ++index) {
        logVoiceSample(batch[index - batchStart], index + 1);
    }
    if (!active) {
        char message[128]{};
        std::snprintf(message, sizeof(message), "[PoliceRadioCapture] closed tick=%llu busyDrops=%llu overwritten=%llu",
            now, skippedWrites.load(std::memory_order_relaxed) - firstSkipped, overwritten);
        logLine(message);
    }
    wasActive = active;
    wasAutomatic = automatic;
}

}
