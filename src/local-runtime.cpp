#include "local-runtime.h"
#include "language.h"
#include "local-audio.h"
#include "broadcast-player.h"
#include "local-stream.h"
#include "settings-hud.h"
#include "hotkeys.h"
#include "vicehook-api.h"

#include <algorithm>
#include <stdexcept>

namespace radio_subtitles::local {

Runtime state;

namespace {

// 后台限帧可能让脚本回调间隔超过半秒，预留两帧 1 FPS 的余量，仍防止脚本退出后持续播放。
constexpr ULONGLONG STALL_MS = 2200;
constexpr ULONGLONG IDLE_MS = 8000;

void notify(std::wstring message) {
    const std::lock_guard lock(state.mutex);
    state.toast = message;
    state.status = std::move(message);
}

DWORD WINAPI scanThread(void* module) {
    try {
        MediaRuntime media;
        std::shared_ptr<const Library> previous;
        Settings options;
        {
            const std::lock_guard lock(state.mutex);
            previous = state.library;
            options = state.settings;
        }
        const Library empty;
        const auto report = [](const Progress& progress) {
            const std::lock_guard lock(state.mutex);
            state.progress = progress;
        };
        auto next = std::make_shared<Library>(scanLibrary(state.dir, options,
            state.rebuild ? empty : *previous, state.cancel, report));
        const std::lock_guard lock(state.mutex);
        state.library = next;
        state.audioFailed = false;
        state.status = radio_ui::pick(L"扫描完成 · ", L"Scan done · ") + std::to_wstring(next->songs.size()) + radio_ui::pick(L" 首歌曲 · ", L" songs · ") +
            std::to_wstring(next->withLyrics) + radio_ui::pick(L" 首匹配歌词 · 跳过 ", L" with lyrics · Skipped ") + std::to_wstring(state.progress.errors) + radio_ui::pick(L" 首", L" songs");
        state.toast = state.status;
        logError(utf8(state.status));
    } catch (const std::exception& error) {
        logError(error.what());
        notify(state.cancel ? radio_ui::pick(L"扫描已取消，已保留原索引", L"Scan canceled. Previous index kept.") : radio_ui::pick(L"扫描失败，已保留原索引。请检查目录和日志", L"Scan failed. Previous index kept. Check the log."));
    }
    {
        const std::lock_guard lock(state.mutex);
        state.scanning = false;
    }
    FreeLibraryAndExitThread(static_cast<HMODULE>(module), 0);
}

struct Input {
    Settings options;
    std::shared_ptr<const Library> library;
    bool decode = false;
    PlaybackPause pause = PlaybackPause::Loading;
    int step = 0;
    std::shared_ptr<const net::Catalog> catalog;
};

Input takeInput() {
    const std::lock_guard lock(state.mutex);
    Input input{state.settings, state.library, state.playing, state.pause, state.skip, state.catalog};
    if (input.options.online) input.step=0;
    else state.skip = 0;
    return input;
}

// 工作线程重启时只复用曲库和歌单，不跨线程保存解码器或直播连接。
struct Schedule {
    std::shared_ptr<const Library> library;
    Playlist order;
    bool random = true;
};

bool cancelLocalSeek() {
    if (GetTickCount64() > state.heartbeat.load() + STALL_MS) return true;
    const std::lock_guard lock(state.mutex);
    return state.skip != 0 || !state.settings.enabled || state.settings.online ||
        state.pause == PlaybackPause::Loading || (state.pause == PlaybackPause::None && !state.playing);
}

class Player {
public:
    explicit Player(Schedule& schedule) : schedule_(schedule) {}
    ~Player() { stream_.close(schedule_.order.offsetMs); }

