#include "radio-state.h"
#include "police-runtime.h"
#include <cstdio>
#include "vicehook-api.h"

#include <array>
#include <bit>
#include <cmath>
#include <string_view>
#include <cstdint>

namespace radio_subtitles {
namespace {

constexpr std::uint32_t SUPPORTED_GAME_VERSION = 1794606036;
constexpr std::uint64_t GET_PLAYER_RADIO_STATION_INDEX = 0x3F95236C1750883B;
constexpr std::uint64_t GET_RADIO_STATION_NAME = 0xFB9357464D7135EA;
constexpr std::uint64_t GET_CURRENT_TRACK_SOUND_NAME = 0x82C12348BE8EF532;
constexpr std::uint64_t GET_CURRENT_TRACK_TIME = 0x9F04FC8DDB7DC4CA;
constexpr std::uint64_t IS_RADIO_RETUNING = 0xB5DEB19A5EAE58C6;
constexpr std::uint64_t PLAYER_PED_ID = 0x6471F11FF69D8A77;
constexpr std::uint64_t GET_PLAYER_WANTED_LEVEL = 0xF6740262543ACD06;
constexpr std::uint64_t GET_VEHICLE_PED_IS_USING = 0xE5D157829F6B52FE;
// 1.0.2.1：该查询返回指定车辆的电台索引。车辆电台禁用时明确返回 0xFF。
constexpr std::uint64_t GET_VEHICLE_RADIO_STATION_INDEX = 0x33D8038EC5429B60;
constexpr std::uint32_t RADIO_OFF_INDEX = 0xFF;
constexpr std::uint32_t MEDIA_PLAYER_STATION = 0x48548C26;

constexpr std::uint64_t IS_GAMEPLAY_CAM_RENDERING = 0xB7CB1BED799F158E;
constexpr std::uint64_t IS_CINEMATIC_CAM_RENDERING = 0xCE552407408387F8;
constexpr std::uint64_t GET_IS_LOADING_SCREEN_ACTIVE = 0x6F9A64F38E2B40A7;
constexpr std::uint64_t IS_SCREEN_FADED_OUT = 0x20D007B80AB8D37F;
constexpr std::uint64_t IS_SCREEN_FADING_OUT = 0x184772FFFD0C6410;

// Larp 1.0.2.1 的菜单与暂停标志，见 larp-hle/src/mousehook.rs。
constexpr std::array<std::uintptr_t, 4> MENU_FLAGS = {
    0x09848C01,  // UI_FRONTEND_ACTIVE
    0x0ABBE2E0,  // USER_PAUSE
    0x0ABBE2E1,  // MENU_PAUSE
    0x07446278,  // SYS_PAUSE
};
constexpr std::uintptr_t HUD_MANAGER = 0x0999ABD8;
constexpr std::uintptr_t HUD_STANDARD_STATE_FUNCTION = 0x04DF8430;
constexpr std::uint32_t HUD_PAUSE_MENU = 0x01C46AD2;
constexpr std::uint32_t HUD_SHOP_MENU = 0x4CE02008;
constexpr std::uint32_t HUD_QUICK_SELECT = 0x2C790E9C;
constexpr std::uintptr_t GAMEPLAY_CAMERA_DIRECTOR = 0x099FECE8;
constexpr std::uintptr_t DOMINANT_CAMERA_DIRECTOR = 0x098C14E8;

template <typename T>
std::optional<T> readValue(std::uintptr_t address) {
    T value{};
    if (address && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
            &value, sizeof(value), nullptr)) {
        return value;
    }
    return std::nullopt;
}

std::uint32_t readNative(std::uint64_t id, std::optional<std::uint32_t> argument = std::nullopt) {
    nativeInit(id);
    if (argument) {
        nativePush64(*argument);
    }
    return static_cast<std::uint32_t>(nativeCall()[0]);
}

std::array<std::uint64_t, 2> readPlayerPed() {
    // ViceHook 的实体引用占两个槽，下一次调用会复用返回缓冲区。
    nativeInit(PLAYER_PED_ID);
    const auto* result = nativeCall();
    return {result[0], result[1]};
}

VehicleSnapshot readVehicleRadio(bool resolveStation) {
    static const bool available = [] {
        const bool supported = nativeExists(PLAYER_PED_ID) && nativeExists(GET_VEHICLE_PED_IS_USING) &&
            nativeExists(GET_VEHICLE_RADIO_STATION_INDEX);
        if (!supported) {
            logLine("[RadioSubtitles] Vehicle radio state is unavailable.");
        }
        return supported;
    }();
    if (!available) {
        return {};
    }

    const auto player = readPlayerPed();
    const std::uint64_t* result = nullptr;
    if (!player[0] && !player[1]) {
        return {};
    }

    nativeInit(GET_VEHICLE_PED_IS_USING);
    nativePush64(player[0]);
    nativePush64(player[1]);
    nativePush64(0);
    result = nativeCall();
    const std::array vehicle{result[0], result[1]};
    if (!vehicle[0] && !vehicle[1]) {
        return {VehicleRadio::OnFoot};
    }

    nativeInit(GET_VEHICLE_RADIO_STATION_INDEX);
    nativePush64(vehicle[0]);
    nativePush64(vehicle[1]);
    const auto index = static_cast<std::uint32_t>(nativeCall()[0]);
    if (index == RADIO_OFF_INDEX) return {VehicleRadio::Off, vehicle};
    if (index > RADIO_OFF_INDEX) return {};
    const auto hash = resolveStation && nativeExists(GET_RADIO_STATION_NAME)
        ? readNative(GET_RADIO_STATION_NAME, index) : 0u;
    return {VehicleRadio::On, vehicle, index, hash};
}

std::uint32_t readStationHash() {
    const std::uint32_t stationIndex = readNative(GET_PLAYER_RADIO_STATION_INDEX);
    if (stationIndex >= RADIO_OFF_INDEX) {
        return 0;
    }

    const auto stationHash = readNative(GET_RADIO_STATION_NAME, stationIndex);
    // 轮盘关台后全局接口可能仍指向上一台；媒体播放器独立于车载电台。
    if (stationHash && stationHash != MEDIA_PLAYER_STATION && readVehicleRadio(false).state == VehicleRadio::Off) {
        return 0;
    }
    return stationHash;
}

struct HudTable {
    std::uintptr_t entries;
    std::uint16_t count;
};

std::optional<HudTable> readHudTable(std::uintptr_t base) {
    const auto manager = readValue<std::uintptr_t>(base + HUD_MANAGER).value_or(0);
    if (!manager) {
        return std::nullopt;
    }

    const auto entries = readValue<std::uintptr_t>(manager + 0x20).value_or(0);
    const auto count = readValue<std::uint16_t>(manager + 0x28).value_or(0);
    if (!entries || count == 0 || count > 4096) {
        return std::nullopt;
    }
    return HudTable{entries, count};
}

bool isHudComponentVisible(std::uintptr_t base, const HudTable& table, std::uint32_t hash) {
    // HUD 表按组件哈希排序。使用 Larp 的组件可见性规则，不调用游戏内部函数。
    std::size_t first = 0;
    std::size_t limit = table.count;
    while (first < limit) {
        const auto middle = first + (limit - first) / 2;
        const auto entry = table.entries + middle * 16;
        const auto entryHash = readValue<std::uint32_t>(entry);
        if (!entryHash) {
            return false;
        }
        if (*entryHash < hash) {
            first = middle + 1;
        } else if (*entryHash > hash) {
            limit = middle;
        } else {
            const auto component = readValue<std::uintptr_t>(entry + 8).value_or(0);
            const auto vtable = readValue<std::uintptr_t>(component).value_or(0);
            if (!vtable || readValue<std::uintptr_t>(vtable + 0x28) != base + HUD_STANDARD_STATE_FUNCTION ||
                readValue<std::uint8_t>(component + 0x3A) != 2 ||
                readValue<std::uint16_t>(component + 0x38) != 0) {
                return false;
            }
            const auto state = readValue<std::uint32_t>(component + 0x34);
            return state && ((*state & 2) != 0 || (*state & 1) == 0);
        }
    }
    return false;
}

bool isGameMenuOpen(std::uintptr_t gameBase) {
    static bool reportedReadError = false;
    if (!gameBase) {
        if (!reportedReadError) {
            logLine("[RadioSubtitles] Game image base unavailable; menu memory state cannot be read.");
            reportedReadError = true;
        }
        return false;
    }

    for (const auto offset : MENU_FLAGS) {
        const auto flag = readValue<std::uint8_t>(gameBase + offset);
        if (!flag) {
            if (!reportedReadError) {
                logLine("[RadioSubtitles] A game menu flag could not be read.");
                reportedReadError = true;
            }
        } else if (*flag != 0) {
            return true;
        }
    }
    const auto table = readHudTable(gameBase);
    return table && (isHudComponentVisible(gameBase, *table, HUD_PAUSE_MENU) ||
                     isHudComponentVisible(gameBase, *table, HUD_SHOP_MENU) ||
                     isHudComponentVisible(gameBase, *table, HUD_QUICK_SELECT));
}

bool hasNonGameplayDirector(std::uintptr_t base) {
    if (!base) {
        return false;
    }
    // 与 Larp 的镜头检查一致，两个指针都存在时才比较导演。
    const auto gameplay = readValue<std::uintptr_t>(base + GAMEPLAY_CAMERA_DIRECTOR).value_or(0);
    const auto dominant = readValue<std::uintptr_t>(base + DOMINANT_CAMERA_DIRECTOR).value_or(0);
    return gameplay != 0 && dominant != 0 && gameplay != dominant;
}

}

