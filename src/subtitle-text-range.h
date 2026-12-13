#pragma once

#include <array>
#include <cstdint>

namespace radio_subtitles {

struct SubtitleTextRange {
    std::uint32_t offset = 0;
    std::uint32_t length = 0;

    bool operator==(const SubtitleTextRange&) const = default;
};

using SubtitleTextRanges = std::array<SubtitleTextRange, 6>;

}
