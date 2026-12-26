#pragma once

#include "local-runtime.h"
#include "radio-state.h"

namespace radio_subtitles::local {

enum class WheelResult { Waiting, Incompatible, Available, Selected, Playing, Disabled, SwitchAway, Shared, Exterior };

inline constexpr unsigned THRILLBILLY = 0xFD094486;
// 新选台时先预缓冲。游戏保留车载电台却停止取帧时，让播放线程回到虚拟时钟。
struct NativeDecodeGate {
    ULONGLONG warmUntil{};
    bool shouldDecode(bool tuned, bool recent, ULONGLONG now) {
        if (!tuned) {
            warmUntil = 0;
            return false;
        }
        if (!warmUntil) warmUntil = now + 750;
        return recent || now < warmUntil;
    }
};

struct NativeTarget {
    std::uintptr_t manager{};
    std::uintptr_t station{};
    std::uintptr_t asset{};
    WORD sound{};
    unsigned voice{};
    bool exterior{};
    ULONGLONG vehicleUntil{};
    bool vehicleOnly{};
    // 第三方收音机等非玩家声道只按克隆电台的独占声音编号识别，不依赖玩家 voice 或 CURRENT。
    bool unattended{};
};

// 仅脚本线程使用。车内可根据车辆电台重新确认音源，车外只能沿用之前的独占音源。
struct VehiclePlayback {
    NativeTarget previous{};
    VehicleSnapshot lastVehicle{};
    ULONGLONG lastInCar{};
    bool outside{};
    WheelResult follow(std::uintptr_t manager, WheelResult status, NativeTarget& target,
                       const VehicleSnapshot& snapshot, ULONGLONG now);
};
WheelResult syncClub(std::uintptr_t manager, bool enable);

WheelResult syncWheel(std::uintptr_t manager, bool enabled, NativeTarget* route = nullptr);
bool nativeSelfStation(NativeTarget& out);
bool prepareWheelLabels(std::uintptr_t game);
bool refreshWheelSong(std::uintptr_t manager);

}
