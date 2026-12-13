#include "police-capture.h"
#include "police-match.h"
#include "dispatch-missing.h"
#include "police-runtime.h"
#include <fstream>
#include <iostream>
#include "police-subtitles.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

using namespace radio_subtitles;
std::vector<std::string> logRows;
std::vector<PoliceRadioEvent> officerEvents;
std::vector<PoliceDispatchEvent> dispatchEvents;
BOOL wantedStatus = FALSE;
ULONGLONG wantedTick = 0;

extern "C" {
void (*__imp_logLine)(const char*) = +[](const char* line) { logRows.emplace_back(line); };

__declspec(dllexport) void WINAPI reportPoliceRadioWanted(ULONGLONG now, BOOL wanted) {
    wantedTick = now;
    wantedStatus = wanted;
}
}

template<typename Event>
unsigned readEvents(const std::vector<Event>& source, std::uint64_t previous, Event* output, unsigned capacity) {
    unsigned count = 0;
    for (const auto& event : source) {
        if (event.sequence > previous && count < capacity) {
            output[count++] = event;
        }
    }
    return count;
}

extern "C" __declspec(dllexport) unsigned WINAPI readPoliceRadioEvents(
    std::uint64_t previous, PoliceRadioEvent* output, unsigned capacity) {
    return readEvents(officerEvents, previous, output, capacity);
}

extern "C" __declspec(dllexport) unsigned WINAPI readPoliceDispatchEvents(
    std::uint64_t previous, PoliceDispatchEvent* output, unsigned capacity) {
    return readEvents(dispatchEvents, previous, output, capacity);
}

std::size_t count(std::string_view first, std::string_view second = {}) {
    return static_cast<std::size_t>(std::count_if(logRows.begin(), logRows.end(), [&](const auto& row) {
        return row.find(first) != std::string::npos && row.find(second) != std::string::npos;
    }));
}

void record(ULONGLONG now, unsigned decoder) {
    PoliceVoiceSample sample{};
    sample.firstPacketAt = now - 20;
    sample.sampledAt = now;
    sample.decoder = decoder;
    sample.hashes = {0xA, 0xB, 0xC};
    recordPoliceVoiceSample(sample);
}

bool checkCapture() {
    record(89999, 1);
    record(90000, 2);
    record(99900, 3);
    flushPoliceCapture(99999, false);
    if (!logRows.empty()) {
        return false;
    }
    reportPoliceWantedForCapture(100000, true);
    flushPoliceCapture(100000, false);
    record(100100, 4);
    flushPoliceCapture(100100, true);
    flushPoliceCapture(100200, false);
    reportPoliceWantedForCapture(100300, false);
    record(111999, 5);
    flushPoliceCapture(112000, false);
    record(112001, 6);
    flushPoliceCapture(112002, false);
    if (count("automatic=start") != 1 || count("automatic=end") != 1 || count("closed tick=112000") != 1 ||
        count("sample=", "decoder=1 ") || count("sample=", "decoder=2 ") != 1 ||
        count("sample=", "decoder=3 ") != 1 || count("sample=", "decoder=4 ") != 1 ||
        count("sample=", "decoder=5 ") != 1 || count("sample=", "decoder=6 ")) {
        return false;
    }
    flushPoliceCapture(112003, true);
    flushPoliceCapture(112100, false);
    return count("sample=", "decoder=5 ") == 1 && count("sample=", "decoder=6 ") == 1;
}

bool hasResult(std::string_view sourceAndSequence, std::string_view result) {
    return count(sourceAndSequence, result) == 1;
}

