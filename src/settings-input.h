#pragma once

#include "vicehook-api.h"

namespace radio_subtitles::local {

inline constexpr std::uint32_t BLOCK_PAD_NAV = 2;

// 仅屏蔽当前菜单使用的键，开关快捷键仍由原有快捷键逻辑处理。
struct SettingsKeys {
    bool naming;
    bool station;
    bool scale;

    constexpr bool uses(int key) const {
        if (key == VK_ESCAPE || key == VK_BACK || key == VK_RETURN) return true;
        if (!naming) return (key >= VK_LEFT && key <= VK_DOWN) ||
            (station && key == 'R') || (scale && key == 'X');
        // 改名时保留 Ctrl、Shift 的真实状态，供粘贴和大小写判断使用。
        return key == VK_SPACE || (key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z') ||
            (key >= VK_NUMPAD0 && key <= VK_DIVIDE) || (key >= VK_OEM_1 && key <= VK_OEM_3) ||
            (key >= VK_OEM_4 && key <= VK_OEM_8) || key == VK_OEM_102;
    }
};

// 部分启动器仍会把菜单方向键映射到车载电台，按帧禁用对应的游戏动作。
inline void blockMenuRadioActions() {
    constexpr std::uint64_t DISABLE_CONTROL_ACTION = 0xF863094301664992;
    constexpr std::uint32_t RADIO_CONTROLS[]{
        0x22E0F7E7, 0x9785CE13, // 下一台、上一台
        0xF7FA2DDC, 0x0A94C4FF, // 下一首、上一首
        0xCD5E4FF4              // 电台开关
    };
    static const bool supported = [] {
        if (getGameVersion() == 1794606036 && nativeExists(DISABLE_CONTROL_ACTION)) return true;
        logLine("[SelfRadio] Menu radio control blocking unavailable");
        return false;
    }();
    if (!supported) return;
    for (const auto control : RADIO_CONTROLS) {
        nativeInit(DISABLE_CONTROL_ACTION);
        nativePush64(0);
        nativePush64(control);
        nativePush64(1);
        nativeCall();
    }
}

}