VehicleSnapshot vehicleRadioState() { return readVehicleRadio(true); }

bool canReadRadio() {
    if (getGameVersion() != SUPPORTED_GAME_VERSION) {
        logLine("[RadioSubtitles] Unsupported game build; Xbox Series 1.0.2.1 is required.");
        return false;
    }

    constexpr std::array REQUIRED_NATIVES = {
        GET_PLAYER_RADIO_STATION_INDEX, GET_RADIO_STATION_NAME, GET_CURRENT_TRACK_SOUND_NAME,
        GET_CURRENT_TRACK_TIME, IS_RADIO_RETUNING,
    };
    for (const auto id : REQUIRED_NATIVES) {
        if (!nativeExists(id)) {
            logLine("[RadioSubtitles] A required radio native is unavailable.");
            return false;
        }
    }
    return true;
}

bool radioWheelOpen(std::uintptr_t gameBase) {
    const auto table=readHudTable(gameBase);
    return table && isHudComponentVisible(gameBase,*table,HUD_QUICK_SELECT) &&
        !isHudComponentVisible(gameBase,*table,HUD_PAUSE_MENU) && !isHudComponentVisible(gameBase,*table,HUD_SHOP_MENU);
}

const char* subtitleBlockReason(std::uintptr_t gameBase) {
    if (isGameMenuOpen(gameBase)) {
        return "menu or map";
    }

    static const bool canReadLoading = nativeExists(GET_IS_LOADING_SCREEN_ACTIVE);
    static const bool canReadFaded = nativeExists(IS_SCREEN_FADED_OUT);
    static const bool canReadFading = nativeExists(IS_SCREEN_FADING_OUT);
    if ((canReadLoading && readNative(GET_IS_LOADING_SCREEN_ACTIVE)) ||
        (canReadFaded && readNative(IS_SCREEN_FADED_OUT)) ||
        (canReadFading && readNative(IS_SCREEN_FADING_OUT))) {
        return LOADING_VIEW;
    }

    static const bool canReadGameplayCamera = nativeExists(IS_GAMEPLAY_CAM_RENDERING);
    static const bool canReadCinematicCamera = nativeExists(IS_CINEMATIC_CAM_RENDERING);
    if ((canReadCinematicCamera && readNative(IS_CINEMATIC_CAM_RENDERING)) ||
        hasNonGameplayDirector(gameBase) ||
        (canReadGameplayCamera && !readNative(IS_GAMEPLAY_CAM_RENDERING))) {
        return "cinematic or non-gameplay camera";
    }

    return nullptr;
}