bool checkCaptionReasons() {
    logRows.clear();
    constexpr ULONGLONG NOW = 20000;
    const void* imageMarker = reinterpret_cast<const void*>(readPoliceRadioEvents);
    const auto gameBase = reinterpret_cast<std::uintptr_t>(&imageMarker) - XAPU_ENQUEUE_IMPORT;
    PoliceSubtitles subtitles;
    constexpr auto LABEL = "dispatch_lost_suspect_agitated_01";
    officerEvents.push_back({1, NOW, 2300, LABEL});
    subtitles.poll(gameBase, NOW, 0, false);
    if (wantedStatus || wantedTick != NOW || !hasResult("officer seq=1 ", "outside-pursuit") ||
        subtitles.display(NOW)[0].text) {
        return false;
    }
    officerEvents.push_back({2, NOW, 2300, LABEL});
    officerEvents.push_back({3, NOW + 305, 1700, "unmapped_dispatch_event"});
    officerEvents.push_back({4, NOW + 310, 2300, LABEL});
    PoliceDispatchEvent dispatch{};
    dispatch.sequence = 1;
    dispatch.startedAt = NOW + 310;
    dispatch.durationMs = 2800;
    std::snprintf(dispatch.text.data(), dispatch.text.size(), "All units please be advised.");
    dispatchEvents.push_back(dispatch);
    subtitles.poll(gameBase, NOW + 310, 0, true);
    const auto displayed = subtitles.display(NOW + 310);
    if (!wantedStatus || wantedTick != NOW + 310 ||
        !hasResult("officer seq=2 ", "before-pursuit") || !hasResult("officer seq=3 ", "no-caption-map") ||
        !hasResult("officer seq=4 ", "caption-active") || displayed[0].speaker != PoliceSpeaker::Officer ||
        !displayed[0].text || !std::string_view(displayed[0].text).starts_with("警员 | ")) {
        return false;
    }
    subtitles.discardPending();
    officerEvents.push_back({6, NOW + 400, 1700, LABEL});
    subtitles.poll(gameBase, NOW + 2000, 0, true);
    officerEvents.push_back({7, NOW + 2005, 1700, LABEL});
    subtitles.poll(gameBase, NOW + 2200, NOW + 2050, true);
    dispatchEvents.push_back({2, NOW + 2201, 1000, {}});
    subtitles.poll(gameBase, NOW + 2300, NOW + 2050, true);
    return hasResult("dispatch seq=1 ", "overlay-blocked") && hasResult("officer seq=6 ", "event-too-old") &&
        count("result=reader-gap first=5 last=5") == 1 &&
        hasResult("officer seq=7 ", "before-overlay-resume") && hasResult("dispatch seq=2 ", "empty-dispatch-text");
}

bool checkAmbient() {
    const void* marker = reinterpret_cast<const void*>(readPoliceRadioEvents);
    const auto game = reinterpret_cast<std::uintptr_t>(&marker) - XAPU_ENQUEUE_IMPORT;
    officerEvents.clear();
    dispatchEvents.clear();
    PoliceSubtitles subs;
    PoliceDispatchEvent event{1, 60000, 3000, {}};
    std::snprintf(event.text.data(), event.text.size(), "7-2-4 please respond. Where are you?");
    dispatchEvents.push_back(event);
    subs.poll(game, 60000, 0, false);
    subs.poll(game, 60400, 0, false);
    const auto line = subs.display(60400)[0];
    if (!line.text || !std::string_view(line.text).starts_with("调度 | 7-2-4号警组") ||
        !line.subdued || line.opacity > 0.39f || line.opacity < 0.37f || subs.display(64300)[0].text) return false;
    PoliceSubtitles hidden, normal, delayed;
    for (auto tick : {60000ull, 60400ull}) {
        hidden.poll(game, tick, 0, false, AmbientDispatch::Hide);
        normal.poll(game, tick, 0, false, AmbientDispatch::Normal);
        delayed.poll(game, tick, 0, tick == 60400, AmbientDispatch::Hide);
    }
    if (hidden.display(60400)[0].text || normal.display(60400)[0].opacity != 1.f || normal.display(60400)[0].subdued ||
        delayed.display(60400)[0].opacity != 1.f) return false;
    event.sequence = 2;
    event.startedAt = 61000;
    dispatchEvents.push_back(event);
    subs.poll(game, 61000, 0, false);
    subs.poll(game, 61400, 0, false);
    if (!subs.display(61400)[0].text || subs.display(61400)[1].text) return false;
    subs.poll(game, 61500, 0, true);
    if (subs.display(61500)[0].text) return false;
    return policeCaptionFor("dispatch_suspect_on_foot_headed_west_02") &&
        policeCaptionFor("air_unit_two_dispatch_arrived_on_scene_01") &&
        policeCaptionFor("dispatch_copy_01") && !policeCaptionFor("generic_shocked_01");
}

bool checkEvidence() {
    PoliceMatch<16, 4> match;
    const auto* connection = &match;
    auto hit = [&](unsigned decoder, unsigned clip, unsigned hash, unsigned now) {
        return match.accept(connection, decoder, clip, hash, now);
    };
    if (hit(1, 0, 10, 10) || hit(2, 0, 10, 11) || hit(1, 0, 10, 12) ||
        !hit(1, 0, 11, 15) || hit(2, 0, 12, 17)) return false;
    if (hit(3, 1, 12, 20)) return false;
    match.reset(connection, 3);
    if (hit(3, 1, 13, 25) || hit(3, 1, 14, 1025) || !hit(3, 1, 15, 1030)) return false;
    for (unsigned t = 1100; t <= 5000; t += 100)
        if (hit(3, 1, t, t)) return false;
    return !hit(4, 2, 111, 5000) && !hit(4, 3, 112, 5010);
}

