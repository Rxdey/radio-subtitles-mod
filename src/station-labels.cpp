#include "native-mixer.h"
#include "radio-logo.h"
#include "wheel-song-keys.h"
#include "vicehook-api.h"

#include <MinHook.h>
#include <Psapi.h>
#include <algorithm>
#include <cstring>
#include <cstdio>

namespace radio_subtitles::local {
namespace {

constexpr std::uintptr_t RADIO_MANAGER = 0x0AB5CDF8;
constexpr std::uintptr_t LOOKUP = 0x4FFE10;
constexpr std::uintptr_t TITLE = 0x4C0BBD0;
constexpr std::uintptr_t ARTIST = 0x4C0BD00;
std::atomic<WheelSongKeys> songKeys{WheelSongKeys{}};

struct GameText {
    std::uintptr_t type;
    const void* value;
};
using Resolve = GameText* (WINAPI*)(unsigned, unsigned);
using SongField = unsigned (WINAPI*)(const void*);
Resolve originalResolve{};
SongField originalTitle{}, originalArtist{};
std::atomic<bool> playing{};
using StationForEntity = void (WINAPI*)(unsigned*, const void*);
StationForEntity stationForEntity{};
std::atomic<std::uintptr_t> textType{};
std::atomic<bool> wideText{};
std::atomic<std::uintptr_t> base{};
std::atomic<ULONGLONG> alive{}, queriedAt{};
std::atomic<GameText*> labels[3]{};

struct Label {
    GameText text{};
    std::array<char, 2048> data{};
};

void observeText(const GameText* result) {
    GameText sample{};
    if (!ReadProcessMemory(GetCurrentProcess(), result, &sample, sizeof(sample), nullptr) ||
        sample.type < base || sample.type >= base + 0x10000000 || !sample.value) return;
    BYTE data[12]{};
    if (!ReadProcessMemory(GetCurrentProcess(), sample.value, data, sizeof(data), nullptr) || data[0] < 32) return;
    if (!data[1] && (data[2] < 32 || data[3])) return;
    wideText = !data[1];
    textType = sample.type;
}

GameText* WINAPI resolve(unsigned dictionary, unsigned key) {
    const auto index = WheelSongKeys::field(key);
    if (key == STATION_ID || index) {
        if (auto* label = labels[index].load()) return label;
    }
    auto* result = originalResolve(dictionary, key);
    if (result && !textType.load()) observeText(result);
    return result;
}

bool showSong(const void* handle) {
    if (!playing.load() || GetTickCount64() >= alive.load() + 1000 || !stationForEntity || !handle) return false;
    // 查发声实体所属电台，避免把正在播放的自定义歌名显示在附近其他车辆上。
    unsigned hash{};
    stationForEntity(&hash, handle);
    return hash == STATION_ID;
}

unsigned WINAPI title(const void* handle) {
    if (!showSong(handle)) return originalTitle(handle);
    queriedAt=GetTickCount64();
    return labels[1].load() ? songKeys.load().title() : 0;
}

unsigned WINAPI artist(const void* handle) {
    if (!showSong(handle)) return originalArtist(handle);
    return labels[2].load() ? songKeys.load().artist() : 0;
}

bool updateLabel(int index, const std::wstring& text) {
    // 游戏可能在另一线程完成上一帧，发布后保留前几代缓冲。
    static std::array<std::array<Label, 16>, 3> slots{};
    static std::array<unsigned, 3> cursor{};
    static std::array<std::wstring, 3> previous{};
    if (previous[index] == text || !textType.load()) return false;
    previous[index] = text;
    if (text.empty()) {
        labels[index] = nullptr;
        return true;
    }
    auto& slot = slots[index][cursor[index]++ % slots[index].size()];
    auto shortText = text.substr(0, 450);
    if (shortText.back() >= 0xD800 && shortText.back() <= 0xDBFF) shortText.pop_back();
    slot.data.fill(0);
    if (wideText.load()) {
        std::memcpy(slot.data.data(), shortText.data(), shortText.size() * sizeof(wchar_t));
    } else {
        auto bytes = utf8(shortText);
        std::memcpy(slot.data.data(), bytes.data(), bytes.size());
    }
    slot.text = {textType.load(), slot.data.data()};
    labels[index] = &slot.text;
    return true;
}

template<std::size_t N>
bool entryMatches(std::uintptr_t address, const BYTE (&expected)[N]) {
    BYTE actual[N]{};
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address), actual, N, nullptr) &&
        std::equal(std::begin(expected), std::end(expected), actual);
}

}

