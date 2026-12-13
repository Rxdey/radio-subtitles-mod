#pragma once

#include "police-subtitles.h"

#include <array>
#include <string>

namespace radio_subtitles {

struct OverlayText {
    const char* text = nullptr;
    float width = 0.0f;
    std::array<std::string, 2> splitText{};
    std::array<float, 2> splitWidths{};
};

struct SubtitlePanel {
    std::array<OverlayText, 3> headings{};
    std::array<OverlayText, 3> lines{};
    ULONGLONG rollStartedAt = 0;
    bool currentHighlighted = true;
    bool previousHighlighted = false;
    bool singleLineSpeech = false;
    std::array<OverlayText, 3> originals{};
    std::string station;
    ULONGLONG titleStartedAt = 0;
};

OverlayText layoutText(const char* text);
OverlayText layoutCueText(const char* text);
void drawSubtitle(HWND gameWindow, const SubtitlePanel& panel, const PoliceDisplay& police, ULONGLONG now);

}
