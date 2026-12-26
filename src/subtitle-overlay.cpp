#include "subtitle-overlay.h"
#include "subtitle-window.h"
#include "vicehook-api.h"

#include <dwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdint>
#include <cmath>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace radio_subtitles {
namespace {

constexpr float DIVIDER_Y = 0.5f;
constexpr float DIVIDER_GAP = 0.006f;
constexpr float RADIO_TOP = DIVIDER_Y + DIVIDER_GAP;
constexpr float POLICE_BOTTOM = DIVIDER_Y - DIVIDER_GAP;
constexpr float RIGHT_X = 0.975f;
constexpr float HEADING_STEP = 0.014f;
constexpr std::array HEADING_SIZES{0.0104f, 0.0115f, 0.0096f};
constexpr float LYRIC_HEADER_GAP = 0.015f;
constexpr float SPEECH_ROW_OFFSET = 0.062f;
constexpr float ROW_STEP = 0.036f;
constexpr float ACTIVE_SIZE = 0.0165f;
constexpr float NEIGHBOR_SIZE = 0.0116f;
constexpr float ORIGINAL_SIZE = 0.0115f;
constexpr float NEIGHBOR_ORIGINAL_SIZE = 0.0098f;
constexpr float ROW_GAP = 0.006f;
constexpr float MAX_BODY_HEIGHT = 0.031f;
constexpr float POLICE_RIGHT_X = 0.973f;
constexpr float POLICE_PAD_X = 0.008f;
constexpr float AMBIENT_SCALE = 0.80f;
constexpr float POLICE_RECT_HEIGHT = 0.022f;
constexpr float POLICE_ROW_GAP = 0.0025f;
constexpr float POLICE_SIZE = 0.0135f;
constexpr float POLICE_LINE_WIDTH = 0.225f;
constexpr float MAX_LINE_WIDTH = 0.37f;
constexpr float MIN_SCALE = 0.75f;
constexpr float MAX_SCALE = 2.0f;
constexpr float BODY_WRAP_MIN_WIDTH = 18.0f;
constexpr float WRAPPED_LINE_STEP = 1.16f;
constexpr float MEASUREMENT_EM = 100.0f;
constexpr float SHADOW_OFFSET = 0.0015f;
constexpr float ROLL_DURATION_MS = 188.0f;
constexpr std::uint32_t HEADING_COLOR = 0xAAAAAEFF;
constexpr std::uint32_t TEXT_COLOR = 0xF2F4F600;
constexpr std::uint32_t LYRIC_COLOR = 0x95E8CD00;
constexpr std::uint32_t POLICE_BACKGROUND = 0x12385D00;
constexpr std::uint32_t POLICE_AIR_COLOR = 0x77EDA100;
constexpr std::uint32_t POLICE_AIR_VARIABLE_COLOR = 0xBFFFD500;
constexpr std::uint32_t POLICE_OFFICER_COLOR = 0xFFB46900;
constexpr std::uint32_t POLICE_DISPATCH_COLOR = 0x8CCEFF00;
constexpr std::uint32_t POLICE_OFFICER_VARIABLE_COLOR = 0xFFE0AE00;
constexpr std::uint32_t POLICE_DISPATCH_VARIABLE_COLOR = 0xC8ECFF00;
constexpr float NEIGHBOR_ALPHA = 110.0f;
constexpr float DIMMED_CURRENT_ALPHA = 133.0f;

using Microsoft::WRL::ComPtr;

struct TextMetrics {
    ComPtr<IDWriteFactory> factory;
    ComPtr<IDWriteTextFormat> format;
};

const TextMetrics& textMetrics() {
    static const auto metrics = [] {
        TextMetrics result;
        HRESULT status = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(result.factory.GetAddressOf()));
        if (SUCCEEDED(status)) {
            status = result.factory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, MEASUREMENT_EM, L"zh-CN",
                result.format.GetAddressOf());
        }
        if (FAILED(status)) {
            logLine("[RadioSubtitles] DirectWrite initialization failed; using estimated subtitle widths.");
        }
        return result;
    }();
    return metrics;
}