bool prepareWheelLabels(std::uintptr_t game) {
    // 仅接受已验证的 1.0.2.1 文字接口。其他版本或同一位置已有模组时停止接入。
    constexpr BYTE TEXT_ENTRY[]{0x56,0x48,0x83,0xEC,0x20,0x89,0xC8,0xF7,0xD0,0xA9,0xFF,0xFF,0x3F,0x00};
    constexpr BYTE SONG_ENTRY[]{0x56,0x48,0x83,0xEC,0x50,0x48,0x8B,0x01,0x48,0x8B,0x49,0x08,0x48,0x89,0x44,0x24,0x28};
    if (getGameVersion() != 1794606036 || !entryMatches(game + LOOKUP, TEXT_ENTRY) ||
        !entryMatches(game + TITLE, SONG_ENTRY) || !entryMatches(game + ARTIST, SONG_ENTRY)) return false;
    HMODULE module{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(&base), &module)) return false;
    constexpr BYTE ENTITY_ENTRY[]{0x56,0x57,0x48,0x83,0xec,0x58,0x48,0x89,0xce,0x48,0x8b,0x02};
    if (entryMatches(game + 0x4c08790, ENTITY_ENTRY))
        stationForEntity = reinterpret_cast<StationForEntity>(game + 0x4c08790);
    else logError("Station lookup unavailable, retaining game text");
    base = game;
    // 开发版的警用语音观察器可能已先初始化同一份 MinHook。
    const auto init = MH_Initialize();
    if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) return false;
    if (MH_CreateHook(reinterpret_cast<void*>(game + LOOKUP), reinterpret_cast<void*>(resolve),
            reinterpret_cast<void**>(&originalResolve)) != MH_OK ||
        MH_CreateHook(reinterpret_cast<void*>(game + TITLE), reinterpret_cast<void*>(title),
            reinterpret_cast<void**>(&originalTitle)) != MH_OK ||
        MH_CreateHook(reinterpret_cast<void*>(game + ARTIST), reinterpret_cast<void*>(artist),
            reinterpret_cast<void**>(&originalArtist)) != MH_OK || MH_EnableHook(MH_ALL_HOOKS) != MH_OK) {
        if (init == MH_OK) MH_Uninitialize();
        return false;
    }
    return true;
}

static bool setWheelLabels(const wchar_t* name, const char* song, const char* singer, bool active) {
    alive = GetTickCount64();
    updateLabel(0, name);
    // 切歌和重载期间有几帧拿不到歌曲，等元数据就绪再发布，避免空帧消耗一次键切换。
    if (!active || (!*song && !*singer)) {
        playing = false;
        return false;
    }
    const bool titleChanged = updateLabel(1, wide(song));
    const bool artistChanged = updateLabel(2, wide(singer));
    const bool changed = titleChanged || artistChanged;
    if (changed) songKeys.store(WheelSongKeys{!songKeys.load().alternate});
    const bool wasPlaying = playing.exchange(true);
    return changed || !wasPlaying;
}

WheelResult syncOutput(std::uintptr_t game, std::uintptr_t manager, bool enabled,
                       bool unlockClub, NativeTarget& target) {
    // 隐藏台只控制可见性，不参与自电台的音频路由。
    const auto club = syncClub(manager, unlockClub);
    static auto lastClub = WheelResult::Disabled;
    if (lastClub != club) {
        lastClub = club;
        logError("Thrillbilly visibility: " + std::to_string(static_cast<int>(club)));
    }
    if (enabled && !prepareNativeMixer(game)) {
        setNativeStationSource(0, 0, 0, 0xffff);
        return WheelResult::Disabled;
    }
    const auto result = syncWheel(manager, enabled, &target);
    NativeTarget self{};
    if (enabled && nativeSelfStation(self))
        setNativeStationSource(self.manager, self.station, self.asset, self.sound);
    else
        setNativeStationSource(0, 0, 0, 0xffff);
    return result;
}

