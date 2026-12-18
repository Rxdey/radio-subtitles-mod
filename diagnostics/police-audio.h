#pragma once

#include <Windows.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace police_audio {

#pragma pack(push, 1)
struct CommandId {
    std::uint32_t kind, stream, sequence, options;
    std::uint64_t context;
};
#ifndef RADIO_PUBLIC_BUILD
// Xbox XApu ABI。只在成功出队后同步读取，不保存游戏缓冲区供其他线程访问。
struct Result {
    CommandId id;
    std::uint32_t state;
    std::uint64_t stateData, usec;
    HRESULT error;
    std::uint32_t frames, bytes;
    const float* output;
};
#endif
#pragma pack(pop)

#ifndef RADIO_PUBLIC_BUILD
static_assert(offsetof(Result, error) == 44 && offsetof(Result, output) == 56);
constexpr unsigned SIGNATURE_SIZE = 16;
constexpr unsigned MAX_FRAMES = 5760;
constexpr ULONGLONG OBSERVATION_MS = 1600;

struct Signature {
    unsigned first{};
    std::uint64_t hash{};
    float peak{};
};

// 仅在连续样本有变化时关联，避免把全零或恒定填充识别成同一段话。
inline std::uint64_t fingerprint(const float* pcm, unsigned stride) {
    std::uint64_t hash = 14695981039346656037ull;
    bool varied = false;
    for (unsigned i = 0; i < SIGNATURE_SIZE; ++i) {
        const float sample = pcm[i * stride];
        varied |= sample != pcm[0];
        hash = (hash ^ std::bit_cast<unsigned>(sample)) * 1099511628211ull;
    }
    return varied ? hash : 0;
}

inline Signature measure(const Result& result, bool planar = false) {
    if (result.error != S_OK || !result.output || !result.frames || result.frames > MAX_FRAMES) return {};
    const auto monoBytes = result.frames * sizeof(float);
    if (result.bytes != monoBytes && result.bytes != 2 * monoBytes) return {};
    // 排列取决于连接配置，命令 options 不能用来判断。双声道分别验证两种左声道布局。
    const unsigned stride = result.bytes == monoBytes || planar ? 1 : 2;
    Signature best{};
    for (unsigned i = 0; i < result.frames; ++i) {
        const auto* start = result.output + i * stride;
        const auto value = std::abs(*start);
        if (!std::isfinite(value)) return {};
        if (value <= best.peak) continue;
        best.peak = value;
        if (value >= 0.0001f && i + SIGNATURE_SIZE <= result.frames) {
            const auto hash = fingerprint(start, stride);
            if (hash) {
                best.first = std::bit_cast<unsigned>(*start);
                best.hash = hash;
            }
        }
    }
    return best;
}

struct Observation {
    std::uintptr_t connection{};
    CommandId id{};
    std::uint64_t officer{}, line{}, packet{};
    ULONGLONG queued{}, decoded{}, mixed{};
    std::uintptr_t output{}, wave{};
    HRESULT error{};
    unsigned frames{}, bytes{}, slot{}, sound{}, scans{};
    Signature signal{}, planar{};
    unsigned matchedStride{};
    std::uint64_t nearbySeq{};
    unsigned ageMs{}, overlaps{};

    bool accepts(std::uintptr_t handle, const CommandId& result) const {
        return connection && !decoded && handle == connection && result.kind == 3 &&
            id.stream == result.stream && id.sequence == result.sequence && id.context == result.context;
    }
};

// 各阶段分别限额，同一流可跨阶段复采。时间邻近不代表语音归属。
constexpr ULONGLONG WINDOW_MS = 2600;
constexpr std::array<ULONGLONG, 5> PHASE_MS{0, 250, 650, 1250, 2000};
struct Window {
    std::uint64_t line{};
    ULONGLONG start{};
    struct Stream { std::uintptr_t connection; unsigned decoder; };
    std::uint64_t sequence{};
    std::array<Stream, 4> streams{};
    size_t phase{};
    unsigned count{};

    bool live(ULONGLONG now) const {
        return line && now >= start && now - start < WINDOW_MS;
    }

    bool reserve(std::uintptr_t handle, unsigned decoder, ULONGLONG now) {
        if (!live(now)) return false;
        while (phase + 1 < PHASE_MS.size() && now - start >= PHASE_MS[phase + 1]) {
            ++phase;
            count = 0;
        }
        if (count == streams.size()) return false;
        for (unsigned i = 0; i < count; ++i)
            if (streams[i].connection == handle && streams[i].decoder == decoder) return false;
        streams[count++] = {handle, decoder};
        return true;
    }
};

void install(std::uintptr_t game);
void reset();
void beginDispatch(std::uint64_t line, ULONGLONG now, std::uint64_t sequence = 0);
void queued(void* connection, const CommandId& id, std::uint64_t packet, std::uint64_t officer, ULONGLONG now);
void flush(ULONGLONG now);
bool observingMix(ULONGLONG now);
void observeFrame(std::uintptr_t wave, unsigned sound, unsigned slot, const float* pcm, ULONGLONG now);
#endif
}
