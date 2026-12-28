#include "radio-state.h"
#include "radio-logo.h"
#include "local-runtime.h"
#include "hotkeys.h"
#include "radio-version.h"
#include "settings-hud.h"
#include "radio-probe.h"
#include "police-subtitles.h"
#include "police-replies.h"
#include "police-runtime.h"
#include "dispatch-missing.h"
#include "station-label.h"
#include "subtitle-overlay.h"
#include "subtitle-track.h"
#include "language.h"
#include "subtitle-window.h"
#include "vicehook-api.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

namespace local = radio_subtitles::local;

constexpr ULONGLONG READ_INTERVAL_MS = 100;
constexpr ULONGLONG RESUME_DELAY_MS = 150;
constexpr ULONGLONG PREVIEW_DURATION_MS = 10000;
constexpr DWORD PREVIEW_KEY = VK_F2;
constexpr int KEY_PRESSED = 0x8000;

HMODULE pluginModule = nullptr;
ULONGLONG previewUntil = 0;
// ViceHook 热重载会在等待点删除 fiber，字幕表由模块持有，卸载时正常释放。
radio_subtitles::SubtitleCatalog subtitleCatalog;
radio_subtitles::SubtitlePanel panel;

std::filesystem::path pluginDirectory() {
    std::array<wchar_t, 32768> path{};
    const auto capacity = static_cast<DWORD>(path.size());
    const DWORD length = GetModuleFileNameW(pluginModule, path.data(), capacity);
    if (length == 0 || length >= capacity) {
        throw std::runtime_error("Cannot determine the plugin directory.");
    }
    return std::filesystem::path(path.data()).parent_path();
}

// 覆盖安装可能保留旧版同名字幕。两个数据文件分别优先读取新版路径。
std::filesystem::path subtitleFile(const wchar_t* name) {
    const auto root = pluginDirectory();
    const auto file = root / L"self-radio" / name;
    return std::filesystem::exists(file) ? file : root / name;
}

#ifndef RADIO_PUBLIC_BUILD
void announceCue(const radio_subtitles::Cue& cue, const radio_subtitles::RadioSnapshot& radio) {
    char message[160]{};
    std::snprintf(message, sizeof(message),
        "[RadioSubtitles] station=0x%08X track=0x%08X at %.3fs: active subtitle %d-%d ms.",
        radio.stationHash, radio.trackHash, static_cast<double>(*radio.seconds), cue.startMs, cue.endMs);
    logLine(message);
}

void logRadioChange(const radio_subtitles::RadioSnapshot& current, const radio_subtitles::RadioSnapshot& previous) {
    if (current.stationHash == previous.stationHash && current.trackHash == previous.trackHash &&
        current.retuning == previous.retuning && current.seconds.has_value() == previous.seconds.has_value()) {
        return;
    }

    const char* state = "no subtitle for this track";
    if (current.retuning) {
        state = "retuning";
    } else if (!current.stationHash) {
        state = "radio off";
    } else if (current.hasSubtitleTrack) {
        state = current.seconds ? "subtitle track ready" : "waiting for stable playback time";
    }
    char message[160]{};
    std::snprintf(message, sizeof(message),
        "[RadioSubtitles] station=0x%08X track=0x%08X: %s.",
        current.stationHash, current.trackHash, state);
    logLine(message);
}

#endif

bool gameWindowCandidate(HWND window) {
    DWORD processId{};
    if (!window || !GetWindowThreadProcessId(window, &processId) || processId != GetCurrentProcessId() ||
        GetWindow(window, GW_OWNER) || !IsWindowVisible(window) ||
        (GetWindowLongPtrW(window, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE))) return false;
    RECT rect{};
    return GetClientRect(window, &rect) && rect.right >= 160 && rect.bottom >= 120;
}