float measureSubtitle(const char* text) {
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, nullptr, 0);
    if (length <= 1) {
        if (length == 0) {
            logLine("[RadioSubtitles] Could not decode the subtitle as UTF-8.");
        }
        return 1.0f;
    }

    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide.data(), length)) {
        logLine("[RadioSubtitles] Could not convert the subtitle for text measurement.");
        return 1.0f;
    }
    wide.pop_back();

    const auto& font = textMetrics();
    if (font.format) {
        ComPtr<IDWriteTextLayout> layout;
        DWRITE_TEXT_METRICS metrics{};
        if (SUCCEEDED(font.factory->CreateTextLayout(wide.data(), static_cast<UINT32>(wide.size()),
                          font.format.Get(), 1000000.0f, 1000000.0f, layout.GetAddressOf())) &&
            SUCCEEDED(layout->GetMetrics(&metrics))) {
            return metrics.widthIncludingTrailingWhitespace / MEASUREMENT_EM;
        }
        logLine("[RadioSubtitles] DirectWrite could not measure the subtitle.");
    }

    float estimatedWidth = 0.0f;
    for (const wchar_t character : wide) {
        estimatedWidth += character >= 0x2E80 ? 1.0f : 0.55f;
    }
    return estimatedWidth;
}

void addTextLine(std::vector<SubtitleDraw>& draws, const char* text, float y, float size, std::uint32_t color,
                 float aspectScale, float rightX) {
    const auto shadow = (color & 0xFFu) * 3 / 4;
    draws.push_back({text, rightX + SHADOW_OFFSET * aspectScale, y + SHADOW_OFFSET, size, shadow});
    draws.push_back({text, rightX, y, size, color});
}

void drawRight(std::vector<SubtitleDraw>& draws, const OverlayText& line, float y, float size,
               std::uint32_t color, float aspectScale, float maxWidth = MAX_LINE_WIDTH,
               float rowHeight = ROW_STEP, float rightX = RIGHT_X) {
    if (!line.text || (color & 0xFFu) == 0) {
        return;
    }

    const float width = line.width * aspectScale;
    if (width * size <= maxWidth) {
        addTextLine(draws, line.text, y, size, color, aspectScale, rightX);
    } else if (!line.splitText[0].empty()) {
        const float splitWidth = std::max(line.splitWidths[0], line.splitWidths[1]) * aspectScale;
        const float heightLimit = (rowHeight - SHADOW_OFFSET) / (1.0f + WRAPPED_LINE_STEP);
        const float splitSize = std::min({size, maxWidth / splitWidth, heightLimit});
        addTextLine(draws, line.splitText[0].c_str(), y, splitSize, color, aspectScale, rightX);
        addTextLine(draws, line.splitText[1].c_str(), y + splitSize * WRAPPED_LINE_STEP, splitSize, color, aspectScale,
                    rightX);
    } else {
        addTextLine(draws, line.text, y, maxWidth / width, color, aspectScale, rightX);
    }
}

struct LyricRow {
    float size;
    float secondary;
    float bodyHeight;
    float step;
};

float lyricsTop(const SubtitlePanel& panel, float scale) {
    // 从最后一项有效标题起算，缺少歌手时也不预留空行。
    for (auto i = panel.headings.size(); i > 0; --i) {
        if (panel.headings[i - 1].text)
            return RADIO_TOP + (static_cast<float>(i - 1) * HEADING_STEP + HEADING_SIZES[i - 1] +
                                LYRIC_HEADER_GAP) * scale;
    }
    return RADIO_TOP;
}

LyricRow measureRow(SubtitlePanel::RowMetrics line, float focus, float aspect, float scale) {
    if (!line.visible) return {};
    const float size = std::lerp(NEIGHBOR_SIZE, ACTIVE_SIZE, focus) * scale;
    const float secondary = std::lerp(NEIGHBOR_ORIGINAL_SIZE, ORIGINAL_SIZE, focus) * scale;
    const bool wrap = line.wrapWidth * size * aspect > MAX_LINE_WIDTH;
    const float body = wrap ? MAX_BODY_HEIGHT * scale : size * 1.21f;
    const float extra = line.bilingual ? secondary * 1.16f : 0;
    return {size, secondary, body, body + extra + ROW_GAP * scale};
}

