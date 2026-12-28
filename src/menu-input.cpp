#include "menu-input.h"
#include "vicehook-api.h"

#include <CommCtrl.h>
#include <Psapi.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <new>

namespace radio_subtitles::local {
namespace {

constexpr ULONGLONG LEASE_MS = 1000;
std::atomic<HWND> target{}, installed{};
std::atomic<MenuFilter> policy{};
std::atomic<ULONGLONG> expires{};
std::atomic<bool> resident{};
std::atomic<unsigned> filtered{};
using HeldKeys = std::bitset<256>;

WORD modifiers(LPARAM flags) {
    return static_cast<WORD>(((GetKeyState(VK_SHIFT) & 0x8000) ? 0x100 : 0) |
        ((GetKeyState(VK_CONTROL) & 0x8000) ? 0x200 : 0) | ((flags & (1L << 29)) ? 0x400 : 0));
}

// 首次按下决定这一整次按键的归属。窗口先收到的按下，松开也必须还给窗口。
bool consume(HeldKeys& held, UINT message, WPARAM vk, LPARAM flags, MenuFilter filter) {
    if (vk >= held.size()) return false;
    if (message == WM_KEYUP || message == WM_SYSKEYUP) {
        const bool owned = held[vk];
        held.reset(vk);
        return owned;
    }
    if (message != WM_KEYDOWN && message != WM_SYSKEYDOWN) return false;
    if (!(flags & (1L << 30))) {
        const bool system = message == WM_SYSKEYDOWN && (vk == VK_RETURN || vk == VK_ESCAPE);
        held[vk] = !system && filter.captures(static_cast<int>(vk), modifiers(flags));
        if (held[vk]) ++filtered;
    }
    return held[vk];
}

LRESULT CALLBACK menuProc(HWND window, UINT message, WPARAM key, LPARAM flags, UINT_PTR id, DWORD_PTR data) {
    auto* held = reinterpret_cast<HeldKeys*>(data);
    const bool currentTarget = window == target.load();
    // 正常关闭后不再接管新按键；已经按住的键即使长按超过一秒，也要等松开。
    const bool expired = currentTarget && GetTickCount64() >= expires.load();
    const bool active = !expired && currentTarget;
    const bool lost = message == WM_KILLFOCUS || (message == WM_ACTIVATEAPP && !key);
    if (lost || expired) held->reset();
    const bool eat = consume(*held, message, key, flags, active ? policy.load() : MenuFilter{});
    if (message == WM_NCDESTROY || lost || (!active && held->none())) {
        if (RemoveWindowSubclass(window, menuProc, id)) {
            HWND current = window;
            installed.compare_exchange_strong(current, nullptr);
            delete held;
        } else {
            logLine("[SelfRadio] Menu window filter removal failed");
        }
    }
    if (eat) return 0;
    return DefSubclassProc(window, message, key, flags);
}

void attach(HWND window) {
    const auto id = reinterpret_cast<UINT_PTR>(&menuProc);
    DWORD_PTR existing{};
    if (!GetWindowSubclass(window, menuProc, id, &existing)) {
        auto* held = new (std::nothrow) HeldKeys{};
        if (!held || !SetWindowSubclass(window, menuProc, id, reinterpret_cast<DWORD_PTR>(held))) {
            delete held;
            return;
        }
    }
    installed = window;
}

// SetWindowSubclass 必须在窗口线程执行。只在同进程的目标线程短暂处理一次 WM_NULL。
LRESULT CALLBACK installOnWindowThread(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION) {
        const auto& call = *reinterpret_cast<const CWPSTRUCT*>(l);
        if (call.message == WM_NULL && call.hwnd == target.load() && installed.load() != call.hwnd)
            attach(call.hwnd);
    }
    return CallNextHookEx(nullptr, code, w, l);
}

bool install(HWND window) {
    DWORD process{};
    const DWORD thread = GetWindowThreadProcessId(window, &process);
    if (!thread || process != GetCurrentProcessId()) return false;
    if (thread == GetCurrentThreadId()) {
        attach(window);
    } else {
        const auto hook = SetWindowsHookExW(WH_CALLWNDPROC, installOnWindowThread, nullptr, thread);
        if (!hook) return false;
        const auto sent = SendMessageTimeoutW(window, WM_NULL, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 75, nullptr);
        if (!UnhookWindowsHookEx(hook)) logLine("[SelfRadio] Menu window thread hook removal failed");
        if (!sent) return false;
    }
    return installed.load() == window;
}

// 热重载后只向首个驻留模块传值。窗口回调不引用任何可卸载模块的对象或函数。
using Publish = void (WINAPI*)(HWND, MenuFilter);
void WINAPI publish(HWND window, MenuFilter filter) {
    static ULONGLONG retry{};
    const auto now = GetTickCount64();
    if (!window && !target.load()) return;
    policy = filter;
    if (window) expires = now + LEASE_MS;
    const auto previous = target.exchange(window);
    if (previous && previous != window) {
        if (IsWindow(previous) && !PostMessageW(previous, WM_NULL, 0, 0))
            logLine("[SelfRadio] Menu window cleanup request failed");
        if (filtered.exchange(0)) logLine("[SelfRadio] Menu window filtered key messages");
    }
    if (!window || installed.load() == window || now < retry) return;
    if (install(window)) {
        logLine("[SelfRadio] Menu window filter ready");
    } else {
        retry = now + 3000;
        logLine("[SelfRadio] Menu window filter unavailable, retrying with ViceHook controls");
    }
}

} // namespace

extern "C" __declspec(dllexport) Publish WINAPI selfRadioMenuFilterV1() {
    return resident.load() ? publish : nullptr;
}

namespace {
Publish findPublisher() {
    std::array<HMODULE, 1024> modules{};
    DWORD bytes{};
    if (!EnumProcessModules(GetCurrentProcess(), modules.data(), sizeof(modules), &bytes)) {
        logLine("[SelfRadio] Cannot locate resident menu filter");
        return nullptr;
    }
    const auto count = std::min<std::size_t>(modules.size(), bytes / sizeof(HMODULE));
    for (std::size_t i = 0; i < count; ++i) {
        const auto lookup = reinterpret_cast<decltype(&selfRadioMenuFilterV1)>(
            GetProcAddress(modules[i], "selfRadioMenuFilterV1"));
        if (lookup) {
            if (const auto existing = lookup()) return existing;
        }
    }
    HMODULE self{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                             reinterpret_cast<LPCWSTR>(&resident), &self)) {
        logLine("[SelfRadio] Cannot retain menu filter module");
        return nullptr;
    }
    resident = true;
    return publish;
}
}

void updateMenuWindow(HWND window, MenuFilter filter) {
    static const auto send = findPublisher();
    if (!send) return;
    if (window) {
        // 部分启动器把键盘焦点交给渲染子窗口。排除独立对话框及其他进程。
        GUITHREADINFO info{sizeof(GUITHREADINFO)};
        if (GetGUIThreadInfo(GetWindowThreadProcessId(window, nullptr), &info) &&
            info.hwndFocus && IsChild(window, info.hwndFocus)) window = info.hwndFocus;
    }
    send(window, filter);
}

}
