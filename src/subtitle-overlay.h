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
    // 只保留移出行的尺寸信息，滚动时不再引用上一帧的歌词字符串。
    struct RowMetrics {
        bool visible = false;
        bool bilingual = false;
        float wrapWidth = 0.f;
    };
    RowMetrics metrics(std::size_t i) const {
        return {lines[i].text != nullptr, originals[i].text != nullptr,
                lines[i].splitText[0].empty() ? 0.f : lines[i].width};
    }
    RowMetrics outgoing{};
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
void drawSubtitle(HWND gameWindow, const SubtitlePanel& panel, const PoliceDisplay& police, ULONGLONG now,
                  float radioScale = 1.0f, float policeScale = 1.0f);

}
