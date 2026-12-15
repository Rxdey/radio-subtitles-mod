#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace police_runtime {

// 仅用于当前构建的离线资源关联。分组描述语料相似度，不决定字幕身份。
struct VoiceBank {
    std::uint64_t bank;
    std::uint32_t container;
    std::uint32_t voice;
    unsigned group;
};

inline constexpr VoiceBank VOICE_BANKS[] = {
#include "../data/police-voice-banks.inc"
};

constexpr VoiceBank lookupVoiceBank(std::uint64_t bank) {
    const auto end = std::end(VOICE_BANKS);
    const auto found = std::lower_bound(std::begin(VOICE_BANKS), end, bank,
        [](const VoiceBank& item, std::uint64_t key) { return item.bank < key; });
    return found != end && found->bank == bank ? *found : VoiceBank{};
}

}
