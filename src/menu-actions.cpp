#include "menu-input.h"
#include "vicehook-api.h"
#include <Xinput.h>
#include <array>
#include <string_view>

namespace radio_subtitles::local {

bool menuKeyDown(int key) {
    // GetAsyncKeyState 看不到 ViceHook 已经拦截的按键。
    using ReadKey = BOOL (WINAPI*)(int);
    static const auto read = reinterpret_cast<ReadKey>(
        GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "keyIsDown"));
    return read ? read(key) != FALSE : (GetAsyncKeyState(key) & 0x8000) != 0;
}

namespace {

constexpr std::uint64_t DISABLE_CONTROL_ACTION = 0xF863094301664992;
constexpr ULONGLONG ACTION_TAIL_MS = 300;

// 游戏动作名使用小写 JOAAT。编译时计算，避免每帧查表或分配内存。
consteval std::uint32_t operator""_action(const char* name, std::size_t size) {
    std::uint32_t hash{};
    for (const char ch : std::string_view(name, size)) {
        hash += ch >= 'A' && ch <= 'Z' ? ch + 32 : ch;
        hash += hash << 10;
        hash ^= hash >> 6;
    }
    hash += hash << 3;
    hash ^= hash >> 11;
    return hash + (hash << 15);
}
static_assert("INPUT_VEH_NEXT_RADIO"_action == 0x22E0F7E7);

constexpr std::array ARROWS{
    "INPUT_VEH_NEXT_RADIO"_action, "INPUT_VEH_PREV_RADIO"_action, "INPUT_VEH_RADIO_ON_OFF"_action,
    "INPUT_VEH_NEXT_RADIO_TRACK"_action, "INPUT_VEH_PREV_RADIO_TRACK"_action, "INPUT_PHONE"_action,
    "INPUT_SCRIPT_PAD_UP"_action, "INPUT_SCRIPT_PAD_DOWN"_action, "INPUT_SCRIPT_PAD_LEFT"_action,
    "INPUT_SCRIPT_PAD_RIGHT"_action, "INPUT_FRONTEND_UP"_action, "INPUT_FRONTEND_DOWN"_action,
    "INPUT_FRONTEND_LEFT"_action, "INPUT_FRONTEND_RIGHT"_action, "INPUT_FRONTEND_NAV_UP"_action,
    "INPUT_FRONTEND_NAV_DOWN"_action, "INPUT_FRONTEND_NAV_LEFT"_action, "INPUT_FRONTEND_NAV_RIGHT"_action,
    "INPUT_GAME_MENU_UP"_action, "INPUT_GAME_MENU_DOWN"_action, "INPUT_GAME_MENU_LEFT"_action,
    "INPUT_GAME_MENU_RIGHT"_action
};
constexpr std::array ACCEPT{"INPUT_FRONTEND_ACCEPT"_action, "INPUT_GAME_MENU_ACCEPT"_action,
    "INPUT_SCRIPT_RDOWN"_action, "INPUT_CURSOR_ACCEPT"_action};
constexpr std::array CANCEL{"INPUT_FRONTEND_CANCEL"_action, "INPUT_GAME_MENU_CANCEL"_action,
    "INPUT_SCRIPT_RRIGHT"_action, "INPUT_CURSOR_CANCEL"_action, "INPUT_CELLPHONE_CANCEL"_action};
constexpr std::array PAUSE{"INPUT_FRONTEND_PAUSE"_action};
constexpr std::array RESET_R{"INPUT_RELOAD"_action};
constexpr std::array RESET_X{"INPUT_DUCK"_action, "INPUT_VEH_DUCK"_action};

struct Actions {
    ULONGLONG arrows{}, accept{}, cancel{}, pause{}, resetR{}, resetX{};
};
Actions deadlines;

void protect(const auto& controls, bool pressed, ULONGLONG& until, ULONGLONG now) {
    if (pressed) until = now + ACTION_TAIL_MS;
    if (now >= until) return;
    for (const auto control : controls) {
        nativeInit(DISABLE_CONTROL_ACTION);
        nativePush64(0);
        nativePush64(control);
        nativePush64(FALSE);
        nativeCall();
    }
}

}

void resetMenuActions() { deadlines = {}; }

void protectMenuActions(SettingsKeys keys, WORD input, WORD buttons, ULONGLONG now) {
    static const bool supported = [] {
        if (getGameVersion() == 1794606036 && nativeExists(DISABLE_CONTROL_ACTION)) return true;
        logLine("[SelfRadio] Menu control blocking unavailable");
        return false;
    }();
    if (!supported) return;
    const int key = LOBYTE(input);
    const auto pressed = [key](int vk) { return key == vk || menuKeyDown(vk); };
    constexpr WORD DPAD = XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN |
                          XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT;
    const bool arrows = (buttons & DPAD) || (key >= VK_GAMEPAD_DPAD_UP && key <= VK_GAMEPAD_DPAD_RIGHT) ||
        pressed(VK_LEFT) || pressed(VK_RIGHT) || pressed(VK_UP) || pressed(VK_DOWN);
    // 只保护相关动作。移动、镜头、驾驶轴等始终交给游戏处理。
    const bool escape = pressed(VK_ESCAPE);
    protect(ARROWS, !keys.naming && arrows, deadlines.arrows, now);
    protect(ACCEPT, pressed(VK_RETURN) || key == VK_GAMEPAD_A || (buttons & XINPUT_GAMEPAD_A), deadlines.accept, now);
    protect(CANCEL, escape || pressed(VK_BACK) || key == VK_GAMEPAD_B || (buttons & XINPUT_GAMEPAD_B), deadlines.cancel, now);
    protect(PAUSE, escape, deadlines.pause, now);
    protect(RESET_R, keys.uses('R') && pressed('R'), deadlines.resetR, now);
    protect(RESET_X, keys.uses('X') && pressed('X'), deadlines.resetX, now);
}

}
