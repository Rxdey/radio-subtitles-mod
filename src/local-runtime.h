#pragma once

#include "self-radio.h"
#include "network-radio.h"
#include "station-volumes.h"
#include <mutex>

namespace radio_subtitles::local {

constexpr std::uint32_t STATION_ID = 0xA0D15E1F;

struct Playback {
    std::shared_ptr<const SubtitleTrack> track;
    int positionMs = 0;
    std::string stationName{};
};

// 菜单暂停保留本地解码器，读档和场景过渡只保留歌单进度。
enum class PlaybackPause { None, Menu, Loading };

struct Runtime {
    fs::path dir;
    std::mutex mutex;
    Settings settings;
    std::shared_ptr<const net::Catalog> catalog = std::make_shared<net::Catalog>();
    net::StationVolumes stationVolumes;
    std::wstring streamStatus;
    std::shared_ptr<const Library> library = std::make_shared<Library>();
    Progress progress;
    std::wstring status;
    std::wstring toast;
    bool ready = false;
    bool scanning = false;
    bool rebuild = false;
    bool playing = false;
    bool tuned = false;
    PlaybackPause pause = PlaybackPause::Loading;
    bool audioRunning = false;
    bool audioFailed = false;
    std::atomic<bool> panelRunning{false};
    bool togglePanel = false;
    int skip = 0;
    Playback playback;
    std::atomic<bool> cancel{false};
    std::atomic<ULONGLONG> heartbeat{0};
};

extern Runtime state;

void startLocalRadio(const fs::path& dir);
// tuned 仅表示玩家自己的电台选中自电台（用于字幕）；active 表示任一收音机正在播放自电台（用于切台控制）。
struct WheelPlayback { bool tuned; bool decode; bool active; };
void updateLocalRadio(ULONGLONG now, WheelPlayback wheel, PlaybackPause pause);
bool onLocalKey(DWORD key, bool alt);
Settings currentSettings();
Playback currentPlayback();
void beginScan(bool rebuild);
void reloadStations();
void switchSource();
void stepStation(int step);
void pollRadioControls(std::uintptr_t game, bool allowed, bool active, bool playerTuned);
void changeBroadcastFeed(void* stream, BOOL (WINAPI* pull)(void*, unsigned, float*, float*, unsigned*) noexcept);
bool startWorker(LPTHREAD_START_ROUTINE entry);
WheelPlayback updateWheel(std::uintptr_t game, bool enabled, const Settings& settings, const Playback& playback, bool paused);

}
