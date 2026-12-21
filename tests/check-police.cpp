#include "police-capture.h"
#include "police-match.h"
#include "police-sample-budget.h"
#include "police-voice-index.h"
#include "police-trace.h"
#include "dispatch-missing.h"
#include "police-runtime.h"
#include <fstream>
#include <iostream>
#include "police-subtitles.h"
#include "police-replies.h"
#include "language.h"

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

extern "C" __declspec(dllexport) unsigned WINAPI readPoliceRadioEventsV2(
    std::uint64_t previous, PoliceRadioEvent* output, unsigned capacity) {
    return readEvents(officerEvents, previous, output, capacity);
}

extern "C" __declspec(dllexport) unsigned WINAPI readPoliceDispatchEventsV2(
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

bool checkBudget() {
    static SampleBudget budget;
    using Result = SampleBudget::Decision;
    PoliceVoiceSample sample{};
    for (unsigned i = 1; i <= 30; ++i) {
        sample.hashes = {i, 101, 102};
        if (budget.take(sample, 1000) != Result::Accept) return false;
    }
    if (budget.take(sample, 1001) != Result::Duplicate) return false;
    sample.hashes[0] = 31;
    if (budget.take(sample, 1002) != Result::Limited) return false;
    sample.referenceMask = 7;
    for (int i = 0; i < 20; ++i)
        if (budget.take(sample, 1003) != Result::Accept) return false;
    if (budget.take(sample, 1049) != Result::Limited) return false;
    sample.referenceMask = 0;
    return budget.take(sample, 1050) == Result::Accept &&
        budget.take(sample, 11049) == Result::Duplicate && budget.take(sample, 11050) == Result::Accept;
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
    const void* imageMarker = reinterpret_cast<const void*>(readPoliceRadioEventsV2);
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
    dispatch.playerDispatch = true;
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

bool checkReplies() {
    const void* marker = reinterpret_cast<const void*>(readPoliceRadioEventsV2);
    const auto game = reinterpret_cast<std::uintptr_t>(&marker) - XAPU_ENQUEUE_IMPORT;
    constexpr auto NAME = "dispatch_possible_wanted_suspect_high_01";
    const PoliceRadioEvent first{1, 40000, 1610, NAME, 0x43991d000ull, 0x0875c6db};
    const PoliceRadioEvent second{2, 42000, 2712, NAME, 0x30a924000ull, 0x0875c6db};
    const PoliceRadioEvent air{3, 44000, 1360, "air_unit_gen_dispatch_en_route_01", 0x681a17000ull, 0x04c6ed10};
    const auto file = "police-replies-test.tsv";
    {
        std::ofstream fixture(file);
        fixture << "audio_id\tduration_ms\tzh_hans\n"
                << "audio_43991d000_0875c6db\t1611\t第一条\n"
                << "audio_30a924000_0875c6db\t2712\t第二条\n"
                << "audio_681a17000_04c6ed10\t1360\t空中回复\n";
        fixture.close();
        if (!fixture) return false;
    }
    if (!loadPoliceReplies(file)) return false;
    dispatchEvents.clear();
    officerEvents.clear();
    PoliceSubtitles subs;
    auto verify = [&](PoliceRadioEvent event, std::string_view expected) {
        officerEvents.push_back(event);
        subs.poll(game, event.startedAt, 0, true);
        const auto history = subs.display(event.startedAt);
        const auto latest = std::find_if(history.rbegin(), history.rend(), [](const auto& line) {
            return line.text != nullptr;
        });
        return latest != history.rend() && std::string_view(latest->text) == expected;
    };
    if (!verify(first, "警员 | 第一条") || !verify(second, "警员 | 第二条") ||
        !verify(air, "空警 | 空中回复")) return false;
    auto wrong = first;
    wrong.sequence = 4;
    wrong.startedAt = 46000;
    wrong.durationMs = 1800;
    if (!verify(wrong, std::string("警员 | ") + policeCaptionFor(NAME))) return false;
    std::ofstream(file, std::ios::app) << "audio_43991d000_0875c6db\t1611\t重复\n";
    if (loadPoliceReplies(file) || policeReplyFor(first)) return false;
    std::ofstream(file) << "audio_id\tduration_ms\tzh_hans\tsource_text\n"
        << "audio_43991d000_0875c6db\t1611\t第一条\tFirst response\n";
    radio_ui::english=true;
    if (!loadPoliceReplies(file) || !policeReplyFor(first) ||
        std::string_view(policeReplyFor(first))!="First response" ||
        !policeCaptionFor(NAME) || policeCaptionFor(NAME)[0]!='[' ||
        formatPoliceCaption(PoliceSpeaker::Air,{"Copy",{}}).text!="Air | Copy") return false;
    radio_ui::english=false;
    if (std::string_view(policeReplyFor(first))!="第一条") return false;
    std::filesystem::remove(file);
    return !loadPoliceReplies(file) && !policeReplyFor(second);
}

bool checkAirUnit() {
    const void* marker = reinterpret_cast<const void*>(readPoliceRadioEventsV2);
    const auto game = reinterpret_cast<std::uintptr_t>(&marker) - XAPU_ENQUEUE_IMPORT;
    dispatchEvents.clear();
    for (const auto name : {"air_unit_one_dispatch_arrived_on_scene_01", "air_unit_two_dispatch_en_route_01",
                            "air_unit_gen_dispatch_en_route_01", "air_unit_gen_suspect_armed_heavy_weapon_02",
                            "radio_dispatch_report_nothing_03", "dispatch_boat_chase_01"}) {
        const bool air = std::string_view(name).starts_with("air_unit_");
        PoliceSubtitles subs;
        officerEvents = {{1, 40000, 2000, name}};
        subs.poll(game, 40000, 0, false);
        if (subs.display(40000)[0].text) return false;
        officerEvents.push_back({2, 41000, 2000, name});
        subs.poll(game, 41000, 0, true);
        const auto row = subs.display(41000)[0];
        if (!row.text || row.speaker != (air ? PoliceSpeaker::Air : PoliceSpeaker::Officer) ||
            !std::string_view(row.text).starts_with(air ? "空警 | " : "警员 | ")) return false;
    }
    return true;
}

bool checkAmbient() {
    const void* marker = reinterpret_cast<const void*>(readPoliceRadioEventsV2);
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
        !line.ambient || line.opacity != 1.f || line.backgroundOpacity != .5f || subs.display(64300)[0].text) return false;
    // 无警星时玩家调度仍正常显示，开启通缉后背景行仍可独立更新。
    event.sequence = 2;
    event.startedAt = 60500;
    event.playerDispatch = true;
    dispatchEvents.push_back(event);
    subs.poll(game, 60900, 0, false);
    const auto both = subs.display(60900);
    if (!both[0].ambient || !both[1].text || both[1].ambient || both[1].opacity != 1.f) return false;
    event.sequence = 3;
    event.startedAt = 61000;
    event.playerDispatch = false;
    std::snprintf(event.text.data(), event.text.size(), "All units please be advised.");
    dispatchEvents.push_back(event);
    subs.poll(game, 61000, 0, true, true, 55);
    radio_ui::english=true;
    PoliceSubtitles original;
    original.poll(game,61000,0,true,true,55);
    const auto raw=original.display(61000);
    if (!raw[0].text || std::string_view(raw[0].text)!="Dispatch | All units please be advised.") return false;
    radio_ui::english=false;
    const auto updated = subs.display(61000);
    if (!updated[0].ambient || !updated[0].text || std::string_view(updated[0].text).find("7-2-4") != std::string_view::npos ||
        std::abs(updated[0].backgroundOpacity - .55f) > .001f || !updated[1].text || updated[2].text) return false;
    subs.poll(game, 61100, 0, true, false);
    if (subs.display(61100)[0].ambient || !subs.display(61100)[0].text || subs.display(61100)[1].text) return false;
    PoliceSubtitles hidden;
    hidden.poll(game, 61100, 0, true, false);
    if (!hidden.display(61100)[0].text || hidden.display(61100)[0].ambient || hidden.display(61100)[1].text) return false;
    return policeCaptionFor("dispatch_suspect_on_foot_headed_west_02") &&
        policeCaptionFor("air_unit_two_dispatch_arrived_on_scene_01") &&
        policeCaptionFor("dispatch_copy_01") && !policeCaptionFor("generic_shocked_01") &&
        !policeCaptionFor("air_unit_gen_megaphone_suspect_dont_move_01") &&
        !policeCaptionFor("officer_down_02");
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

bool checkDispatchVariants() {
    constexpr std::pair<const char*, const char*> cases[] = {
        {"Available engines please report to Mount Kalaga Park, reports of fire.",
         "接报称卡拉加山地公园发生火灾，请空闲消防车赶往现场。"},
        {"Support required at Capri. Requesting any available units to Capri.",
         "卡普里需要支援。请空闲警组赶往卡普里。"},
        {"We appear to have burglary Downtown.", "市中心疑似发生入室盗窃。"},
        {"Getting reports of an assault on a corpse, caller said victim is a mixed ethnicity female.",
         "接报称发生侮辱尸体，报警人称受害人为混合族裔女性。"},
        {"She's wearing a light colored hospital gown.", "嫌疑人身穿浅色病号服。"},
        {"He's wearing a heather grey denim jacket.", "嫌疑人身穿麻灰色牛仔夹克。"},
        {"They're wearing a brightly colored jacket and a striped tshirt.", "嫌疑人身穿鲜艳的夹克和条纹T恤。"},
        {"All units, suspect ID'd as Lucia Caminos, repeat offender.", "各单位注意，嫌疑人为惯犯露西娅·卡米诺斯。"},
        {"Repeat: Tracker signal restored, standby for further details.", "重复，跟踪器信号已恢复，请等候进一步消息。"},
        {"Getting reports of looting in VC International Airport.", "接报称，罪恶城国际机场发生哄抢。"},
        {"Suspect just passed J.C. Anglin United States Courthouse.", "嫌疑人刚刚经过安格林联邦法院。"},
        {"Suspect has passed Get Bento!.", "嫌疑人刚刚经过来份便当。"},
        {"Suspect just passed A and L Surf Mart.", "嫌疑人刚刚经过A与L冲浪用品店。"},
        {"Suspect just passed the fire station.", "嫌疑人刚刚经过消防站。"},
        {"Suspect reportedly now wearing a motorcycle helmet.", "嫌疑人现在戴着摩托车头盔。"},
        {"Suspect's vehicle is a 1980s Albany Devanity.", "嫌疑车辆为1980年代款亚班尼虚华。"},
        {"Suspect is heading North East doing 90mph.", "嫌疑人车速达到90英里/小时，向东北行进。"},
        {"Units initiating road closure on 628 and 27.", "628号公路与27号公路交叉口，正在封闭道路。"},
        {"Possible shots fired at the bank in Little Cuba.", "小古巴的银行，可能有枪声。"},
        {"Air one please repeat.", "空中一队，请重复。"},
        {"He's wearing a gang affiliated polo.", "嫌疑人身穿带帮派标志的翻领短袖衫。"},
        {"He's approximately 5'0 and wearing a distressed fleece.", "男性，身高约152厘米，身穿破旧的抓绒衫。"},
        {"They're wearing a multi-colored bomber jacket and cargo shorts.", "嫌疑人身穿彩色飞行夹克和工装短裤。"},
        {"They're wearing a gang affiliated firefighter coat and romper.", "嫌疑人身穿带帮派标志的消防外套和连体短裤。"},
        {"3-9-7 you're closest. Respond and assist on scene.", "3-9-7号警组，你们离现场最近。请赶往现场支援。"},
        {"I did not copy 5-5-8.", "5-5-8号警组，没听清你们的通话。"},
        {"4-1-2 air support is en route.", "4-1-2号警组，空中支援正在赶来。"},
        {"10-4. Air support is en route.", "收到，空中支援正在赶来。"},
        {"Fire response required at Saint Attaway Islands immediately.", "请消防队立即赶往圣阿塔威群岛。"},
        {"EMS required at La Perle immediately.", "请急救人员立即赶往珍珠区。"},
        {"We are receiving reports of an assault Downtown.", "接报称，市中心发生袭击。"},
        {"We've got a black male who was assaulted on Bobcat Key.", "一名黑人男性在山猫礁岛遭到袭击。"},
        {"Getting reports of a theft in Mile Zero Airbase.", "接报称，零英里空军基地发生盗窃。"},
        {"Getting reports of a drunk driver in VC International Airport.", "接报称，罪恶城国际机场发生酒驾事件。"},
        {"We have reports of an assault. Sending EMS to the scene, victim is reported to be a black male.",
         "接报称发生袭击。正派急救人员赶往现场，据报受害人为黑人男性。"},
        {"Still no reports of any suspect movement. Units, continue to sweep.", "仍未收到嫌疑人的行踪报告。各警组继续搜查。"},
    };
    for (const auto& [raw, expected] : cases) {
        const auto value = localizeDispatchText(raw);
        if (value.text != expected || needsDispatchTranslation(raw, value)) {
            std::cerr << raw << " => " << value.text << '\n';
            return false;
        }
    }
    const auto speed = localizeDispatchText("Suspect is heading North East doing 90mph.");
    if (speed.text.substr(speed.variables[0].offset, speed.variables[0].length) != "90英里/小时" ||
        speed.text.substr(speed.variables[1].offset, speed.variables[1].length) != "向东北") return false;
    // 未知速度和无关句子不得被动态变量吞掉。
    constexpr auto unknown = "Suspect just hit 999mph.";
    if (localizeDispatchText(unknown).text != unknown) return false;
    // 跨分句组合时，三段高亮应分别落在地名、案情和受害人特征上。
    const auto alert = localizeDispatchText("Units on the Rialto Islands be advised, we have reports of a shooting. "
        "Victim is an asian female. Suspect still at large.");
    const auto area = alert.variables[0], crime = alert.variables[1], victim = alert.variables[2];
    return alert.text == "里亚托群岛各警组注意，接报称发生枪击。受害人为亚裔女性。嫌疑人仍在逃。" &&
        alert.text.substr(area.offset, area.length) == "里亚托群岛" &&
        alert.text.substr(crime.offset, crime.length) == "枪击" &&
        alert.text.substr(victim.offset, victim.length) == "亚裔女性";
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

bool checkTrace() {
    using namespace police_runtime;
    static_assert(lookupVoiceBank(0x681A17000ull).voice == 0xe24738a3u);
    static_assert(lookupVoiceBank(0x681A17000ull).group == 6);
    static_assert(lookupVoiceBank(0x5935e0000ull).container == 0xd8ca7480u);
    static_assert(lookupVoiceBank(0).group == 0 && lookupVoiceBank(UINT64_MAX).group == 0);
    for (const auto& item : VOICE_BANKS) {
        if (!item.voice || item.group < 1 || item.group > 7 || lookupVoiceBank(item.bank).voice != item.voice)
            return false;
    }
    DispatchTrace trace{4, 0x1234, 100, 105, 3, 4, {0x89abcdefu, 0, true}, true, false};
    const auto message = formatDispatchTrace(trace, 7, 110, 2200, 5);
    const std::string_view line(message.data());
    if (!line.starts_with("[PoliceDispatchPlayback] seq=7 tick=110 duration=2200 line=4") ||
        line.find("selection=observed rule=0x89ABCDEF variant=0 route=alternate") == line.npos ||
        traceToken(0) || traceToken(4) == traceToken(5)) return false;
    trace.ambiguous = true;
    const auto ambiguous = formatDispatchTrace(trace, 8, 120, 2200, 6);
    const auto unknown = formatDispatchTrace({}, 9, 130, 2200, 7);
    return std::string_view(ambiguous.data()).find("selection=ambiguous") != line.npos &&
        std::string_view(unknown.data()).find("selection=unknown rule=0x00000000 variant=-1") != line.npos;
}

// 仅读取生成文件的录音表，跳过后面的指纹数组。
bool checkReference(const char* path) {
    std::ifstream input(path);
    if (!input) {
        std::cerr << "Cannot open " << path << '\n';
        return false;
    }
    std::string line;
    unsigned count = 0, missing = 0;
    bool inTable = false;
    while (std::getline(input, line)) {
        if (!inTable) {
            inTable = line.find("constexpr Clip CLIPS[] = {") == 0;
            continue;
        }
        if (line.find("};") == 0 && count) {
            std::cout << "Police clips: " << count << ", missing captions: " << missing << '\n';
            return missing == 0;
        }
        const auto first = line.find('"');
        const auto last = line.rfind('"');
        if (first == std::string::npos || first >= last) break;
        const auto name = line.substr(first + 1, last - first - 1);
        const auto caption = policeCaptionFor(name.c_str());
        if (!caption || !*caption) {
            std::cerr << "Missing police caption: " << name << '\n';
            ++missing;
        }
        ++count;
    }
    std::cerr << "Invalid clip table in " << path << '\n';
    return false;
}

int main(int argc, char** argv) {
    if (argc == 3 && std::string_view(argv[1]) == "--reference") {
        return checkReference(argv[2]) && loadPoliceReplies("police-replies.tsv") ? 0 : 1;
    }
    if (!checkTrace()) {
        std::cerr << "Police trace verification failed\n";
        return 1;
    }
    using namespace police_runtime;
    if (enabled() || diagnostics() || select(false, true, true) != Mode::Off ||
        select(true, false, true) != Mode::Off || select(true, true, false) != Mode::Subtitles) return 1;
    mode = select(true, true, true);
#ifdef RADIO_PUBLIC_BUILD
    if (!enabled() || diagnostics() || allowedMode(Mode::Diagnostics) != Mode::Subtitles) return 1;
    std::puts("Public build: capture disabled even with legacy PoliceCapture=true.");
    // 只在离线测试进程内模拟诊断状态，继续验证事件过滤和漏译回放。
    mode = Mode::Diagnostics;
#endif
    if (!enabled() || !diagnostics()) return 1;
    bool ok = true;
    for (int i = 1; i < argc; ++i) ok = replay(argv[i]) && ok;
    if (!ok) return 2;
    if (!checkBudget() || !checkCapture() || !checkCaptionReasons() || !checkReplies() || !checkAirUnit() || !checkAmbient() || !checkEvidence() || !checkDispatchVariants() || !checkText()) {
        for (const auto& row : logRows) {
            std::puts(row.c_str());
        }
        return 1;
    }
    std::puts("Verified roll-in/out, manual overlap, wanted bridge, reader gaps, and subtitle rejection diagnostics.");
    return 0;
}
