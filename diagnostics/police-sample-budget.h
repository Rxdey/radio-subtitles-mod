#pragma once

#include "police-capture.h"
#include <algorithm>

namespace radio_subtitles {

// 只对诊断日志限流。实时字幕独立匹配，不能受日志配额或重复样本影响。
class SampleBudget {
    static constexpr ULONGLONG WINDOW_MS = 50;
    static constexpr ULONGLONG REPEAT_MS = 10000;
    static constexpr unsigned BURST_WINDOWS = 5;
    static constexpr unsigned GENERAL = 6;
    static constexpr unsigned RESERVED = 4;
    struct Recent {
        std::array<std::uint64_t, POLICE_SAMPLE_PACKET_COUNT> hashes{};
        ULONGLONG tick{};
    };
    std::array<Recent, 8192> recent_{};
    ULONGLONG window_{};
    unsigned general_ = GENERAL * BURST_WINDOWS;
    unsigned reserved_ = RESERVED * BURST_WINDOWS;

    void refill(ULONGLONG now) {
        const auto window = now / WINDOW_MS;
        if (window <= window_) return;
        const auto elapsed = static_cast<unsigned>(std::min<ULONGLONG>(BURST_WINDOWS, window - window_));
        general_ = std::min(GENERAL * BURST_WINDOWS, general_ + elapsed * GENERAL);
        reserved_ = std::min(RESERVED * BURST_WINDOWS, reserved_ + elapsed * RESERVED);
        window_ = window;
    }

public:
    enum class Decision { Accept, Duplicate, Limited };

    Decision take(const PoliceVoiceSample& sample, ULONGLONG now) {
        refill(now);
        // 已知录音保留专用额度，短时间内多次出现也允许记录。
        if (sample.referenceMask && reserved_) {
            --reserved_;
            return Decision::Accept;
        }
        const auto& hashes = sample.hashes;
        auto& prior = recent_[(hashes[0] ^ hashes[1] ^ hashes[2]) % recent_.size()];
        if (!sample.referenceMask && prior.hashes == hashes && now - prior.tick < REPEAT_MS)
            return Decision::Duplicate;
        if (!general_) return Decision::Limited;
        --general_;
        if (!sample.referenceMask) prior = {hashes, now};
        return Decision::Accept;
    }
};

}