void drawLyrics(std::vector<SubtitleDraw>& draws, const SubtitlePanel& panel, float aspect, ULONGLONG now,
                float scale) {
    const float elapsed = static_cast<float>(now - (std::min)(now, panel.rollStartedAt));
    const float remaining = panel.rollStartedAt ? (std::max)(0.f, 1.f - elapsed / ROLL_DURATION_MS) : 0.f;
    const float progress = 1.f - remaining * remaining;
    const float top = panel.singleLineSpeech ? RADIO_TOP + SPEECH_ROW_OFFSET * scale : lyricsTop(panel, scale);
    const std::array rows{measureRow(panel.metrics(0), 1.f - progress, aspect, scale),
                          measureRow(panel.metrics(1), progress, aspect, scale),
                          measureRow(panel.metrics(2), 0.f, aspect, scale)};
    // 首条可见歌词紧跟标题。切句时从旧的当前句位置上滚，兼容单双语交替。
    const float previousY = top + measureRow(panel.outgoing, 0.f, aspect, scale).step * (1.f - progress);
    const float currentY = previousY + rows[0].step;
    const std::array y{previousY, currentY, currentY + rows[1].step};
    const float previous = panel.previousHighlighted ? 255.f : DIMMED_CURRENT_ALPHA;
    const float active = panel.currentHighlighted ? 255.f : DIMMED_CURRENT_ALPHA;
    const std::array opacity{std::lerp(previous, NEIGHBOR_ALPHA, progress),
        std::lerp(NEIGHBOR_ALPHA, active, progress), NEIGHBOR_ALPHA * progress};
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (!panel.lines[i].text) continue;
        const auto& row = rows[i];
        const auto color = i == 1 && !panel.singleLineSpeech ? LYRIC_COLOR : TEXT_COLOR;
        drawRight(draws, panel.lines[i], y[i], row.size, color | static_cast<unsigned>(opacity[i]), aspect,
                  MAX_LINE_WIDTH, row.bodyHeight);
        drawRight(draws, panel.originals[i], y[i] + row.bodyHeight, row.secondary,
                  color | static_cast<unsigned>(opacity[i] * .78f), aspect);
    }
}

float policeTextWidth(const char* text) {
    // 调度句子会随案情和地点变化，测宽缓存保持有界。
    constexpr std::size_t MAX_CACHED_POLICE_WIDTHS = 64;
    static std::map<std::string, float, std::less<>> widths;
    const auto cached = widths.find(text);
    if (cached != widths.end()) {
        return cached->second;
    }
    if (widths.size() >= MAX_CACHED_POLICE_WIDTHS) {
        widths.clear();
    }
    return widths.emplace(text, measureSubtitle(text)).first->second;
}

void drawPolice(std::vector<SubtitleDraw>& draws, const PoliceDisplay& police, float aspect, float height,
                float policeScale) {
    struct Placed {
        bool visible = false;
        float size = 0, rectHeight = 0, width = 0, pad = 0, top = 0;
    };
    std::array<Placed, std::tuple_size_v<PoliceDisplay>> placed{};
    for (std::size_t index = 0; index < police.size() && police[index].text; ++index) {
        const auto& line = police[index];
        const auto alpha = static_cast<std::uint32_t>(line.opacity * 255.0f);
        if (!alpha) continue;
        const float scale = (line.ambient ? AMBIENT_SCALE : 1.f) * policeScale;
        const float pad = POLICE_PAD_X * aspect * scale;
        const float width = std::max(0.01f, policeTextWidth(line.text) * aspect);
        const float size = std::max(6.f / height, std::min(POLICE_SIZE * scale, POLICE_LINE_WIDTH * scale / width));
        const float rectHeight = std::max(POLICE_RECT_HEIGHT * scale, size * 1.55f);
        placed[index] = {true, size, rectHeight, width, pad, 0};
    }
    // 警用字幕以屏幕中线为上界，从底部向上堆叠，放大时整体向上扩展。
    float cursor = POLICE_BOTTOM;
    for (std::size_t index = police.size(); index-- > 0;) {
        if (!placed[index].visible || police[index].ambient) continue;
        placed[index].top = cursor - placed[index].rectHeight;
        cursor = placed[index].top - POLICE_ROW_GAP * policeScale;
    }
    for (std::size_t index = police.size(); index-- > 0;) {
        if (!placed[index].visible || !police[index].ambient) continue;
        placed[index].top = cursor - placed[index].rectHeight;
        cursor = placed[index].top - POLICE_ROW_GAP * policeScale;
    }
    for (std::size_t index = 0; index < police.size() && police[index].text; ++index) {
        if (!placed[index].visible) continue;
        const auto& line = police[index];
        const auto& spot = placed[index];
        const auto alpha = static_cast<std::uint32_t>(line.opacity * 255.0f);
        const float right = POLICE_RIGHT_X + POLICE_PAD_X * aspect;
        const bool officer = line.speaker == PoliceSpeaker::Officer;
        const bool air = line.speaker == PoliceSpeaker::Air;
        const auto color = line.ambient ? 0xFFFFFF00u : air ? POLICE_AIR_COLOR : officer ? POLICE_OFFICER_COLOR : POLICE_DISPATCH_COLOR;
        SubtitleDraw row{line.text, right, spot.top, spot.size, color | alpha};
        row.backgroundLeft = right - spot.width * spot.size - 2 * spot.pad;
        row.backgroundHeight = spot.rectHeight;
        // 不透明度设置只作用于黑底，淡出动画仍同时作用于文字和底板。
        row.backgroundColor = line.ambient ? static_cast<std::uint32_t>(line.backgroundOpacity * line.opacity * 255.f) :
            (POLICE_BACKGROUND | static_cast<std::uint32_t>(line.opacity * 164.f));
        if (!line.ambient && line.variables.front().length) {
            row.variables = line.variables;
            row.variableColor = (air ? POLICE_AIR_VARIABLE_COLOR :
                officer ? POLICE_OFFICER_VARIABLE_COLOR : POLICE_DISPATCH_VARIABLE_COLOR) | alpha;
        }
        draws.push_back(std::move(row));
    }
}

}

