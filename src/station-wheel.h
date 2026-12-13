#pragma once

#include "local-runtime.h"
#include "radio-state.h"

namespace radio_subtitles::local {

enum class WheelResult { Waiting, Incompatible, Available, Selected, Playing, Disabled, SwitchAway, Shared, Exterior };

inline constexpr unsigned THRILLBILLY = 0xFD094486;
struct NativeTarget {
    std::uintptr_t manager{};
    std::uintptr_t station{};
    std::uintptr_t asset{};
    WORD sound{};
    unsigned voice{};
    bool exterior{};
    ULONGLONG vehicleUntil{};
};

// 仅脚本线程使用，必须先在车内确认过本插件的独占音源。
struct VehiclePlayback {
    NativeTarget previous{};
    ULONGLONG lastInCar{};
    bool outside{};
    WheelResult follow(std::uintptr_t manager, WheelResult status, NativeTarget& target,
                       VehicleRadio vehicle, ULONGLONG now);
};
WheelResult syncClub(std::uintptr_t manager, bool enable);

WheelResult syncWheel(std::uintptr_t manager, bool enabled, NativeTarget* route = nullptr);
bool prepareWheelLabels(std::uintptr_t game);
void setWheelLabels(const wchar_t* name, const char* title, const char* artist, bool active);

}
