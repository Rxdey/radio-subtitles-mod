#include "settings-hud.h"
#include "hotkeys.h"
#include "radio-probe.h"
#include "native-mixer.h"
#include "vicehook-api.h"

#include <algorithm>
#include <stdexcept>

namespace radio_subtitles::local {
namespace {

enum class Page { Main, Song, Subtitles, Keys };
enum class Action { Toggle, Name, Volume, Random, Quality, Directory, Scan, Rebuild, Song, Subtitles, Keys, ReadOnly, Reload, Defaults, Probe, Output, AmbientOpacity };

struct Entry {
    MenuRow row;
    Action action;
    bool Settings::*flag = nullptr;
};

struct Menu {
    bool active = false;
    Page page = Page::Main;
    std::size_t selected = 0;
    std::size_t parent = 0;
    WORD input = 0;
    bool naming = false;
    std::wstring name;
    std::wstring info;
    ULONGLONG expires = 0;
    bool reset = false;
};

Menu menu;
constexpr std::array TITLES{L"自电台", L"歌曲信息", L"字幕显示", L"组合快捷键"};
constexpr std::array BINDINGS{L"设置菜单", L"上一首", L"下一首"};
constexpr std::array QUALITY{L"保留", L"移除 H / HQ / SQ", L"移除最后一段"};

struct Snapshot {
    Settings options;
    std::shared_ptr<const Library> library;
    bool scanning;
    Progress progress;
};

Snapshot snapshot() {
    const std::lock_guard lock(state.mutex);
    return {state.settings, state.library, state.scanning, state.progress};
}

void message(std::wstring text) {
    menu.info = std::move(text);
    menu.expires = GetTickCount64() + 3400;
}

std::vector<Entry> entries(const Snapshot& s) {
    const auto& v = s.options;
    std::vector<Entry> list;
    auto add = [&](const wchar_t* title, Action action, const wchar_t* description, std::wstring value = L"›", bool disabled = false) {
        list.push_back({{title, std::move(value), disabled, description}, action});
    };
    auto flag = [&](const wchar_t* title, bool Settings::*field, const wchar_t* description, bool disabled = false) {
        list.push_back({{title, v.*field ? L"开" : L"关", disabled, description}, Action::Toggle, field});
    };
    switch (menu.page) {
    case Page::Main:
        flag(L"启用自电台", &Settings::enabled, L"在电台轮盘中加入播放本地音乐的自电台。");
        add(L"电台名称", Action::Name, L"修改轮盘中的名称，可粘贴中文，按回车保存。", menu.naming ? menu.name + L"▏" : v.name);
        add(L"播放顺序", Action::Random, L"随机打乱播放列表，顺序模式按文件路径播放。", v.random ? L"随机" : L"顺序");
        add(L"播放音量", Action::Volume, L"只调节自电台音量，不影响游戏原版电台。", L"‹  " + std::to_wstring(v.volume) + L"%  ›");
        flag(L"切台后继续计时", &Settings::clock, L"开启后切回时跟随电台进度，关闭后从离开处续播。");
        add(L"音乐目录", Action::Directory, L"选择音乐所在的文件夹，选好后请手动扫描。", v.folder.empty() ? L"选择文件夹" : v.folder.native(), s.scanning);
        flag(L"包含子文件夹", &Settings::recursive, L"扫描时也查找下级文件夹中的歌曲和歌词。", s.scanning);
        add(s.scanning ? L"取消扫描" : s.library->songs.empty() ? L"扫描" : L"重新扫描", Action::Scan,
            s.scanning ? L"停止本次扫描，保留之前的曲库。" : L"更新曲库，添加或移除歌曲后请重新扫描。",
            s.scanning ? std::to_wstring(s.progress.done) + L" / " + std::to_wstring(s.progress.total)
                       : std::to_wstring(s.library->songs.size()) + L" 首");
        add(L"重建索引", Action::Rebuild, L"忽略已有缓存，重新读取所有歌曲和歌词。", L"›", s.scanning);
        add(L"歌曲信息", Action::Song, L"设置歌名、歌手和音质后缀的显示方式。");
        add(L"字幕显示", Action::Subtitles, L"分别开关各类字幕，调整背景调度的显示效果。");
        add(L"组合快捷键", Action::Keys, L"查看按键组合，修改配置文件后可在这里重新载入。");
#ifndef RADIO_PUBLIC_BUILD
        add(L"原生音源诊断", Action::Probe, L"记录原生混音日志，排查自电台无声或串台问题。", probeActive() ? L"停止记录" : L"开始记录");
#endif
        add(L"音频输出", Action::Output, L"原生混音跟随游戏电台音量，启用后须重启游戏。", v.nativeAudio ? L"游戏原生（需重启）" : L"独立播放");
        flag(L"显示嗨土泥地俱乐部电台", &Settings::unlockClub, L"在轮盘中显示隐藏的原版电台，可与自电台共存。");
        add(L"恢复默认设置", Action::Defaults, L"再次确认后恢复默认值，保留音乐目录和快捷键。", menu.reset ? L"再次确认" : L"›", s.scanning);
        break;
    case Page::Song:
        flag(L"从文件名解析歌名和歌手", &Settings::useFilename, L"按最后一个「 - 」拆分歌名和歌手，忽略音频标签。", s.scanning);
        flag(L"歌手下划线转空格", &Settings::replaceUnderscore, L"将文件名中歌手部分的下划线显示为空格。", !v.useFilename);
        add(L"音质后缀", Action::Quality, L"选择保留后缀、移除常见音质标记或最后一段。", QUALITY[static_cast<int>(v.quality)], !v.useFilename);
        break;
    case Page::Subtitles:
        flag(L"全部字幕", &Settings::subtitles, L"控制本插件的所有字幕，不影响游戏自带字幕。");
        flag(L"原版歌词", &Settings::music, L"显示原版电台歌曲的当前歌词和前后两句。", !v.subtitles);
        flag(L"电台节目", &Settings::speech, L"显示原版电台主持人和节目对白的字幕。", !v.subtitles);
        flag(L"播客", &Settings::podcast, L"显示点播节目的当前对白。", !v.subtitles);
        flag(L"自电台歌词", &Settings::localLyrics, L"读取歌曲同目录下的同名 LRC 歌词文件。", !v.subtitles);
        flag(L"警用无线电（实验）", &Settings::police, L"显示调度、警员和空警通报，可能漏报或误判。", !v.subtitles);
        flag(L"背景调度", &Settings::ambient, L"在玩家通报上方单独显示最新一条其他警情。", !v.subtitles || !v.police);
        add(L"背景调度不透明度", Action::AmbientOpacity, L"仅调节黑色底板，设为 0% 时仍保留白字。", L"‹  " + std::to_wstring(v.ambientOpacity) + L"%  ›",
            !v.subtitles || !v.police || !v.ambient);
        break;
    case Page::Keys: {
        constexpr std::array DESCRIPTIONS{
            L"打开或关闭本设置面板。请在配置文件中改键。",
            L"播放自电台上一首歌曲。请在配置文件中改键。",
            L"播放自电台下一首歌曲。请在配置文件中改键。"};
        for (std::size_t i = 0; i < v.keys.size(); ++i)
            add(BINDINGS[i], Action::ReadOnly, DESCRIPTIONS.at(i), shortcutName(v.keys[i]));
        add(L"重新载入全部配置", Action::Reload, L"读取手动修改的配置文件，更新设置和快捷键。", L"›", s.scanning);
        break;
    }
    }
    return list;
}

void activate(const Entry& item, const Snapshot& s, int direction) {
    if (item.row.disabled) { message(L"请先开启上级选项或等待扫描完成"); return; }
    auto v = s.options;
    switch (item.action) {
    case Action::Toggle: v.*item.flag = !(v.*item.flag); break;
    case Action::AmbientOpacity:
        v.ambientOpacity = std::clamp(v.ambientOpacity + direction * 5, 0, 100);
        break;
    case Action::Random: v.random = !v.random; break;
    case Action::Quality: v.quality = static_cast<QualityMode>((static_cast<int>(v.quality) + direction + 3) % 3); break;
    case Action::Volume: v.volume = std::clamp(v.volume + direction * 5, 0, 100); break;
    case Action::Directory: chooseMusicFolder(); return;
    case Action::Scan:
    case Action::Rebuild:
        if (s.scanning) state.cancel = true;
        else if (!v.folder.is_absolute()) message(L"请先选择音乐目录");
        else beginScan(item.action == Action::Rebuild);
        return;
    case Action::Output:
        v.nativeAudio = !v.nativeAudio;
        message(v.nativeAudio ? L"原生混音已保存，请完整重启游戏" : L"独立播放，请切到其他台再切回");
        break;
    case Action::Probe:
#ifndef RADIO_PUBLIC_BUILD
        toggleProbe();
#endif
        return;
    case Action::Name: menu.naming = true; menu.name = v.name; return;
    case Action::Reload: {
        try {
            const auto next = loadSettings(state.dir);
            applySettings(next, true);
            message(L"已载入全部设置  ·  " + shortcutName(next.keys[0]));
        } catch (const std::exception& error) {
            logError(error.what(), state.dir / CONFIG_FILE);
            message(L"配置无效，保留原有设置");
        }
        return;
    }
    case Action::ReadOnly: message(L"快捷键请在 self-radio/config.ini 修改"); return;
    case Action::Song:
    case Action::Subtitles:
    case Action::Keys:
        menu.parent = menu.selected;
        menu.selected = 0;
        menu.page = item.action == Action::Song ? Page::Song :
            item.action == Action::Keys ? Page::Keys : Page::Subtitles;
        return;
    case Action::Defaults:
        if (!menu.reset) { menu.reset = true; message(L"再次确认恢复设置，保留音乐目录"); return; }
        v = Settings{};
        v.folder = s.options.folder;
        v.keys = s.options.keys;
        menu.reset = false;
        break;
    }
    if (v != s.options) applySettings(v);
}

void editName(WORD combo, Settings v) {
    const auto vk = LOBYTE(combo);
    if (vk == VK_RETURN || vk == VK_GAMEPAD_A) {
        if (menu.name.find_first_not_of(L" \t") == std::wstring::npos) { message(L"电台名不能为空"); return; }
        const auto first = menu.name.find_first_not_of(L" \t");
        v.name = menu.name.substr(first, menu.name.find_last_not_of(L" \t") - first + 1);
        applySettings(v);
        menu.naming = false;
    } else if (vk == VK_BACK) {
        if (!menu.name.empty()) {
            const bool pair = IS_LOW_SURROGATE(menu.name.back()) && menu.name.size() > 1;
            menu.name.resize(menu.name.size() - (pair ? 2 : 1));
        }
    } else if (combo == (0x200 | 'V')) {
        if (!OpenClipboard(nullptr)) throw std::runtime_error("Cannot open clipboard");
        HANDLE text = GetClipboardData(CF_UNICODETEXT);
        auto* value = text ? static_cast<const wchar_t*>(GlobalLock(text)) : nullptr;
        WCHAR copy[49]{};
        if (value) {
            wcsncpy_s(copy, value, _TRUNCATE);
            GlobalUnlock(text);
        }
        CloseClipboard();
        if (!value) { message(L"剪贴板中没有文字"); return; }
        menu.name = copy;
        menu.name.resize((std::min)(menu.name.size(), menu.name.find_first_of(L"\r\n\t")));
        if (!menu.name.empty() && IS_HIGH_SURROGATE(menu.name.back())) menu.name.pop_back();
    } else if (menu.name.size() < 48 && !(combo & 0x600) && vk < VK_GAMEPAD_A) {
        BYTE keys[256]{};
        keys[VK_SHIFT] = combo & 0x100 ? 0x80 : 0;
        WCHAR chars[4]{};
        if (ToUnicode(vk, MapVirtualKeyW(vk, MAPVK_VK_TO_VSC), keys, chars, 4, 4) == 1 && chars[0] >= L' ')
            menu.name.push_back(chars[0]);
    }
}

void navigate(WORD combo, const Snapshot& s) {
    const int key = LOBYTE(combo);
    if (key == VK_ESCAPE || key == VK_GAMEPAD_B || (key == VK_BACK && !menu.naming)) {
        if (menu.naming) { menu.naming = false; return; }
        if (menu.page == Page::Main) menu.active = false;
        else { menu.page = Page::Main; menu.selected = menu.parent; }
        return;
    }
    if (menu.naming) { editName(combo, s.options); return; }
    const auto list = entries(s);
    if (key == VK_UP || key == VK_GAMEPAD_DPAD_UP || key == VK_DOWN || key == VK_GAMEPAD_DPAD_DOWN) {
        const bool up = key == VK_UP || key == VK_GAMEPAD_DPAD_UP;
        menu.selected = (menu.selected + (up ? list.size() - 1 : 1)) % list.size();
        menu.reset = false;
        menu.expires = 0;
        return;
    }
    const auto& item = list[menu.selected];
    if (key == VK_RETURN || key == VK_GAMEPAD_A) { activate(item, s, 1); return; }
    const bool left = key == VK_LEFT || key == VK_GAMEPAD_DPAD_LEFT;
    if (!left && key != VK_RIGHT && key != VK_GAMEPAD_DPAD_RIGHT) return;
    if (item.action == Action::Toggle || item.action == Action::Volume ||
        item.action == Action::Random || item.action == Action::Quality || item.action == Action::AmbientOpacity || item.action == Action::Output)
        activate(item, s, left ? -1 : 1);
}

// 部分加载器不会把 Alt 组合键转发给 ViceHook，前台逐帧补读一次主键的按下沿。
bool menuKeyPressed(WORD combo) {
    static bool held{};
    const auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
    const bool pressed = down(LOBYTE(combo));
    const bool edge = pressed && !held;
    held = pressed;
    if (!edge) return false;
    const WORD flags = (down(VK_SHIFT) ? 0x100 : 0) | (down(VK_CONTROL) ? 0x200 : 0) |
        (down(VK_MENU) ? 0x400 : 0);
    return flags == (combo & 0x700);
}

void render(HWND game, ULONGLONG now, const Snapshot& s) {
    std::vector<MenuRow> rows;
    const auto list = entries(s);
    const auto action = list.at(menu.selected).action;
    for (const auto& entry : list) rows.push_back(entry.row);
    std::wstring status = std::to_wstring(s.library->songs.size()) + L" 首歌曲   ·   " +
        std::to_wstring(s.library->withLyrics) + L" 首有歌词   ·   设置自动保存";
    float progress = -1;
    if (s.scanning) {
        progress = s.progress.total ? float(s.progress.done) / float(s.progress.total) : 0;
        status = L"扫描中   " + std::to_wstring(s.progress.done) + L" / " + std::to_wstring(s.progress.total);
    } else if (action == Action::Directory && !s.options.folder.empty())
        status = s.options.folder.native();
    else if (action == Action::Output)
        status = s.options.nativeAudio ? nativeAudioStatus() : L"自电台使用独立音源，切换模式前请先换台";
    else if (menu.page == Page::Keys) status = L"快捷键只读 · self-radio/config.ini";
    if (menu.naming) status = L"输入名称或 Ctrl+V 粘贴中文，回车保存";
    if (now < menu.expires) status = menu.info;
    drawSettings(game, TITLES[static_cast<int>(menu.page)], rows, menu.selected, status,
        L"↑↓ 选择    ←→ 调整    Enter / A 确认    Esc / B 返回", progress);
}

}

// ViceHook 在脚本线程派发按键，操作放到下一帧执行，避免回调里访问文件。
bool captureSettingsKey(DWORD key, WORD modifiers) {
    if (!menu.active) return false;
    if (state.panelRunning || key > 255) return true;
    const WORD combo = static_cast<WORD>((modifiers << 8) | key);
    if (combo == (currentSettings().keys[0] & 0x7ff)) menu.input = 0xffff;
    else menu.input = combo;
    return true;
}

void updateSettings(HWND game, ULONGLONG now) {
    static ULONGLONG blockUntil = 0;
    {
        const std::lock_guard lock(state.mutex);
        static ULONGLONG lastToggle{};
        const bool pressed = menuKeyPressed(state.settings.keys[0]);
        const bool toggle = state.togglePanel || menu.input == 0xffff || pressed;
        state.togglePanel = false;
        if (toggle) {
            menu.input = 0;
            // 同一按键可能同时收到轮询与回调，不能在相邻两帧打开又关闭。
            if (game && state.ready && !state.panelRunning && now >= lastToggle + 150) {
                lastToggle = now;
                const bool opening = !menu.active;
                menu = {};
                menu.active = opening;
            }
        }
    }
    if (game && (menu.active || now < blockUntil)) blockGameInput(3);
    if (!menu.active || state.panelRunning) return;
    if (!game) { menu.input = 0; return; }
    blockUntil = now + 150;
    const auto input = menu.input;
    menu.input = 0;
    try {
        if (input) navigate(input, snapshot());
        if (menu.active && !state.panelRunning) render(game, now, snapshot());
    } catch (const std::exception& error) {
        logError(error.what());
        message(L"操作失败，请查看 ViceHook.log");
    }
}

}
