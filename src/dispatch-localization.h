#pragma once

#include "subtitle-text-range.h"

#include <string>
#include <string_view>

namespace radio_subtitles {

struct DispatchText {
    std::string text;
    SubtitleTextRanges variables{};
};

DispatchText localizeDispatchText(std::string_view english);

}