WheelResult driveWheel(std::uintptr_t game, bool enabled, const wchar_t* name, const char* song,
                       const char* singer, bool paused, bool unlockClub = false) {
    static bool attempted = false;
    static bool ready = false;
    if (!attempted && (enabled || unlockClub)) {
        attempted = true;
        ready = prepareWheelLabels(game);
        logError(ready ? "Wheel labels ready" : "Incompatible game or existing station mod");
    }
    std::uintptr_t manager{};
    NativeTarget target{};
    auto status = WheelResult::Disabled;
    if (ready) {
        status = ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(game + RADIO_MANAGER),
            &manager, sizeof(manager), nullptr) ? syncOutput(game, manager, enabled, unlockClub, target)
                                                : WheelResult::Waiting;
    }
    static VehiclePlayback vehiclePlayback;
    if (enabled && (target.station || vehiclePlayback.previous.station ||
                    status == WheelResult::Available || status == WheelResult::Selected)) {
        const auto snapshot = vehicleRadioState();
        [[maybe_unused]] const auto raw = status;
        status = vehiclePlayback.follow(manager, status, target, snapshot, GetTickCount64());
#ifndef RADIO_PUBLIC_BUILD
        // 仅记录变化，不向日志写入实体句柄。
        static VehicleSnapshot last{};
        static bool wasVehicleOnly{};
        if (last.vehicle != snapshot.vehicle || last.index != snapshot.index ||
            last.stationHash != snapshot.stationHash || wasVehicleOnly != target.vehicleOnly) {
            char details[192]{};
            std::snprintf(details, sizeof(details),
                "Vehicle changed=%d state=%u index=%u station=%08X wheel=%u vehicleOnly=%d sound=%04X voice=%08X",
                last.vehicle != snapshot.vehicle, unsigned(snapshot.state), snapshot.index, snapshot.stationHash,
                unsigned(raw), int(target.vehicleOnly), unsigned(target.sound), target.voice);
            logError(details);
            last = snapshot;
            wasVehicleOnly = target.vehicleOnly;
        }
#endif
    } else {
        vehiclePlayback = {};
    }
    routeNativeAudio(game, status, target, paused);
    // 公寓等第三方收音机和车外续播播放克隆电台时，同样启用游戏内曲名标签。
    const bool worldPlaying = enabled && recentNativeFrame(GetTickCount64()) &&
        (status == WheelResult::Available || status == WheelResult::Selected || status == WheelResult::Exterior);
    if (ready && setWheelLabels(name, song, singer, enabled && (status == WheelResult::Playing || worldPlaying))) {
        if (!refreshWheelSong(manager) && status == WheelResult::Playing)
            logError("Wheel song refresh skipped: station changed or unavailable");
    }
    return status;
}

// Insert 重载后，轮盘对象和文字回调仍归最初的模块持有，只通过稳定的 C 接口更新。
extern "C" __declspec(dllexport) int WINAPI selfRadioNativeWheelV1(std::uintptr_t game, BOOL enabled,
    const wchar_t* name, const char* song, const char* singer) {
    return static_cast<int>(driveWheel(game, enabled != FALSE, name, song, singer, false));
}

namespace {

using WheelApi = decltype(&selfRadioNativeWheelV1);
struct WheelOwner {
    RadioBridge bridge;
    WheelApi legacy{};
};

void WINAPI observeScene(ULONGLONG now, BOOL loading, BOOL gameplay) {
    observeLogoScene(now, loading != FALSE, gameplay != FALSE);
}

int WINAPI tickWheel(std::uintptr_t game, BOOL enabled, const wchar_t* name, const char* song,
        const char* singer, BOOL, BOOL paused, BOOL club, const wchar_t* logo,
        BOOL* recent, const wchar_t** status) {
    try {
        const auto result = driveWheel(game, enabled != FALSE, name, song, singer,
            paused != FALSE, club != FALSE);
        if (base == game && result != WheelResult::Waiting && result != WheelResult::Incompatible) {
            std::uintptr_t manager{};
            if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(game + RADIO_MANAGER),
                                  &manager, sizeof(manager), nullptr)) {
                updateRadioLogo(game, manager, logo);
            }
        }
        *recent = recentNativeFrame(GetTickCount64());
        *status = nativeAudioStatus();
        return static_cast<int>(result);
    } catch (const std::exception& error) {
        logError(error.what());
        return static_cast<int>(WheelResult::Disabled);
    }
}

}

// 只有持有轮盘的驻留模块能授予新的混音会话。保留 V1 供旧版模块重载衔接。
extern "C" __declspec(dllexport) BOOL WINAPI selfRadioAttachV2(RadioBridge* out, unsigned bytes, unsigned frames) {
    if (!out || bytes != sizeof(RadioBridge) || frames != MIX_FRAMES || !base.load()) return FALSE;
    *out = {takeNativeFeed(), changeNativeFeed, tickWheel, observeScene};
    return TRUE;
}

namespace {

WheelOwner findOwner() {
    HMODULE self{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&base), &self);
    std::array<HMODULE, 1024> modules{};
    DWORD bytes = 0;
    if (EnumProcessModules(GetCurrentProcess(), modules.data(), sizeof(modules), &bytes)) {
        for (std::size_t i = 0; i < std::min<std::size_t>(modules.size(), bytes / sizeof(HMODULE)); ++i) {
            if (modules[i] == self) continue;
            auto resident = reinterpret_cast<BOOL (WINAPI*)()>(GetProcAddress(modules[i], "selfRadioWheelResidentV1"));
            if (!resident || !resident()) continue;
            const auto attach = reinterpret_cast<decltype(&selfRadioAttachV2)>(
                GetProcAddress(modules[i], "selfRadioAttachV2"));
            RadioBridge bridge{};
            if (attach && attach(&bridge, sizeof(bridge), MIX_FRAMES)) {
                logError("Reattached to resident wheel and mixer, session=" + std::to_string(bridge.generation));
                return {bridge, nullptr};
            }
            auto tick = reinterpret_cast<WheelApi>(GetProcAddress(modules[i], "selfRadioNativeWheelV1"));
            if (tick) {
                logError("Legacy wheel resident: restart game once to enable native audio after reload");
                return {{}, tick};
            }
        }
    } else {
        logError("Unable to enumerate resident wheel modules: " + std::to_string(GetLastError()));
    }
    return {{0, changeNativeFeed, tickWheel, observeScene}, nullptr};
}