OverlayText layoutText(const char* text) {
    return text && *text ? OverlayText{text, measureSubtitle(text)} : OverlayText{};
}

OverlayText layoutCueText(const char* text) {
    auto line = layoutText(text);
    if (line.width <= BODY_WRAP_MIN_WIDTH) {
        return line;
    }

    // 正文切换时预先划分过长的句子，逐帧绘制时只根据窗口宽度选用一行或两行。
    const std::string_view full(text);
    const std::size_t midpoint = full.size() / 2;
    const std::size_t space = full.rfind(' ', midpoint);
    std::size_t split = midpoint;
    if (space != std::string_view::npos && midpoint - space <= full.size() / 7) {
        split = space;
    } else {
        while (split > 0 && (static_cast<unsigned char>(full[split]) & 0xC0u) == 0x80u) {
            --split;  // 避免截断 UTF-8 字符。
        }
    }
    const auto rightStart = full.find_first_not_of(' ', split);
    if (split == 0 || rightStart == std::string_view::npos) {
        return line;
    }
    line.splitText = {std::string(full.substr(0, split)), std::string(full.substr(rightStart))};
    line.splitWidths = {measureSubtitle(line.splitText[0].c_str()), measureSubtitle(line.splitText[1].c_str())};
    return line;
}

void drawSubtitle(HWND gameWindow, const SubtitlePanel& panel, const PoliceDisplay& police, ULONGLONG now,
                  float radioScale, float policeScale) {
    RECT bounds{};
    if (!GetClientRect(gameWindow, &bounds) || bounds.right <= 0 || bounds.bottom <= 0) {
        return;
    }

    radioScale = std::clamp(radioScale, MIN_SCALE, MAX_SCALE);
    policeScale = std::clamp(policeScale, MIN_SCALE, MAX_SCALE);
    const float aspectScale = static_cast<float>(bounds.bottom) / static_cast<float>(bounds.right);
    std::vector<SubtitleDraw> draws;
    draws.reserve(36);
    drawPolice(draws, police, aspectScale, static_cast<float>(bounds.bottom), policeScale);
    for (std::size_t index = 0; index < panel.headings.size(); ++index) {
        const auto& heading = panel.headings[index];
        const float y = RADIO_TOP + static_cast<float>(index) * HEADING_STEP * radioScale;
        constexpr float TITLE_LIMIT = 0.205f;
        const auto size = HEADING_SIZES[index] * radioScale;
        const auto width = heading.width * size * aspectScale;
        if (index != 1 || !panel.titleStartedAt || width <= TITLE_LIMIT) {
            drawRight(draws, heading, y, size, HEADING_COLOR, aspectScale);
            continue;
        }
        // 固定裁剪区域，开头和末尾分别停留，按实际字宽平移，避免截断多字节字符。
        constexpr float HOLD_MS = 1500.0f;
        const float distance = width - TITLE_LIMIT;
        const float travelMs = distance / (size * aspectScale) * 230.0f;
        const float elapsed = static_cast<float>(now - std::min(now, panel.titleStartedAt));
        const float phase = std::fmod(elapsed, travelMs + 2 * HOLD_MS);
        const float remaining = 1.0f - std::clamp((phase - HOLD_MS) / travelMs, 0.0f, 1.0f);
        const auto start = draws.size();
        addTextLine(draws, heading.text, y, size, HEADING_COLOR, aspectScale, RIGHT_X + distance * remaining);
        for (auto i = start; i < draws.size(); ++i) {
            draws[i].clipLeft = RIGHT_X - TITLE_LIMIT;
            draws[i].clipRight = RIGHT_X + SHADOW_OFFSET;
        }
    }

    drawLyrics(draws, panel, aspectScale, now, radioScale);
    submitSubtitleFrame(gameWindow, std::move(draws), now);
}

}