bool checkText() {
    if (localizeDispatchText("We have a female shot in Waning Sands, available units please respond.").text !=
            "晚宁沙地有一名女性中枪，请空闲警组出警。" ||
        localizeDispatchText("Update on our suspect, they are now driving a police vehicle.").text !=
            "最新情况，嫌疑人现在驾驶警车。") return false;
    const auto repeat = localizeDispatchText("All units stand down. Repeat: all units stand down.");
    if (localizeDispatchText("Units reporting that one subject is down.").text != "警组报告，一名嫌疑人已倒下。" ||
        repeat.text != "各单位停止行动。重复，各单位停止行动。" ||
        localizeDispatchText("8-8-5 please update on arrival.").text != "8-8-5号警组，到场后请通报情况。" ||
        localizeDispatchText("Just moved into the left lane.").text != "刚刚驶入左侧车道。" ||
        localizeDispatchText("Suspect just passed the clinic.").text != "嫌疑人刚刚经过诊所。" ||
        localizeDispatchText("Center lane.").text != "中间车道。" ||
        localizeDispatchText("Jackson Lane.").text != "Jackson Lane.") return false;
    auto multi = localizeDispatchText("Copy 3-5-1. Reports of an assault on Maroon Key.");
    auto place = multi.variables[1];
    if (localizeDispatchText("We are receiving reports of a drunk driver on Corsair Key.").text !=
            "接报称，海盗礁岛发生酒驾事件。" ||
        localizeDispatchText("We are receiving reports of an assault on a corpse on the Rialto Islands.").text !=
            "接报称，里亚托群岛发生侮辱尸体。" ||
        localizeDispatchText("She's wearing a bright red pajama top.").text != "嫌疑人身穿亮红色睡衣上衣。")
        return false;
    if (multi.text != "收到，3-5-1号警组。接报称，马隆礁岛发生袭击。" ||
        multi.text.substr(place.offset, place.length) != "马隆礁岛" ||
        localizeDispatchText("He's approximately 5'9 and wearing a brown shawl.").text !=
            "男性，身高约175厘米，身穿棕色披肩。" ||
        localizeDispatchText("She's approximately 6'13 and wearing a hat.").text.starts_with("女性") ||
        localizeDispatchText("Suspect is bigger build, black male.").text != "嫌疑人特征：体型较壮、黑人男性。" ||
        localizeDispatchText("10-4. Air unit is on the way.").text != "收到，空中警组正在赶来。") {
        std::cerr << multi.text << '\n';
        return false;
    }
    const auto log = std::filesystem::absolute("check-missing-" + std::to_string(GetTickCount64()) + ".tsv");
    constexpr auto input = "Copy. Unknown message.";
    auto value = localizeDispatchText(input);
    for (int i = 0; i < 2; ++i) {
        openMissingDispatchLog(log);
        recordMissingDispatch(input, value);
        recordMissingDispatch(input, value);
    }
    std::ifstream stream(log);
    std::string row;
    const bool valid = std::getline(stream, row) && row == "Copy. Unknown message.\t收到。Unknown message." &&
        !std::getline(stream, row);
    stream.close();
    std::filesystem::remove(log);
    return valid;
}

bool replay(const char* file) {
    std::ifstream stream(file);
    std::string line;
    unsigned total = 0, missing = 0;
    constexpr std::string_view marker = "[PoliceDispatchPlayback] Started: ";
    while (std::getline(stream, line)) {
        const auto i = line.find(marker);
        if (i == std::string::npos) continue;
        auto raw = line.substr(i + marker.size());
        auto value = localizeDispatchText(raw);
        ++total;
        if (needsDispatchTranslation(raw, value)) {
            ++missing;
            std::cout << raw << " => " << value.text << '\n';
        }
    }
    std::cout << "Replay " << total << ", review " << missing << '\n';
    return total && !missing;
}

int main(int argc, char** argv) {
    using namespace police_runtime;
    if (enabled() || diagnostics() || select(false, true, true) != Mode::Off ||
        select(true, false, true) != Mode::Off || select(true, true, false) != Mode::Subtitles) return 1;
    mode = select(true, true, true);
    if (!enabled() || !diagnostics()) return 1;
    bool ok = true;
    for (int i = 1; i < argc; ++i) ok = replay(argv[i]) && ok;
    if (!ok) return 2;
    if (!checkCapture() || !checkCaptionReasons() || !checkAmbient() || !checkEvidence() || !checkText()) {
        for (const auto& row : logRows) {
            std::puts(row.c_str());
        }
        return 1;
    }
    std::puts("Verified roll-in/out, manual overlap, wanted bridge, reader gaps, and subtitle rejection diagnostics.");
    return 0;
}