    Playback tick(const Input& input, ULONGLONG now) {
        const auto& options = input.options;
        const auto& library = *input.library;
        const bool paused = input.pause != PlaybackPause::None;
        const auto elapsed = last_ && now >= last_ && now - last_ <= STALL_MS ? now - last_ : 0;
        last_ = paused ? 0 : now;
        auto& order = schedule_.order;
        if (schedule_.library != input.library || schedule_.random != options.random) {
            close();
            order.reset(library, options.random);
            schedule_.library = input.library;
            schedule_.random = options.random;
            failed_ = 0;
        }
        if (options.enabled && options.online) {
            if (stream_.open()) close();
            if (options.clock && !paused && !library.songs.empty() && library.root==options.folder)
                order.advance(library,elapsed);
            if (!input.decode || paused) { broadcast_.stop(); return {}; }
            return broadcast_.tick(input.catalog,options,now);
        }
        broadcast_.stop();
        if (!options.enabled || library.songs.empty() || library.root != options.folder) {
            close();
            return {};
        }
        // 暂停会让轮盘暂时撤销解码请求，不能据此认定切台或丢弃缓冲区。
        if (paused) {
            if (input.pause == PlaybackPause::Loading) close();
            else stream_.pause(order.offsetMs);
            return {};
        }
        if (!input.decode) {
            close();
            failed_ = 0;
            if (options.clock) order.advance(library, elapsed);
            return {};
        }
        if (input.step) {
            close();
            order.step(input.step);
            failed_ = 0;
        }
        if (failed_ >= library.songs.size()) return {};
        const auto& song = library.songs[order.current()];
        try {
            const bool opening = !stream_.open();
            if (opening && !fs::is_directory(library.root)) {
                failed_ = library.songs.size();
                logError("Music directory offline", library.root);
                notify(radio_ui::pick(L"自电台目录不可用，请检查路径", L"Music folder unavailable. Check the path."));
                return {};
            }
            const int position = stream_.play(song, order.offsetMs, options.volume, cancelLocalSeek);
#ifndef RADIO_PUBLIC_BUILD
            if (opening) logError("Playing at " + std::to_string(order.offsetMs) + " ms", song.file);
#endif
            if (position < 0) {
                close();
                order.step(1);
                failed_ = 0;
                return {};
            }
            if (position > order.offsetMs) failed_ = 0;
            order.offsetMs = position;
            if (!track_ || labels_.useFilename != options.useFilename ||
                labels_.replaceUnderscore != options.replaceUnderscore || labels_.quality != options.quality ||
                labels_.localLyrics != options.localLyrics || labels_.subtitles != options.subtitles ||
                labels_.name != options.name) {
                auto track = std::make_shared<SubtitleTrack>();
                auto displaySong = song;
                // 已按文件名建立的缓存也能随时切回标签模式，只读取当前歌曲。
                if (!options.useFilename && !displaySong.tagsRead) {
                    try {
                        readTags(displaySong);
                    } catch (const std::exception& error) {
                        logError(error.what(), song.file);
                    }
                }
                auto [title, artist] = songLabels(displaySong, options);
                track->title = utf8(title);
                track->description = utf8(artist);
                if (options.localLyrics && options.subtitles) track->cues = loadLyrics(song.lyrics, song.durationMs);
                labels_ = options;
                track_ = std::move(track);
            }
            return {track_, position};
        } catch (const SeekCancelled&) {
            // 定位中收到新指令，保留进度，由下一轮按最新输入处理切歌或切台。
            logError("Cancelled local seek at " + std::to_string(order.offsetMs) + " ms", song.file);
            return {};
        } catch (const std::exception& error) {
            logError(error.what(), song.file);
            close();
            order.step(1);
            if (++failed_ >= library.songs.size()) notify(radio_ui::pick(L"没有可播放的音乐，请检查文件后重新扫描", L"No playable tracks. Check files and rescan."));
            return {};
        }
    }

private:
    void close() {
        if (stream_.open()) {
            auto& order = schedule_.order;
            stream_.close(order.offsetMs);
#ifndef RADIO_PUBLIC_BUILD
            logError("Native checkpoint track=" + std::to_string(order.current()) +
                     " offsetMs=" + std::to_string(order.offsetMs));
#endif
        }
        track_.reset();
    }

    Schedule& schedule_;
    std::shared_ptr<const SubtitleTrack> track_;
    LocalStream stream_;
    BroadcastPlayer broadcast_;
    Settings labels_;
    ULONGLONG last_ = 0;
    std::size_t failed_ = 0;
};

void runPlayer() {
    static Schedule schedule;
    MediaRuntime media;
    // 栈上播放器先于 MediaRuntime 析构，正常退出和异常展开都在原线程释放音频资源。
    Player player(schedule);
    for (;;) {
        const auto now = GetTickCount64();
        const auto heartbeat = state.heartbeat.load();
        const auto age = now > heartbeat ? now - heartbeat : 0;
        if (age > IDLE_MS) break;
        auto input = takeInput();
        if (age > STALL_MS && input.pause == PlaybackPause::None) input.pause = PlaybackPause::Menu;
        auto playback = player.tick(input, now);
        {
            const std::lock_guard lock(state.mutex);
            state.playback = std::move(playback);
        }
        Sleep(input.decode && input.pause == PlaybackPause::None ? 12 : 50);
    }
}

DWORD WINAPI audioThread(void* module) {
    try {
        runPlayer();
    } catch (const std::exception& error) {
        logError(error.what());
        notify(radio_ui::pick(L"音频服务启动失败，请查看 ViceHook.log", L"Audio startup failed. See ViceHook.log"));
        const std::lock_guard lock(state.mutex);
        state.audioFailed = true;
    }
    {
        const std::lock_guard lock(state.mutex);
        state.audioRunning = false;
        state.playback = {};
    }
    FreeLibraryAndExitThread(static_cast<HMODULE>(module), 0);
}

}

bool startWorker(LPTHREAD_START_ROUTINE entry) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&state), &module)) {
        logError("Unable to retain ASI for worker");
        return false;
    }
    const auto handle = CreateThread(nullptr, 0, entry, module, 0, nullptr);
    if (!handle) {
        FreeLibrary(module);
        logError("Unable to create worker");
        return false;
    }
    CloseHandle(handle);
    return true;
}

