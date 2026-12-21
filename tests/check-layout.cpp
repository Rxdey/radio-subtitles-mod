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
    expect(ambient.top + ambient.backgroundHeight < normal.top && captured[1].top == normal.top &&
        captured[2].top == officer.top && ambient.right == normal.right, "Independent ambient position");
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
    expect(std::abs(item("当前句").top - .555f) < .00001f, "Speech position unchanged");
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
        checkPoliceLayout();
        std::cout << "Checked single, bilingual and mixed lyrics, heading sizes and scrolling.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