HWND findGameWindow(ULONGLONG now) {
    // 失焦时仍跟随上次确认的游戏主窗口，不把字幕挂到前台应用或目录选择器上。
    static HWND cached = nullptr;
    static ULONGLONG nextSearch = 0;
    const HWND foreground = GetForegroundWindow();
    if (gameWindowCandidate(foreground)) cached = foreground;
    if (gameWindowCandidate(cached)) return cached;
    if (now < nextSearch) return nullptr;
    nextSearch = now + 1000;
    struct Search { HWND window{}; long long area{}; } search;
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        auto& best = *reinterpret_cast<Search*>(data);
        RECT rect{};
        if (gameWindowCandidate(window) && GetClientRect(window, &rect)) {
            const auto area = static_cast<long long>(rect.right) * rect.bottom;
            if (area > best.area) best = {window, area};
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    cached = search.window;
    return cached;
}

void onKeyboard(DWORD key, WORD, BYTE, BOOL, BOOL alt, BOOL wasDown, BOOL isUp) {
    if (!wasDown && !isUp && local::onLocalKey(key, alt != FALSE)) return;
    if (key == PREVIEW_KEY && !alt && !wasDown && !isUp &&
        (GetAsyncKeyState(VK_CONTROL) & KEY_PRESSED) &&
        (GetAsyncKeyState(VK_SHIFT) & KEY_PRESSED)) {
        previewUntil = GetTickCount64() + PREVIEW_DURATION_MS;
        logLine("[RadioSubtitles] Subtitle preview enabled for 10 seconds.");
    }
}

void setPanelHeadings(radio_subtitles::SubtitlePanel& targetPanel, const radio_subtitles::SubtitleTrack& track,
                      std::uint32_t stationHash) {
    if (track.instrumental) {
        targetPanel.headings = {radio_subtitles::layoutText(radio_ui::pick("纯音乐", "Instrumental"))};
        return;
    }

    targetPanel.singleLineSpeech = track.cues.front().kind != radio_subtitles::SubtitleKind::Music;
    const char* category = targetPanel.singleLineSpeech ? nullptr : radio_ui::pick("音乐", "Music");
    const bool original=radio_ui::english && targetPanel.singleLineSpeech;
    const auto& name=original ? track.program : track.title;
    const auto& episode=original ? track.episode : track.description;
    targetPanel.headings = {
        radio_subtitles::layoutText(category),
        radio_subtitles::layoutText(name.empty() ? (radio_ui::english ? "Radio" : radio_subtitles::stationName(stationHash)) : name.c_str()),
        radio_subtitles::layoutText(episode.c_str()),
    };
}

void announceLoaded(WORD shortcut) {
    const auto key = local::hotkeyText(shortcut);
    logLine(("Radio Subtitles v" RADIO_VERSION " loaded, settings: " + key).c_str());
    showNotification((radio_ui::pick("自电台与无线电字幕 v" RADIO_VERSION " 已加载  |  设置 ", "Radio Subtitles v" RADIO_VERSION " loaded  |  Settings ") + key).c_str());
}

void runSubtitles() {
    if (!radio_subtitles::canReadRadio()) {
        return;
    }
    bool announcePending = false;
    ULONGLONG visibleSince = 0;
    try {
        local::startLocalRadio(pluginDirectory());
        subtitleCatalog = radio_subtitles::loadSubtitleCatalog(subtitleFile(L"radio-subtitles.tsv"));
        announcePending = !subtitleCatalog.empty();
    } catch (const std::exception& error) {
        char message[256]{};
        std::snprintf(message, sizeof(message), "[RadioSubtitles] %s", error.what());
        logLine(message);
    }
    logLine("[RadioSubtitles] Ctrl+Shift+F2 previews subtitles.");

    const auto gameBase = reinterpret_cast<std::uintptr_t>(getGameBase());
    auto drawPreview=[](HWND gameWindow,bool showPolice,ULONGLONG now,float radioScale,float policeScale) {
        const auto preview = [] {
            radio_subtitles::SubtitlePanel result;
            result.headings = {radio_subtitles::layoutText(radio_ui::pick("音乐", "Music")), radio_subtitles::layoutText(radio_ui::pick("字幕预览", "Subtitle preview")),
                               radio_subtitles::layoutText(radio_ui::pick("右侧三句样式", "Three-line layout"))};
            result.lines = {radio_subtitles::layoutText(radio_ui::pick("上一句歌词 ♪", "Previous lyric ♪")), radio_subtitles::layoutText(radio_ui::pick("当前歌词 ♪", "Current lyric ♪")),
                            radio_subtitles::layoutText(radio_ui::pick("下一句歌词 ♪", "Next lyric ♪"))};
            if (!radio_ui::english) result.originals = {radio_subtitles::layoutText("Previous lyric"), radio_subtitles::layoutText("Current lyric"),
                                radio_subtitles::layoutText("Next lyric")};
            return result;
        }();
        using radio_subtitles::PoliceSpeaker;
        const auto airPreview = radio_subtitles::formatPoliceCaption(
            PoliceSpeaker::Air, {radio_ui::pick("［空中警组正在跟踪目标］", "[Tracking target]"), {}});
        const auto officerPreview = radio_subtitles::formatPoliceCaption(
            PoliceSpeaker::Officer, {radio_ui::pick("［报告失去嫌疑人踪迹］", "[Suspect lost]"), {}});
        const auto dispatchPreview = radio_subtitles::formatPoliceCaption(
            PoliceSpeaker::Dispatch,
            radio_ui::english ? radio_subtitles::DispatchText{"Getting reports of an assault at Kalaga Reservoir.",{}} : radio_subtitles::localizeDispatchText("Getting reports of an assault at Kalaga Reservoir."));
        const radio_subtitles::PoliceDisplay POLICE_PREVIEW{{
            {officerPreview.text.c_str(), 0.85f, officerPreview.variables, PoliceSpeaker::Officer},
            {dispatchPreview.text.c_str(), 1.0f, dispatchPreview.variables, PoliceSpeaker::Dispatch},
            {airPreview.text.c_str(), 1.0f, airPreview.variables, PoliceSpeaker::Air},
        }};
        radio_subtitles::drawSubtitle(gameWindow, preview, showPolice ? POLICE_PREVIEW : radio_subtitles::PoliceDisplay{},
            now, radioScale, policeScale);
    };
    static const radio_subtitles::SubtitlePanel emptyPanel;
    radio_subtitles::PoliceSubtitles police;
    const radio_subtitles::SubtitleTrack* displayedTrack = nullptr;
    radio_subtitles::CueWindow displayedCues;
    ULONGLONG nextRead = 0;
    radio_subtitles::RadioSnapshot previousRadio;
    std::string_view previousBlock;
    ULONGLONG resumeAfter = 0;
    std::shared_ptr<const radio_subtitles::SubtitleTrack> localTrack;
    auto options = local::currentSettings();
    bool english=options.english;
    auto policeMode = police_runtime::Mode::Off;
    bool policeInitialized = false;
    ULONGLONG policeResume = 0;
    bool wheelPlaying = false;
    bool wheelActive = false;
    ULONGLONG nextLocal = 0;
    while (true) {
        const ULONGLONG now = GetTickCount64();
        const HWND gameWindow = findGameWindow(now);
        local::updateSettings(gameWindow == GetForegroundWindow() ? gameWindow : nullptr, now);
        // 切换语言后废弃已排版的文字，不改变播放时间或本地歌词。
        if (english!=radio_ui::english.load()) {
            english=radio_ui::english.load();
            panel={};
            displayedTrack=nullptr;
            displayedCues={};
            police.clear();
            nextRead=0;
            nextLocal=0;
        }
        const char* reason = radio_subtitles::subtitleBlockReason(gameBase);
        const bool loading = reason && std::string_view(reason) == radio_subtitles::LOADING_VIEW;
        local::observeWheelScene(now, loading, reason == nullptr);
        if (now >= nextLocal) {
            nextLocal = now + READ_INTERVAL_MS;
            bool available = false;
            {
                const std::lock_guard lock(local::state.mutex);
                options = local::state.settings;
                available = options.enabled && (options.online ? local::state.catalog->select(options.stationId) != nullptr :
                    (!local::state.library->songs.empty() && options.folder == local::state.library->root));
            }
            const auto nextMode = police_runtime::select(options.subtitles, options.police, options.policeCapture);
            if (!policeInitialized || nextMode != policeMode) {
                if (policeMode == police_runtime::Mode::Off && nextMode != police_runtime::Mode::Off) {
                    radio_subtitles::loadPoliceReplies(subtitleFile(L"police-replies.tsv"));
                }
                if (nextMode == police_runtime::Mode::Diagnostics) {
                    radio_subtitles::openMissingDispatchLog(pluginDirectory() / L"self-radio/dispatch-missing.tsv");
                }
                if (nextMode == police_runtime::Mode::Off) police = {};
                if (policeMode == police_runtime::Mode::Off) policeResume = now;
                police_runtime::configure(pluginModule, nextMode);
                policeMode = nextMode;
                policeInitialized = true;
            }
            const bool paused = radio_subtitles::playbackPaused(gameBase, reason);
            const auto wheel = local::updateWheel(gameBase, available, options, local::currentPlayback(), paused);
            wheelPlaying = wheel.tuned;
            wheelActive = wheel.active;
            const auto pause = loading ? local::PlaybackPause::Loading :
                paused ? local::PlaybackPause::Menu : local::PlaybackPause::None;
            local::updateLocalRadio(now, wheel, pause);
            // 等待前台游戏画面稳定，避免提示在加载画面或菜单中消失。
            if (announcePending) {
                if (reason || paused || !gameWindow || gameWindow != GetForegroundWindow() || IsIconic(gameWindow))
                    visibleSince = 0;
                else if (!visibleSince) visibleSince = now;
                else if (now - visibleSince >= 1000) {
                    announceLoaded(options.keys[0]);
                    announcePending = false;
                }
            }
#ifndef RADIO_PUBLIC_BUILD
            local::pollRadioProbe(gameBase, now, wheel.active, paused);
#endif
        }
        const bool inputAllowed=gameWindow && gameWindow==GetForegroundWindow() &&
            !local::settingsOpen() && !radio_subtitles::playbackPaused(gameBase,reason);
        local::pollRadioControls(gameBase,inputAllowed,wheelActive,wheelPlaying);
        const std::string_view block = reason ? reason : "";
        if (block != previousBlock) {
            char message[144]{};
            if (reason) {
                std::snprintf(message, sizeof(message), "[RadioSubtitles] Overlay hidden: %s.", reason);
                logLine(message);
            } else {
                logLine("[RadioSubtitles] Gameplay view restored.");
            }
            previousBlock = block;
        }
        if (reason) {
            resumeAfter = now + RESUME_DELAY_MS;
            if (block == "menu or map") {
                // 菜单期间隐藏已显示的字幕，丢弃待播队列，保留字幕的原到期时间。
                police.discardPending();
            } else {
                police.clear();
            }
        }
        if (reason || now < resumeAfter) {
            radio_subtitles::hideSubtitleWindow();
            displayedTrack = nullptr;
            localTrack.reset();
            displayedCues = {};
            previewUntil = 0;
            nextRead = 0;
            scriptWait(0);
            continue;
        }

        if (now >= nextRead) {
            nextRead = now + READ_INTERVAL_MS;
            if (policeMode != police_runtime::Mode::Off) {
                police.poll(gameBase, now, (std::max)(resumeAfter, policeResume),
                            radio_subtitles::isLocalPlayerWanted(), options.ambient, options.ambientOpacity);
            }
            const bool localAllowed = radio_subtitles::allowLocalCaptions(
                radio_subtitles::vehicleRadioState(), local::STATION_ID);
            const bool tuned = wheelPlaying && localAllowed;
            // 外部收音机或下车续播只输出自电台音频，不显示字幕，也不回退到原版电台字幕。
            const bool suppressNative = wheelActive && localAllowed;
            auto radio = tuned || suppressNative ? radio_subtitles::RadioSnapshot{} : radio_subtitles::readRadioSnapshot();
            // 下车瞬间游戏接口仍可能返回克隆模板的曲目，不能显示成原版歌词。
            if (radio.stationHash == local::STATION_ID) radio = {};
            const auto track = subtitleCatalog.find(radio.trackHash);
            radio.hasSubtitleTrack = track != subtitleCatalog.end() &&
                (track->second.instrumental || !track->second.cues.empty());
            if (radio.hasSubtitleTrack && !tuned) {
                radio.seconds = radio_subtitles::readTrackSeconds(radio);
            }
#ifndef RADIO_PUBLIC_BUILD
            if (!tuned) logRadioChange(radio, previousRadio);
#endif

            auto localPlayback = tuned ? local::currentPlayback() : local::Playback{};
            const auto* playingTrack = radio.seconds && track != subtitleCatalog.end() ? &track->second : nullptr;
            if (tuned) {
                radio.stationHash = local::STATION_ID;
                radio.seconds = static_cast<float>(localPlayback.positionMs) / 1000.0f;
                playingTrack = localPlayback.track.get();
            } else if (playingTrack) {
                using Kind = radio_subtitles::SubtitleKind;
                const auto kind = playingTrack->instrumental ? Kind::Music : playingTrack->cues.front().kind;
                if (!(kind == Kind::Music ? options.music : kind == Kind::Podcast ? options.podcast : options.speech))
                    playingTrack = nullptr;
            }
            if (!options.subtitles) playingTrack = nullptr;
            if (playingTrack != displayedTrack || radio.stationHash != previousRadio.stationHash) {
                // 换台或换节目立刻清掉旧正文与滚动状态。
                panel = {};
                displayedTrack = playingTrack;
                displayedCues = {};
                if (displayedTrack) {
                    if (tuned) {
                        // 维持曲目和标题字符串的生命周期，避免换歌后仍引用后台的旧缓冲。
                        panel.station = localPlayback.stationName.empty() ? local::utf8(options.name) : localPlayback.stationName;
                        panel.headings = {radio_subtitles::layoutText(panel.station.c_str()),
                            radio_subtitles::layoutText(displayedTrack->title.c_str()),
                            radio_subtitles::layoutText(displayedTrack->description.c_str())};
                        panel.titleStartedAt = now;
                    } else {
                        setPanelHeadings(panel, *displayedTrack, radio.stationHash);
                    }
                }
            }

            localTrack = std::move(localPlayback.track);
            if (displayedTrack) {
                const auto cues = radio_subtitles::cueWindowAt(*displayedTrack, *radio.seconds, displayedCues);
                if (cues.current != displayedCues.current || cues.previous != displayedCues.previous ||
                    cues.next != displayedCues.next) {
                    panel.outgoing = panel.metrics(0);
                    const bool sourceOnly=english && !tuned;
                    const std::array rows{cues.previous, cues.current, cues.next};
                    for (std::size_t i = 0; i < rows.size(); ++i) {
                        const auto* cue = rows[i];
                        panel.lines[i]=radio_subtitles::layoutCueText(!cue ? nullptr :
                            sourceOnly ? cue->original.c_str() : cue->text.c_str());
                        panel.originals[i] = radio_subtitles::layoutText(
                            cue && !sourceOnly && !cue->sourceOnly && cue->original!=cue->text ? cue->original.c_str() : nullptr);
                    }
                    // 原本在下方的下一句沿同一列向上进入当前句位置。
                    const bool advance = cues.highlighted && cues.current == displayedCues.next &&
                        previousRadio.seconds && *radio.seconds >= *previousRadio.seconds;
                    panel.rollStartedAt = advance ? now : 0;
                    panel.previousHighlighted = displayedCues.highlighted;
                }
                panel.currentHighlighted = cues.highlighted;
#ifndef RADIO_PUBLIC_BUILD
                if (!tuned && cues.highlighted && (!displayedCues.highlighted || cues.current != displayedCues.current)) {
                    announceCue(*cues.current, radio);
                }
#endif
                displayedCues = cues;
            }
            previousRadio = radio;
        }

        // 播放脚本停止发送帧时，字幕窗口会自行隐藏旧画面。
        const auto policeLines = options.subtitles && options.police ? police.display(now) : radio_subtitles::PoliceDisplay{};
        if (!gameWindow || IsIconic(gameWindow)) {
            radio_subtitles::hideSubtitleWindow();
        } else if (options.subtitles && now < previewUntil) {
            drawPreview(gameWindow,options.police,now,options.radioScale/100.f,options.policeScale/100.f);
        } else if (displayedTrack || policeLines.front().text) {
            radio_subtitles::drawSubtitle(gameWindow, displayedTrack ? panel : emptyPanel, policeLines, now,
                options.radioScale/100.f, options.policeScale/100.f);
        } else {
            radio_subtitles::hideSubtitleWindow();
        }
        scriptWait(0);
    }
}

}

#ifdef RADIO_PUBLIC_BUILD
extern "C" __declspec(dllexport) BOOL WINAPI radioSubtitlesCaptureDisabledV1() { return TRUE; }
#endif

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        pluginModule = module;
        scriptRegister(module, runSubtitles);
        keyboardHandlerRegister(onKeyboard);
    } else if (reason == DLL_PROCESS_DETACH && !reserved) {
        local::releaseSettingsInput();
        keyboardHandlerUnregister(onKeyboard);
        scriptUnregister(module);
    }
    return TRUE;
}
