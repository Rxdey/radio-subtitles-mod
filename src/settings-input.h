#pragma once

#include <Windows.h>
#include <cstdint>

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

// 自定义开关快捷键可能与当前菜单按键重合，只放行完整的组合键。
struct MenuFilter {
    SettingsKeys keys{};
    bool active{};
    WORD shortcut{};
    WORD reserved{};

    constexpr bool captures(int key, WORD modifiers) const {
        return active && keys.uses(key) && (key | modifiers) != shortcut;
    }
};

}
