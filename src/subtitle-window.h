#pragma once

#include "subtitle-text-range.h"

#include <Windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace radio_subtitles {

struct SubtitleDraw {
    std::string text;
    float right;
    float top;
    float size;
    std::uint32_t color;
    float backgroundLeft = 0.0f;
    float backgroundHeight = 0.0f;
    std::uint32_t backgroundColor = 0;
    SubtitleTextRanges variables{};
    std::uint32_t variableColor = 0;
    float clipLeft = 0;
    float clipRight = 0;

    bool operator==(const SubtitleDraw&) const = default;
};

void submitSubtitleFrame(HWND gameWindow, std::vector<SubtitleDraw> draws, ULONGLONG now);
void hideSubtitleWindow();

}