bool playbackPaused(std::uintptr_t gameBase, const char* viewReason) {
    // 只有载入和实际暂停标志冻结电台时钟。轮盘、非游玩镜头等只影响字幕可见性。
    if (!viewReason) return false;
    if (std::string_view(viewReason) == LOADING_VIEW) return true;
    for (std::size_t i = 1; i < MENU_FLAGS.size(); ++i) {
        if (readValue<std::uint8_t>(gameBase + MENU_FLAGS[i]).value_or(0)) return true;
    }
    return false;
}

#ifndef RADIO_PUBLIC_BUILD
// 在脚本线程读取两槽角色引用。只观察默认案件槽，不能据此排除其他可听案件。
static void logPlayerCase(const std::array<std::uint64_t, 2>& ped, unsigned level) {
    constexpr std::uint64_t INCIDENT_FOR_PED = 0xC6083B9EAAA46238;
    static const bool supported = nativeExists(INCIDENT_FOR_PED);
    static ULONGLONG last{};
    static int previousActive = -2, previousInclusive = -2;
    static unsigned previousLevel = UINT_MAX;
    if (!supported) {
        if (!last) logLine("[PolicePlayer] Incident native unavailable.");
        last = 1;
        return;
    }
    const auto readId = [&](bool includeInactive) {
        nativeInit(INCIDENT_FOR_PED);
        nativePush64(ped[0]);
        nativePush64(ped[1]);
        nativePush64(0);
        nativePush64(includeInactive ? 1 : 0);
        const auto* result = nativeCall();
        if (!result) { logLine("[PolicePlayer] Incident query failed."); return -2; }
        return static_cast<int>(result[0]);
    };
    const int active = readId(false), inclusive = readId(true);
    const auto now = GetTickCount64();
    if (active == previousActive && inclusive == previousInclusive && level == previousLevel &&
        now - last < 1000) return;
    char msg[144]{};
    std::snprintf(msg, sizeof(msg), "[PolicePlayer] tick=%llu active=%d inclusive=%d stars=%u",
                  now, active, inclusive, level);
    logLine(msg);
    previousActive = active;
    previousInclusive = inclusive;
    previousLevel = level;
    last = now;
}
#endif