const WheelOwner& wheelOwner() {
    static const auto owner = findOwner();
    return owner;
}

}

extern "C" __declspec(dllexport) BOOL WINAPI selfRadioWheelResidentV1() {
    return base.load() != 0;
}

void observeWheelScene(ULONGLONG now, bool loading, bool gameplay) {
    if (const auto scene = wheelOwner().bridge.scene) scene(now, loading, gameplay);
}

extern "C" __declspec(dllexport) ULONGLONG WINAPI selfRadioLastTitleQuery() {
    return queriedAt.load();
}

bool recentStationQuery() {
    static const auto query=[]()->decltype(&selfRadioLastTitleQuery) {
        const auto& owner=wheelOwner();
        if (!owner.bridge.generation) return selfRadioLastTitleQuery;
        HMODULE module{};
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(owner.bridge.tick),&module)) return nullptr;
        return reinterpret_cast<decltype(&selfRadioLastTitleQuery)>(GetProcAddress(module,"selfRadioLastTitleQuery"));
    }();
    return query && GetTickCount64()-query()<350;
}

void changeBroadcastFeed(void* stream, PullAudio pull) {
    const auto& bridge = wheelOwner().bridge;
    if (bridge.change) bridge.change(bridge.generation, stream, pull);
}

void bindNativeStream(MixerStream* stream) {
    const auto& bridge = wheelOwner().bridge;
    if (bridge.change) bridge.change(bridge.generation, stream, AudioFeed::pullLocal);
}

void unbindNativeStream(MixerStream* stream) {
    const auto& bridge = wheelOwner().bridge;
    if (bridge.change) bridge.change(bridge.generation, stream, nullptr);
}

WheelPlayback updateWheel(std::uintptr_t game, bool enabled, const Settings& settings, const Playback& playback, bool paused) {
    const auto& owner = wheelOwner();
    const auto& track = playback.track;
    const auto* song = !playback.stationName.empty() ? playback.stationName.c_str() : track ? track->title.c_str() : "";
    const auto* singer = !track ? "" : playback.stationName.empty() ? track->description.c_str() : track->title.c_str();
    WheelResult result{};
    BOOL recent = FALSE;
    if (owner.legacy) {
        result = WheelResult::Disabled;
        routeNativeAudio(game, result, {}, true);
    } else {
        const auto path = enabled && !settings.logo.empty()
            ? (state.dir / CONFIG_FILE).parent_path() / settings.logo : fs::path{};
        const wchar_t* status = nullptr;
        result = static_cast<WheelResult>(owner.bridge.tick(game, enabled, settings.name.c_str(), song, singer,
            TRUE, paused, settings.unlockClub, path.c_str(), &recent, &status));
        if (owner.bridge.generation && status) setResidentStatus(status);
    }
    static auto previous = WheelResult::Disabled;
    if (result != previous) {
        constexpr const char* NOTES[] = {"waiting", "incompatible", "available", "selected (silent)", "playing", "disabled", "switch away first", "shared sound rejected", "exterior vehicle"};
        logError(std::string("Wheel status: ") + NOTES[static_cast<int>(result)]);
        previous = result;
    }
    // 字幕只跟随玩家自己的电台；公寓等第三方收音机只负责播放和显示曲名。
    const bool tuned = result == WheelResult::Playing && enabled;
    // 离车时只让实际请求音频的车辆消耗歌曲，不显示歌词。走远后恢复虚拟电台时钟。
    const bool exterior = result == WheelResult::Exterior && recent != FALSE && enabled;
    // 公寓等第三方收音机播放克隆电台时同样视为自电台正在播放，但不依赖玩家轮盘选中。
    const bool world = enabled && !paused && recent != FALSE &&
        (result == WheelResult::Available || result == WheelResult::Selected);
    const bool active = tuned || exterior || world;
    static NativeDecodeGate gate;
    const bool nativeDecode = gate.shouldDecode(tuned && !paused, recent != FALSE, GetTickCount64());
    return {tuned, nativeDecode || exterior || world, active};
}

}
