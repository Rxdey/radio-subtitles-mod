#include "local-runtime.h"
#include "language.h"
#include "local-audio.h"
#include "broadcast-player.h"
#include "native-mixer.h"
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
constexpr ULONGLONG MAX_RETRY_MS = 4000;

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
    bool tuned = false;
    bool paused = true;
    int step = 0;
    std::shared_ptr<const net::Catalog> catalog;
};

Input takeInput() {
    const std::lock_guard lock(state.mutex);
    Input input{state.settings, state.library, state.playing, state.paused, state.skip, state.catalog};
    if (input.options.online) input.step=0;
    else state.skip = 0;
    return input;
}

class Player {
public:
    ~Player() { close(); }
    void releaseOutput() { close(); output_.reset(); }

    Playback tick(const Input& input, ULONGLONG now) {
        const auto& options = input.options;
        const auto& library = *input.library;
        const auto elapsed = now >= last_ && now - last_ <= STALL_MS ? now - last_ : 0;
        last_ = now;
        if (native_ != options.nativeAudio) {
            releaseOutput();
            native_ = options.nativeAudio;
            retryAt_ = 0;
            failed_ = 0;
        }
        if (library_ != input.library || random_ != options.random) {
            close();
            retryAt_ = 0;
            library_ = input.library;
            random_ = options.random;
            order_.reset(library, random_);
            failed_ = 0;
        }
        if (options.enabled && options.online) {
            if (stream_ || mixer_) releaseOutput();
            if (options.clock && !input.paused && !library.songs.empty() && library.root==options.folder)
                order_.advance(library,elapsed);
            if (!input.tuned || input.paused) { broadcast_.stop(); return {}; }
            return broadcast_.tick(input.catalog,options,now);
        }
        broadcast_.stop();
        if (!options.enabled || library.songs.empty() || library.root != options.folder) {
            close();
            return {};
        }
        if (input.step && input.tuned) {
            retryAt_ = 0;
            close();
            order_.step(input.step);
            failed_ = 0;
        }
        if (!input.tuned || input.paused) {
            close();
            if (!input.tuned) failed_ = 0;
            // 切台后只推进虚拟时钟，实际暂停和读档时冻结。
            if (!input.paused && options.clock) order_.advance(library, elapsed);
            return {};
        }
        if (failed_ >= library.songs.size() || now < retryAt_) return {};
        const auto& song = library.songs[order_.current()];
        try {
            if (!stream_ && !mixer_) {
                if (!fs::is_directory(library.root)) {
                    failed_ = library.songs.size();
                    logError("Music directory offline", library.root);
                    notify(radio_ui::pick(L"自电台目录不可用，请检查路径", L"Music folder unavailable. Check the path."));
                    return {};
                }
                if (native_) {
                    mixer_ = std::make_unique<MixerStream>(song, order_.offsetMs);
                    mixer_->update(options.volume);
                    bindNativeStream(mixer_.get());
                } else {
                    if (!output_) output_ = openOutput();
                    stream_ = std::make_unique<AudioStream>(song, order_.offsetMs, options.volume, output_);
                }
                if (retryAt_) logError("Output restored at " + std::to_string(order_.offsetMs) + " ms");
                retryAt_ = 0;
                retryMs_ = 250;
#ifndef RADIO_PUBLIC_BUILD
                logError("Playing at " + std::to_string(order_.offsetMs) + " ms", song.file);
#endif
            }
            const int position = native_ ? mixer_->update(options.volume) : stream_->update(options.volume);
            if (position < 0) {
                close();
                order_.step(1);
                failed_ = 0;
                return {};
            }
            if (position > order_.offsetMs) failed_ = 0;
            order_.offsetMs = position;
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
        } catch (const OutputError& error) {
            // 设备不可用和解码失败分开处理，保留同一首歌与最后成功输出的位置。
            close();
            output_.reset();
            if (!retryAt_) notify(radio_ui::pick(L"自电台正在重新连接音频设备", L"Reconnecting audio device"));
            logError(std::string(error.what()) + ", retry same track in " + std::to_string(retryMs_) + " ms");
            retryAt_ = GetTickCount64() + retryMs_;
            retryMs_ = (std::min)(MAX_RETRY_MS, retryMs_ * 2);
            return {};
        } catch (const std::exception& error) {
            logError(error.what(), song.file);
            close();
            order_.step(1);
            if (++failed_ >= library.songs.size()) notify(radio_ui::pick(L"没有可播放的音乐，请检查文件后重新扫描", L"No playable tracks. Check files and rescan."));
            return {};
        }
    }

private:
    void close() {
        if (mixer_) {
            // 等正在使用旧曲目的混音回调退出，再释放解码器。
            unbindNativeStream(mixer_.get());
            // 解绑后再取最后一次实际消费的位置，不能把已解码但尚未播放的帧算进去。
            order_.offsetMs = mixer_->positionMs();
#ifndef RADIO_PUBLIC_BUILD
            logError("Native checkpoint track=" + std::to_string(order_.current()) +
                     " offsetMs=" + std::to_string(order_.offsetMs));
#endif
            mixer_.reset();
        }
        stream_.reset();
        track_.reset();
    }

    std::shared_ptr<const Library> library_;
    std::shared_ptr<const SubtitleTrack> track_;
    std::shared_ptr<AudioOutput> output_;
    std::unique_ptr<AudioStream> stream_;
    std::unique_ptr<MixerStream> mixer_;
    bool native_ = false;
    ULONGLONG retryAt_ = 0;
    ULONGLONG retryMs_ = 250;
    Playlist order_;
    BroadcastPlayer broadcast_;
    Settings labels_;
    ULONGLONG last_ = 0;
    std::size_t failed_ = 0;
    bool random_ = true;
};

void runPlayer() {
    MediaRuntime media;
    // 暂停时间较长时允许工作线程退出，保留当前歌单和曲目进度。
    static std::unique_ptr<Player> suspended;
    auto active = std::move(suspended);
    if (!active) active = std::make_unique<Player>();
    auto& player = *active;
    for (;;) {
        const auto now = GetTickCount64();
        const auto heartbeat = state.heartbeat.load();
        const auto age = now > heartbeat ? now - heartbeat : 0;
        if (age > IDLE_MS) {
            auto paused = takeInput();
            paused.paused = true;
            player.tick(paused, now);
            player.releaseOutput();
            suspended = std::move(active);
            break;
        }
        auto input = takeInput();
        if (age > STALL_MS) input.paused = true;
        auto playback = player.tick(input, now);
        {
            const std::lock_guard lock(state.mutex);
            state.playback = std::move(playback);
        }
        Sleep(input.tuned && !input.paused ? 12 : 50);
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

void updateLocalRadio(ULONGLONG now, WheelPlayback wheel, bool paused) {
    state.heartbeat = now;
    int channelStep = 0;
    std::wstring toast;
    {
        const std::lock_guard lock(state.mutex);
        state.paused = paused;
        state.playing = wheel.decode;
        state.tuned = wheel.tuned;
        if (state.settings.online) channelStep = std::exchange(state.skip,0);
        if (!state.audioRunning && !state.audioFailed && state.settings.enabled &&
            (state.settings.online ? wheel.decode : !state.library->songs.empty())) {
            state.audioRunning = startWorker(audioThread);
        }
        if (!paused) toast.swap(state.toast);
    }
    if (channelStep && wheel.tuned) {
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