void beginScan(bool rebuild) {
    const std::lock_guard lock(state.mutex);
    if (state.scanning || !state.ready) return;
    state.cancel = false;
    state.rebuild = rebuild;
    state.progress = {};
    state.scanning = startWorker(scanThread);
    state.status = state.scanning ? radio_ui::pick(L"正在查找音乐文件…", L"Looking for music…") : radio_ui::pick(L"无法启动扫描线程", L"Could not start scan");
}

void startLocalRadio(const fs::path& dir) {
    const std::lock_guard lock(state.mutex);
    state.dir = dir;
    try {
        state.settings = loadSettings(dir, true);
        radio_ui::english=state.settings.english;
    } catch (const std::exception& error) {
        logError(error.what());
        state.toast = state.status = radio_ui::pick(L"配置无效，已使用默认值，请检查 ViceHook.log", L"Invalid settings. Using defaults. See ViceHook.log");
    }
    try {
        if (!fs::exists(dir / CONFIG_FILE) && state.status.empty()) saveSettings(dir, state.settings);
    } catch (const std::exception& error) {
        logError(error.what(), dir / CONFIG_FILE);
        state.toast = radio_ui::pick(L"无法保存新配置，请检查目录权限", L"Cannot save settings. Check folder permissions.");
    }
    logError("Settings shortcut: " + hotkeyText(state.settings.keys[0]));
    try {
        state.library = std::make_shared<Library>(readLibrary(dir));
    } catch (const std::exception& error) {
        logError(error.what());
        state.toast = state.status = radio_ui::pick(L"音乐索引损坏，请打开电台设置重建索引", L"Invalid music index. Rebuild it in Local music.");
    }
    try {
        state.catalog = std::make_shared<net::Catalog>(net::readCatalog(dir / "self-radio"));
        if (state.catalog->skipped) state.toast = radio_ui::pick(L"已跳过无效频道，请查看日志", L"Skipped invalid stations. See log.");
    } catch (const std::exception& error) {
        logError(error.what());
        state.toast = radio_ui::pick(L"网络电台配置无效，请检查后重新载入", L"Invalid station settings. Check and reload.");
    }
    state.ready = true;
    logError("Settings ready, cached songs=" + std::to_string(state.library->songs.size()));
}

void updateLocalRadio(ULONGLONG now, WheelPlayback wheel, PlaybackPause pause) {
    state.heartbeat = now;
    int channelStep = 0;
    std::wstring toast;
    {
        const std::lock_guard lock(state.mutex);
        state.pause = pause;
        state.playing = wheel.decode;
        state.tuned = wheel.active;
        if (state.settings.online) channelStep = std::exchange(state.skip,0);
        if (!state.audioRunning && !state.audioFailed && state.settings.enabled &&
            (state.settings.online ? wheel.decode : !state.library->songs.empty())) {
            state.audioRunning = startWorker(audioThread);
        }
        if (pause == PlaybackPause::None) toast.swap(state.toast);
    }
    if (channelStep && wheel.active) {
        try { stepStation(channelStep); }
        catch (const std::exception& e) { logError(e.what()); toast=radio_ui::pick(L"无法切换频道", L"Could not switch station"); }
    }
    if (!toast.empty()) showNotification(utf8(toast).c_str());
}

Settings currentSettings() {
    const std::lock_guard lock(state.mutex);
    return state.settings;
}

Playback currentPlayback() {
    const std::lock_guard lock(state.mutex);
    return state.playback;
}

bool onLocalKey(DWORD key, bool alt) {
    const auto ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    const auto shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    alt = alt || (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    const WORD modifiers = (ctrl ? 2 : 0) | (shift ? 1 : 0) | (alt ? 4 : 0);
    if (captureSettingsKey(key, modifiers)) return true;
    const std::lock_guard lock(state.mutex);
    if (!state.ready || !modifiers || key > 255 ||
        GetTickCount64() > state.heartbeat.load() + 1500) return false;
    const auto combo = static_cast<WORD>((modifiers << 8) | key);
    const auto& keys = state.settings.keys;
    const auto matches = [combo](WORD value) { return (value & 0x07FF) == combo; };
    if (matches(keys[0])) state.togglePanel = true;
    else if (state.tuned && matches(keys[1])) state.skip = -1;
    else if (state.tuned && matches(keys[2])) state.skip = 1;
    else return false;
    return true;
}

}
