#pragma once
#include <array>
#include <cstdint>
#include <cstddef>

namespace radio_subtitles {

// 各解码流单独累计证据。同一录音在多个输出交错播放时仍需在各自流上确认。
template<std::size_t Slots, std::size_t Clips>
class PoliceMatch {
    struct Evidence {
        const void* connection{};
        std::uint32_t decoder{};
        std::size_t clip{};
        std::uint64_t hash{};
        std::uint64_t tick{};
        bool reported{};
    };
    std::array<Evidence, Slots> streams_{};
    std::array<std::uint64_t, Clips> lastShown_{};
    static constexpr std::uint64_t WINDOW_MS = 900;
    static constexpr std::uint64_t REPEAT_MS = 2600;

    Evidence& slot(const void* connection, std::uint32_t decoder) {
        return streams_[((reinterpret_cast<std::uintptr_t>(connection) >> 4) + decoder) % Slots];
    }

public:
    void reset(const void* connection, std::uint32_t decoder) {
        auto& item = slot(connection, decoder);
        if (item.connection == connection && item.decoder == decoder) item = {};
    }

    bool accept(const void* connection, std::uint32_t decoder, std::size_t clip,
                std::uint64_t hash, std::uint64_t now) {
        if (!hash || clip >= Clips) return false;
        auto& prior = slot(connection, decoder);
        const bool same = prior.connection == connection && prior.decoder == decoder &&
            prior.clip == clip && prior.hash && now - prior.tick <= WINDOW_MS;
        const bool confirmed = same && prior.hash != hash;
        const bool reported = same && prior.reported;
        prior = {connection, decoder, clip, hash, now, reported || confirmed};
        if (!confirmed || reported || (lastShown_[clip] && now - lastShown_[clip] < REPEAT_MS)) return false;
        lastShown_[clip] = now;
        return true;
    }
};

}
