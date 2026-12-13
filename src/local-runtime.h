#pragma once

#include "self-radio.h"
#include <mutex>

namespace radio_subtitles::local {

constexpr std::uint32_t STATION_ID = 0xA0D15E1F;

struct Playback {
    std::shared_ptr<const SubtitleTrack> track;
    int positionMs = 0;
};

struct Runtime {
    fs::path dir;
    std::mutex mutex;
    Settings settings;
    std::shared_ptr<const Library> library = std::make_shared<Library>();
    Progress progress;
    std::wstring status;
    std::wstring toast;
    bool ready = false;
    bool scanning = false;
    bool rebuild = false;
    bool playing = false;
    bool tuned = false;
    bool paused = true;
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
struct WheelPlayback { bool tuned; bool decode; };
void updateLocalRadio(ULONGLONG now, WheelPlayback wheel, bool paused);
bool onLocalKey(DWORD key, bool alt);
Settings currentSettings();
Playback currentPlayback();
void beginScan(bool rebuild);
bool startWorker(LPTHREAD_START_ROUTINE entry);
WheelPlayback updateWheel(std::uintptr_t game, bool enabled, const Settings& settings, const Playback& playback, bool paused);

}
