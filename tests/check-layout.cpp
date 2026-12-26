#include "subtitle-overlay.h"
#include "subtitle-window.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace radio_subtitles;
namespace {
std::vector<SubtitleDraw> captured;

void expect(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

SubtitleDraw item(std::string_view text) {
    auto it = std::find_if(captured.rbegin(), captured.rend(), [&](const auto& row) { return row.text == text; });
    if (it == captured.rend()) throw std::runtime_error("Missing line: " + std::string(text));
    return *it;
}

void checkPoliceLayout() {
    PoliceDisplay police{};
    police[0] = {"调度 | 7-2-4号警组，请回应。", 1.f, {}, PoliceSpeaker::Dispatch};
    police[0].variables[0] = {9, 5};
    police[1] = {"警员 | ［收到］", .38f, {}, PoliceSpeaker::Officer};
    drawSubtitle(GetDesktopWindow(), {}, police, 1000);
    expect(captured.size() == 2, "Each police row shares one text and background box");
    const auto normal = captured.front();
    const auto officer = captured.back();
    expect(normal.backgroundHeight > 0 && normal.size == officer.size &&
        officer.backgroundHeight == normal.backgroundHeight, "Fading does not resize active captions");
    police[2] = {"空警 | ［空中警组已到场］", 1.f, {}, PoliceSpeaker::Air};
    drawSubtitle(GetDesktopWindow(), {}, police, 1050);
    expect(captured.size() == 3 && (captured[0].color >> 8) == 0x8CCEFF &&
        (captured[1].color >> 8) == 0xFFB469 && (captured[2].color >> 8) == 0x77EDA1 &&
        captured[2].backgroundHeight == normal.backgroundHeight, "Dispatch, ground and air colors");
    police[3] = police[2];
    police[2] = police[1];
    police[1] = police[0];
    police[0].opacity = 1.f;
    police[0].ambient = true;
    drawSubtitle(GetDesktopWindow(), {}, police, 1100);
    expect(captured.size() == 4, "Ambient row plus full police history");
    const auto ambient = captured.front();
    expect(ambient.top + ambient.backgroundHeight < captured[1].top &&
        captured[1].top < captured[2].top && captured[2].top < captured[3].top &&
        ambient.right == captured[1].right, "Independent ambient position");
    expect(ambient.color == 0xFFFFFFFF && ambient.backgroundColor == 127 &&
        !ambient.variables.front().length, "White text over 50 percent black");
    expect(std::abs(ambient.size - normal.size * .8f) < .00001f &&
        ambient.backgroundHeight < normal.backgroundHeight, "Compact ambient row");
    police[0].backgroundOpacity = 0.f;
    drawSubtitle(GetDesktopWindow(), {}, police, 1150);
    expect(captured.front().backgroundColor == 0 && captured.front().color == 0xFFFFFFFF,
        "Transparent background keeps white text visible");
}

void checkLayout() {
    SubtitlePanel panel;
    panel.headings = {layoutText("自电台"), layoutText("歌名"), layoutText("歌手")};
    panel.lines = {layoutCueText("上一句"), layoutCueText("当前句"), layoutCueText("下一句")};
    auto render = [&](ULONGLONG now) { drawSubtitle(GetDesktopWindow(), panel, {}, now); };
    render(1000);
    const auto singleGap = item("当前句").top - item("上一句").top;
    const auto anchor = item("当前句").top;
    const auto top = item("上一句").top;
    const auto gap = top - item("歌手").top - item("歌手").size;
    expect(gap > .010f && gap < .020f, "Compact header gap");
    expect(captured.size() == 12 && singleGap < 0.025f, "Compact single-language rows");
    expect(item("歌手").size < item("自电台").size && item("自电台").size < item("歌名").size &&
           item("歌名").size == 0.0115f, "Header hierarchy");
    expect(item("上一句").size < 0.013f && item("下一句").size == item("上一句").size, "Neighbor sizing");

    panel.originals = {layoutText("Previous"), layoutText("Current"), layoutText("Next")};
    render(1100);
    expect(captured.size() == 18 && std::abs(item("上一句").top - top) < .00001f && item("当前句").top > anchor + .01f, "Bilingual header gap");
    expect(item("Previous").top > item("上一句").top && item("Current").top > anchor &&
           item("Next").top > item("下一句").top, "Bilingual positions");
    expect(item("Previous").size < item("Current").size && item("当前句").top - item("上一句").top > singleGap,
           "Bilingual spacing");
    panel.outgoing = panel.metrics(0);
    panel.originals[0] = {};
    render(1200);
    expect(captured.size() == 16 && std::abs(anchor - item("上一句").top - singleGap) < 0.00001f,
           "Mixed row spacing");
    panel.rollStartedAt = 1200;
    float last = 1.f;
    for (ULONGLONG t = 1200; t <= 1400; t += 5) {
        render(t);
        const auto current = item("当前句");
        expect(current.top <= last + .00001f && current.top >= anchor - .00001f, "Roll direction");
        last = current.top;
        expect(item("上一句").top + item("上一句").size * 1.15f < current.top, "Previous overlap");
        if (t != 1200) expect(item("Current").top + item("Current").size < item("下一句").top, "Next overlap");
    }

    panel.rollStartedAt = 0;
    panel.lines[0] = {};
    render(1500);
    expect(std::abs(item("当前句").top - top) < .00001f, "No blank previous row");
    panel.headings[2] = {};
    render(1600);
    expect(item("当前句").top < top - .01f, "No empty artist slot");
    panel.singleLineSpeech = true;
    render(1700);
    expect(std::abs(item("当前句").top - .568f) < .00001f, "Speech position unchanged");
}

void checkScaleLayout() {
    SubtitlePanel panel;
    panel.headings = {layoutText("自电台"), layoutText("歌名"), layoutText("歌手")};
    panel.lines = {layoutCueText("上一句"), layoutCueText("当前句"), layoutCueText("下一句")};
    PoliceDisplay police{};
    police[0] = {"调度 | 7-2-4号警组，请回应。", 1.f, {}, PoliceSpeaker::Dispatch};
    drawSubtitle(GetDesktopWindow(), panel, police, 1000);
    const auto baseAnchor = item("自电台");
    const auto baseHeading = item("歌名");
    const auto baseLyric = item("当前句");
    const auto basePolice = item("调度 | 7-2-4号警组，请回应。");

    drawSubtitle(GetDesktopWindow(), panel, police, 1000, 2.f, 1.f);
    const auto radioAnchor = item("自电台");
    const auto radioHeading = item("歌名");
    const auto radioLyric = item("当前句");
    const auto radioPolice = item("调度 | 7-2-4号警组，请回应。");
    expect(std::abs(radioAnchor.top - baseAnchor.top) < .00001f &&
        std::abs(radioAnchor.size - baseAnchor.size * 2.f) < .00001f &&
        radioHeading.top > baseHeading.top && radioHeading.size > baseHeading.size &&
        radioLyric.top > baseLyric.top && radioLyric.size > baseLyric.size,
        "Radio scale grows downward from the divider");
    expect(std::abs(radioPolice.top - basePolice.top) < .00001f &&
        std::abs(radioPolice.size - basePolice.size) < .00001f, "Police scale stays independent");

    drawSubtitle(GetDesktopWindow(), panel, police, 1000, 1.f, 2.f);
    const auto scaledPolice = item("调度 | 7-2-4号警组，请回应。");
    const auto unchangedLyric = item("当前句");
    expect(std::abs(scaledPolice.top + scaledPolice.backgroundHeight -
                    (basePolice.top + basePolice.backgroundHeight)) < .00001f &&
        scaledPolice.top < basePolice.top && scaledPolice.size > basePolice.size &&
        std::abs(unchangedLyric.top - baseLyric.top) < .00001f,
        "Police scale grows upward from the divider");
}

void checkExtremeScaleBounds() {
    const std::string longLine =
        "This is a deliberately very long bilingual lyric line used to verify adaptive wrapping at large font sizes";
    SubtitlePanel panel;
    panel.headings = {layoutText("自电台"), layoutText("Long song title"), layoutText("Artist")};
    for (auto& line : panel.lines) line = layoutCueText(longLine.c_str());
    for (auto& original : panel.originals) original = layoutText("Original lyric text that also needs to fit");
    PoliceDisplay police{};
    police[0] = {"调度 | 这是一条用于测试大字布局和向上扩展的背景调度消息", 1.f, {}, PoliceSpeaker::Dispatch, true, .5f};
    police[1] = {"调度 | 7-2-4号警组，请立即前往指定地点并回报现场情况。", 1.f, {}, PoliceSpeaker::Dispatch};
    police[2] = {"警员 | ［收到，正在前往］", 1.f, {}, PoliceSpeaker::Officer};
    police[3] = {"空警 | ［空中警组已到场］", 1.f, {}, PoliceSpeaker::Air};

    for (float scale : {0.75f, 2.0f}) {
        drawSubtitle(GetDesktopWindow(), panel, police, 1000, scale, scale);
        expect(!captured.empty(), "Extreme scale produced no draws");
        std::vector<SubtitleDraw> boxes;
        for (const auto& row : captured) {
            const bool isPolice = row.backgroundHeight > 0.f;
            const float bottom = row.top + (isPolice ? row.backgroundHeight : row.size * 1.15f);
            if (isPolice) {
                expect(row.top >= .18f && row.top + row.backgroundHeight <= .5f,
                    "Police subtitle left its upper region at extreme scale");
                for (const auto& placed : boxes) {
                    expect(row.top + row.backgroundHeight <= placed.top + .00001f ||
                           placed.top + placed.backgroundHeight <= row.top + .00001f,
                        "Police rows overlap at extreme scale");
                }
                boxes.push_back(row);
            } else {
                expect(row.top >= .5f && bottom <= .95f,
                    "Radio subtitle left its lower region at extreme scale");
            }
        }
        expect(!boxes.empty(), "Extreme scale lost police rows");
    }
}
}

namespace radio_subtitles {
void submitSubtitleFrame(HWND, std::vector<SubtitleDraw> draws, ULONGLONG) { captured = std::move(draws); }
}

extern "C" {
void (*__imp_logLine)(const char*) = +[](const char* message) { std::cerr << message << '\n'; };
}

int main() {
    try {
        checkLayout();
        checkScaleLayout();
        checkExtremeScaleBounds();
        checkPoliceLayout();
        std::cout << "Checked single, bilingual and mixed lyrics, heading sizes and scrolling.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