bool isLocalPlayerWanted() {
    static const bool available = [] {
        const bool supported = nativeExists(PLAYER_PED_ID) && nativeExists(GET_PLAYER_WANTED_LEVEL);
        if (!supported) {
            logLine("[RadioSubtitles] Local wanted state is unavailable for police subtitles.");
        }
        return supported;
    }();
    if (!available) {
        return false;
    }

    const auto player = readPlayerPed();
    if (!player[0] && !player[1]) {
        return false;
    }
    nativeInit(GET_PLAYER_WANTED_LEVEL);
    nativePush64(player[0]);
    nativePush64(player[1]);
    const auto level = static_cast<std::uint32_t>(nativeCall()[0]);
#ifndef RADIO_PUBLIC_BUILD
    if (police_runtime::diagnostics()) logPlayerCase(player, level);
#endif
    return level >= 1 && level <= 6;
}

RadioSnapshot readRadioSnapshot() {
    RadioSnapshot snapshot;
    snapshot.stationHash = readStationHash();
    snapshot.retuning = readNative(IS_RADIO_RETUNING) != 0;
    if (!snapshot.stationHash || snapshot.retuning) {
        return snapshot;
    }

    snapshot.trackHash = readNative(GET_CURRENT_TRACK_SOUND_NAME, snapshot.stationHash);
    return snapshot;
}

std::optional<float> readTrackSeconds(const RadioSnapshot& snapshot) {
    // 读取进度后复核台号和片段，避免换段时用上一段的时间去选字幕。
    const auto seconds = std::bit_cast<float>(readNative(GET_CURRENT_TRACK_TIME, snapshot.stationHash));
    if (!std::isfinite(seconds) || seconds < 0.0f || readNative(IS_RADIO_RETUNING) ||
        readNative(GET_CURRENT_TRACK_SOUND_NAME, snapshot.stationHash) != snapshot.trackHash ||
        readStationHash() != snapshot.stationHash) {
        return std::nullopt;
    }
    return seconds;
}

}
