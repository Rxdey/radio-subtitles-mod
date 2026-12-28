#include "settings-hud.h"
#include "menu-input.h"
#include "language.h"
#include "hotkeys.h"
#include "radio-controls.h"
#include <Xinput.h>
#include "radio-probe.h"
#include "native-mixer.h"
#include "vicehook-api.h"

#include <algorithm>
#include <stdexcept>

namespace radio_subtitles::local {
namespace {

enum class Page { Main, Song, Subtitles, Broadcast, Local, More };
enum class Action { Language, Toggle, Name, Volume, Random, Quality, Directory, Scan, Rebuild, Song, Subtitles, Reload, Defaults, Probe, AmbientOpacity, RadioScale, PoliceScale, Broadcast, Source, Channel, ReloadStations, TuneStation, Local, More };

struct Entry {
    MenuRow row;
    Action action;
    bool Settings::*flag = nullptr;
    const net::Station* station = nullptr;
};

struct Menu {
    bool active = false;
    Page page = Page::Main;
    std::size_t selected = 0;
    std::size_t parent = 0;
    WORD input = 0;
    MenuButton back, resetVolume;
    bool volumeSelected = false;
    bool scaleSelected = false;
    bool waitForRelease = false;
    int repeatDirection = 0;
    ULONGLONG repeatAt = 0;
    bool naming = false;
    std::wstring name;
    std::wstring info;
    ULONGLONG expires = 0;
    bool reset = false;
};

Menu menu;
int inputOwner{};

SettingsKeys menuKeys() {
    return {menu.naming, menu.volumeSelected, menu.scaleSelected};
}

struct InputOwnerApi {
    using Push = int (WINAPI*)(HMODULE, const char*, std::uint32_t);
    using Check = BOOL (WINAPI*)(int);
    Push push{};
    Check pop{}, top{};
};
const InputOwnerApi& inputOwnerApi() {
    static const auto api = [] {
        InputOwnerApi result;
        const auto module = GetModuleHandleW(L"ViceHook.dll");
        if (module) {
            result.push = reinterpret_cast<InputOwnerApi::Push>(GetProcAddress(module, "inputOwnerPush"));
            result.pop = reinterpret_cast<InputOwnerApi::Check>(GetProcAddress(module, "inputOwnerPop"));
            result.top = reinterpret_cast<InputOwnerApi::Check>(GetProcAddress(module, "inputOwnerIsTop"));
            if (!result.push || !result.pop) result = {};
        }
        return result;
    }();
    return api;
}

bool isInputOwner() {
    const auto& api = inputOwnerApi();
    return !inputOwner || !api.top || api.top(inputOwner);
}

void updateInputOwner(bool active) {
    const auto& api = inputOwnerApi();
    if (active && !inputOwner && api.push) {
        HMODULE self{};
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&settingsOpen), &self)) {
            inputOwner = api.push(self, "RadioSubtitles menu", BLOCK_PAD_NAV);
            if (!inputOwner) logLine("[SelfRadio] Cannot claim menu input");
        } else {
            logLine("[SelfRadio] Cannot find menu module");
        }
    } else if (!active && inputOwner && api.pop) {
        if (!api.pop(inputOwner)) logLine("[SelfRadio] Menu input owner already released");
        inputOwner = 0;
    }
}

auto titles() { return std::array{radio_ui::pick(L"自电台", L"Self Radio"), radio_ui::pick(L"歌曲信息", L"Song details"), radio_ui::pick(L"字幕显示", L"Subtitles"), radio_ui::pick(L"网络广播", L"Internet radio"), radio_ui::pick(L"本地音乐", L"Local music"), radio_ui::pick(L"更多设置", L"More settings")}; }
auto quality() { return std::array{radio_ui::pick(L"保留", L"Keep"), radio_ui::pick(L"移除 H / HQ / SQ", L"Strip H / HQ / SQ"), radio_ui::pick(L"移除最后一段", L"Strip last part")}; }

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

void publishLevels(net::StationVolumes levels) {
    const std::lock_guard lock(state.mutex);
    state.stationVolumes=std::move(levels);
}

// 文件变化只更新增益表，读取失败时保留上次有效值。
void pollStationVolumes(ULONGLONG now) {
    static ULONGLONG next{};
    static fs::file_time_type last{};
    if (now<next) return;
    next=now+350;
    const auto folder=state.dir/"self-radio";
    const auto path=folder/"station-volumes.json";
    try {
        const auto stamp=fs::exists(path) ? fs::last_write_time(path) : fs::file_time_type{};
        if (stamp==last) return;
        publishLevels(net::readVolumes(folder));
        last=stamp;
    } catch (const std::exception& ex) {
        logError(ex.what(),path);
        next=now+5000;
    }
}

void changeStationVolume(const net::Station& station,int global,StationCommand command) {
    const auto level=net::stationVolume(state.stationVolumes,station.id,global);
    const int next=command==StationCommand::Reset ? net::FOLLOW_GLOBAL :
        std::clamp(level+(command==StationCommand::Lower ? -5 : 5),0,MAX_RADIO_VOLUME);
    if (next!=net::stationVolume(state.stationVolumes,station.id,net::FOLLOW_GLOBAL))
        publishLevels(net::saveVolume(state.dir/"self-radio",station.id,next));
}

std::wstring stationNameLabel(const net::Station& station,bool current) {
    auto name=wide(station.name);
    // 为右侧的全局值和调节箭头留出空间，兼顾中英文名称。
    int budget=current ? 26 : 29;
    for (std::size_t i=0;i<name.size();++i) {
        budget-=name[i]<128 ? 1 : 2;
        if (budget>=0) continue;
        if (i && IS_HIGH_SURROGATE(name[i-1])) --i;
        name.resize(i);
        name+=L"…";
        break;
    }
    return current ? L"● "+name : name;
}

std::vector<Entry> entries(const Snapshot& s) {
    const auto& v = s.options;
    std::vector<Entry> list;
    auto add = [&](std::wstring title, Action action, const wchar_t* description, std::wstring value = L"›", bool disabled = false) {
        list.push_back({{title, std::move(value), disabled, description}, action});
    };
    auto flag = [&](const wchar_t* title, bool Settings::*field, const wchar_t* description, bool disabled = false) {
        list.push_back({{title, v.*field ? radio_ui::pick(L"开", L"On") : radio_ui::pick(L"关", L"Off"), disabled, description}, Action::Toggle, field});
    };
    switch (menu.page) {
    case Page::Main:
        flag(radio_ui::pick(L"启用自电台", L"Enable Self Radio"), &Settings::enabled, radio_ui::pick(L"在电台轮盘中加入本地音乐与网络广播。", L"Add local music and live streams to the radio wheel."));
        add(radio_ui::pick(L"音源", L"Source"), Action::Source, radio_ui::pick(L"切换本地音乐和网络直播，广播无需扫描曲库。", L"Switch sources. Live radio needs no music scan."), v.online ? radio_ui::pick(L"网络广播", L"Internet radio") : radio_ui::pick(L"本地音乐", L"Local music"));
        add(radio_ui::pick(L"播放音量", L"Volume"), Action::Volume, radio_ui::pick(L"100% 为原始音量。超过后放大并限制峰值，最高 200%。", L"100% is normal. Higher levels soften peaks."), L"‹  " + std::to_wstring(v.volume) + L"%  ›");
        add(L"语言 / Language",Action::Language,radio_ui::pick(L"切换界面与原版字幕语言，本地歌词不变。",L"Switch UI and subtitles. Local lyrics stay unchanged."),v.english ? L"English" : L"简体中文");
        add(radio_ui::pick(L"本地音乐", L"Local music"), Action::Local, radio_ui::pick(L"选择音乐目录、扫描曲库，设置播放顺序和计时方式。", L"Choose a folder, scan songs and set play order."));
        add(radio_ui::pick(L"网络广播", L"Internet radio"), Action::Broadcast, radio_ui::pick(L"选择已勾选的频道，或重新载入桌面工具保存的配置。", L"Tune in or reload stations saved in RadioManager."));
        add(radio_ui::pick(L"歌曲信息", L"Song details"), Action::Song, radio_ui::pick(L"设置歌名、歌手和音质后缀的显示方式。", L"Choose how file names and artist names appear."));
        add(radio_ui::pick(L"字幕显示", L"Subtitles"), Action::Subtitles, radio_ui::pick(L"分别开关各类字幕，调整背景调度的显示效果。", L"Choose captions and adjust background dispatch."));
        add(radio_ui::pick(L"更多设置", L"More settings"), Action::More, radio_ui::pick(L"修改电台名称和隐藏电台，或恢复默认设置。", L"Change name, hidden station or reset."));
        break;
    case Page::Local:
        add(radio_ui::pick(L"音乐目录", L"Music folder"), Action::Directory, radio_ui::pick(L"选择音乐所在的文件夹，选好后请手动扫描。", L"Choose a folder, then scan it."), v.folder.empty() ? radio_ui::pick(L"选择文件夹", L"Browse") : v.folder.native(), s.scanning);
        flag(radio_ui::pick(L"包含子文件夹", L"Include subfolders"), &Settings::recursive, radio_ui::pick(L"扫描时也查找下级文件夹中的歌曲和歌词。", L"Look for music and lyrics in subfolders."), s.scanning);
        add(s.scanning ? radio_ui::pick(L"取消扫描", L"Cancel scan") : s.library->songs.empty() ? radio_ui::pick(L"扫描", L"Scan") : radio_ui::pick(L"重新扫描", L"Rescan"), Action::Scan,
            s.scanning ? radio_ui::pick(L"停止本次扫描，保留之前的曲库。", L"Stop scanning and keep your previous library.") : radio_ui::pick(L"更新曲库，添加或移除歌曲后请重新扫描。", L"Rescan after adding or removing songs."),
            s.scanning ? std::to_wstring(s.progress.done) + L" / " + std::to_wstring(s.progress.total)
                       : std::to_wstring(s.library->songs.size()) + radio_ui::pick(L" 首", L" songs"));
        add(radio_ui::pick(L"重建索引", L"Rebuild index"), Action::Rebuild, radio_ui::pick(L"忽略已有缓存，重新读取所有歌曲和歌词。", L"Read all music and lyrics again without the cache."), L"›", s.scanning);
        add(radio_ui::pick(L"播放顺序", L"Play order"), Action::Random, radio_ui::pick(L"随机打乱播放列表，顺序模式按文件路径播放。", L"Shuffle songs or play in file path order."), v.random ? radio_ui::pick(L"随机", L"Shuffle") : radio_ui::pick(L"顺序", L"In order"));
        flag(radio_ui::pick(L"切台后继续计时", L"Keep time while away"), &Settings::clock, radio_ui::pick(L"开启后切回时跟随电台进度，关闭后从离开处续播。", L"Keep playing in real time or resume where you left."));
        break;
    case Page::More:
        add(radio_ui::pick(L"电台名称", L"Station name"), Action::Name, radio_ui::pick(L"修改轮盘中的名称，可粘贴中文，按回车保存。", L"Edit the wheel name. Press Enter to save."), menu.naming ? menu.name + L"▏" : v.name);
#ifndef RADIO_PUBLIC_BUILD
        add(radio_ui::pick(L"原生音源诊断", L"Audio diagnostics"), Action::Probe, radio_ui::pick(L"记录原生混音日志，排查自电台无声或串台问题。", L"Log native audio to diagnose missing or mixed sound."), probeActive() ? radio_ui::pick(L"停止记录", L"Stop logging") : radio_ui::pick(L"开始记录", L"Start logging"));
#endif
        flag(radio_ui::pick(L"显示嗨土泥地俱乐部电台", L"Show Thrillbilly"), &Settings::unlockClub, radio_ui::pick(L"在轮盘中显示隐藏的原版电台，可与自电台共存。", L"Show the hidden station alongside Self Radio."));
        add(radio_ui::pick(L"重新载入全部配置", L"Reload all settings"), Action::Reload, radio_ui::pick(L"读取手动修改的配置文件，更新设置和快捷键。", L"Read settings and shortcuts from config.ini."), L"›", s.scanning);
        add(radio_ui::pick(L"恢复默认设置", L"Restore defaults"), Action::Defaults, radio_ui::pick(L"再次确认后恢复默认值，保留音乐目录和快捷键。", L"Confirm to reset. Folder and shortcuts are kept."), menu.reset ? radio_ui::pick(L"再次确认", L"Confirm") : L"›", s.scanning);
        break;
    case Page::Song:
        flag(radio_ui::pick(L"从文件名解析歌名和歌手", L"Use file names"), &Settings::useFilename, radio_ui::pick(L"按最后一个「 - 」拆分歌名和歌手，忽略音频标签。", L"Split at the final \" - \" and ignore audio tags."), s.scanning);
        flag(radio_ui::pick(L"歌手下划线转空格", L"Replace underscores"), &Settings::replaceUnderscore, radio_ui::pick(L"将文件名中歌手部分的下划线显示为空格。", L"Replace underscores in artist names with spaces."), !v.useFilename);
        add(radio_ui::pick(L"音质后缀", L"Quality suffix"), Action::Quality, radio_ui::pick(L"选择保留后缀、移除常见音质标记或最后一段。", L"Keep the suffix or remove it from the name."), quality()[static_cast<int>(v.quality)], !v.useFilename);
        break;
    case Page::Subtitles:
        flag(radio_ui::pick(L"全部字幕", L"All subtitles"), &Settings::subtitles, radio_ui::pick(L"控制本插件的所有字幕，不影响游戏自带字幕。", L"Only affects this mod's subtitles."));
        flag(radio_ui::pick(L"原版歌词", L"Radio lyrics"), &Settings::music, radio_ui::pick(L"显示原版电台歌曲的当前歌词和前后两句。", L"Show the current, previous and next lyrics."), !v.subtitles);
        flag(radio_ui::pick(L"电台节目", L"Radio shows"), &Settings::speech, radio_ui::pick(L"显示原版电台主持人和节目对白的字幕。", L"Show dialogue from radio hosts and guests."), !v.subtitles);
        flag(radio_ui::pick(L"播客", L"Podcasts"), &Settings::podcast, radio_ui::pick(L"显示点播节目的当前对白。", L"Show the current line of on-demand episodes."), !v.subtitles);
        flag(radio_ui::pick(L"自电台歌词", L"Local lyrics"), &Settings::localLyrics, radio_ui::pick(L"读取歌曲同目录下的同名 LRC 歌词文件。", L"Use matching LRC files from your music folder."), !v.subtitles);
        flag(radio_ui::pick(L"警用无线电（实验）", L"Police radio (beta)"), &Settings::police, radio_ui::pick(L"显示调度、警员和空警通报，可能漏报或误判。", L"Show dispatch, officers and air units. May miss calls."), !v.subtitles);
        add(radio_ui::pick(L"电台字幕大小", L"Radio subtitle size"), Action::RadioScale,
            radio_ui::pick(L"调整电台名、歌名和歌词大小，以屏幕中线为界向下扩展。", L"Scale station, song and lyric text downward from the middle."),
            L"‹  " + std::to_wstring(v.radioScale) + L"%  ›");
        add(radio_ui::pick(L"警用字幕大小", L"Police subtitle size"), Action::PoliceScale,
            radio_ui::pick(L"调整警用通报大小，以屏幕中线为界向上扩展。", L"Scale police captions upward from the middle."),
            L"‹  " + std::to_wstring(v.policeScale) + L"%  ›");
        flag(radio_ui::pick(L"背景调度", L"Background calls"), &Settings::ambient, radio_ui::pick(L"在玩家通报上方单独显示最新一条其他警情。", L"Show the latest unrelated call above the pursuit."), !v.subtitles || !v.police);
        add(radio_ui::pick(L"背景调度不透明度", L"Background opacity"), Action::AmbientOpacity, radio_ui::pick(L"仅调节黑色底板，设为 0% 时仍保留白字。", L"Adjust the panel only. Text remains visible at 0%."), L"‹  " + std::to_wstring(v.ambientOpacity) + L"%  ›",
            !v.subtitles || !v.police || !v.ambient);
        break;
    case Page::Broadcast: {
        const auto& catalog=*state.catalog;
        const auto* active=catalog.select(v.stationId);
        add(radio_ui::pick(L"当前频道", L"Current station"),Action::Channel,radio_ui::pick(L"左右切换频道并进入网络广播。", L"Use left or right to tune in."),active ? wide(active->name) : radio_ui::pick(L"无可用频道", L"None enabled"),!active);
        const auto& levels=state.stationVolumes;
        flag(radio_ui::pick(L"显示歌曲信息", L"Show song info"),&Settings::streamInfo,radio_ui::pick(L"有 ICY 信息时显示曲名和歌手。", L"Show the track and artist when available."));
        flag(radio_ui::pick(L"自动重连", L"Auto reconnect"),&Settings::reconnect,radio_ui::pick(L"播放中断后逐步延长重试间隔。", L"Retry dropped streams at increasing intervals."));
        add(radio_ui::pick(L"重新载入频道配置", L"Reload stations"),Action::ReloadStations,radio_ui::pick(L"读取外部工具修改的频道、排序和代理。", L"Read stations, order and proxy settings again."));
        for (const auto& channel : catalog.stations) {
            const bool current=v.online && active==&channel;
            const bool focus=menu.selected==list.size();
            const bool custom=levels.contains(channel.id);
            std::wstring value=custom ? L"" : radio_ui::pick(L"全局",L"Global");
            if (custom || focus) {
                if (!custom) value+=L" ";
                value+=std::to_wstring(net::stationVolume(levels,channel.id,v.volume))+L"%";
            }
            if (focus) value=L"‹"+value+L"›";
            add(stationNameLabel(channel,current),Action::TuneStation,
                radio_ui::pick(L"左右调节此台音量，R / X 恢复跟随全局。",L"Left/right: volume. R / X: use global volume."),value);
            list.back().station=&channel;
            list.back().row.currentStation=current;
            list.back().row.customVolume=custom;
        }
        break;
    }
    }
    return list;
}

void activate(const Entry& item, const Snapshot& s, int direction) {
    if (item.row.disabled) { message(radio_ui::pick(L"请先开启上级选项或等待扫描完成", L"Enable the parent option or wait for the scan.")); return; }
    auto v = s.options;
    switch (item.action) {
    case Action::Language: v.english=!v.english; menu.expires=0; break;
    case Action::Toggle: v.*item.flag = !(v.*item.flag); break;
    case Action::AmbientOpacity:
        v.ambientOpacity = std::clamp(v.ambientOpacity + direction * 5, 0, 100);
        break;
    case Action::RadioScale:
        v.radioScale = std::clamp(v.radioScale + direction * 5, 75, 200);
        break;
    case Action::PoliceScale:
        v.policeScale = std::clamp(v.policeScale + direction * 5, 75, 200);
        break;
    case Action::Random: v.random = !v.random; break;
    case Action::Quality: v.quality = static_cast<QualityMode>((static_cast<int>(v.quality) + direction + 3) % 3); break;
    case Action::Volume: v.volume = std::clamp(v.volume + direction * 5, 0, MAX_RADIO_VOLUME); break;
    case Action::Source: switchSource(); return;
    case Action::Channel: {
        const auto* channel=state.catalog->select(v.stationId, v.online ? direction : 0);
        if (!channel) return;
        v.stationId=channel->id;
        v.online=true;
        break;
    }
    case Action::ReloadStations: reloadStations(); return;
    case Action::TuneStation:
        v.stationId=item.station->id;
        v.online=true;
        break;
    case Action::Directory: chooseMusicFolder(); return;
    case Action::Scan:
    case Action::Rebuild:
        if (s.scanning) state.cancel = true;
        else if (!v.folder.is_absolute()) message(radio_ui::pick(L"请先选择音乐目录", L"Choose a music folder first"));
        else beginScan(item.action == Action::Rebuild);
        return;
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
            message(radio_ui::pick(L"已载入全部设置  ·  ", L"Settings loaded · ") + shortcutName(next.keys[0]));
        } catch (const std::exception& error) {
            logError(error.what(), state.dir / CONFIG_FILE);
            message(radio_ui::pick(L"配置无效，保留原有设置", L"Invalid settings. Keeping current values."));
        }
        return;
    }
    case Action::Local:
    case Action::More:
    case Action::Song:
    case Action::Subtitles:
    case Action::Broadcast:
        menu.parent = menu.selected;
        menu.selected = 0;
        switch (item.action) {
        case Action::Local: menu.page=Page::Local; break;
        case Action::More: menu.page=Page::More; break;
        case Action::Song: menu.page=Page::Song; break;
        case Action::Broadcast: menu.page=Page::Broadcast; break;
        default: menu.page=Page::Subtitles; break;
        }
        return;
    case Action::Defaults:
        if (!menu.reset) { menu.reset = true; message(radio_ui::pick(L"再次确认恢复设置，保留音乐目录", L"Confirm to reset. Music folder is kept.")); return; }
        v = Settings{};
        v.english = s.options.english;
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
        if (menu.name.find_first_not_of(L" \t") == std::wstring::npos) { message(radio_ui::pick(L"电台名不能为空", L"Enter a station name")); return; }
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
        if (!value) { message(radio_ui::pick(L"剪贴板中没有文字", L"No clipboard text")); return; }
        menu.name = copy;
        menu.name.resize((std::min)(menu.name.size(), menu.name.find_first_of(L"\r\n\t")));
        if (!menu.name.empty() && IS_HIGH_SURROGATE(menu.name.back())) menu.name.pop_back();
    } else if (menu.name.size() < 48 && !(combo & 0x600) && menuKeys().uses(vk)) {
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
        menu.reset=false;
        menu.expires=0;
        if (menu.naming) { menu.naming = false; return; }
        if (menu.page == Page::Main) menu.active = false;
        else { menu.page = Page::Main; menu.selected = menu.parent; }
        return;
    }
    if (menu.naming) { editName(combo, s.options); return; }
    const auto list = entries(s);
    menu.selected=std::min(menu.selected,list.size()-1);
    if (key == VK_UP || key == VK_GAMEPAD_DPAD_UP || key == VK_DOWN || key == VK_GAMEPAD_DPAD_DOWN) {
        const bool up = key == VK_UP || key == VK_GAMEPAD_DPAD_UP;
        menu.selected = (menu.selected + (up ? list.size() - 1 : 1)) % list.size();
        menu.reset = false;
        menu.expires = 0;
        return;
    }
    const auto& item = list[menu.selected];
    if (item.action==Action::TuneStation) {
        const auto command=stationCommand(combo);
        if (command==StationCommand::Tune) activate(item,s,1);
        else if (command!=StationCommand::None) changeStationVolume(*item.station,s.options.volume,command);
        return;
    }
    if (item.action == Action::RadioScale || item.action == Action::PoliceScale) {
        if (key == 'X' || key == VK_GAMEPAD_X) {
            auto v = s.options;
            if (item.action == Action::RadioScale) v.radioScale = 100;
            else v.policeScale = 100;
            if (v != s.options) applySettings(v);
            return;
        }
    }
    if (key == VK_RETURN || key == VK_GAMEPAD_A) { activate(item,s,1); return; }
    const bool left = key == VK_LEFT || key == VK_GAMEPAD_DPAD_LEFT;
    if (!left && key != VK_RIGHT && key != VK_GAMEPAD_DPAD_RIGHT) return;
    if (item.action == Action::Language || item.action == Action::Channel || item.action == Action::Source || item.action == Action::Toggle || item.action == Action::Volume ||
        item.action == Action::Random || item.action == Action::Quality || item.action == Action::AmbientOpacity ||
        item.action == Action::RadioScale || item.action == Action::PoliceScale)
        activate(item, s, left ? -1 : 1);
}

// 部分加载器不会把 Alt 组合键转发给 ViceHook，前台逐帧补读一次主键的按下沿。
bool menuKeyPressed(WORD combo) {
    static bool held{};
    const auto down = menuKeyDown;
    const bool pressed = down(LOBYTE(combo));
    const bool edge = pressed && !held;
    held = pressed;
    if (!edge) return false;
    const WORD flags = (down(VK_SHIFT) ? 0x100 : 0) | (down(VK_CONTROL) ? 0x200 : 0) |
        (down(VK_MENU) ? 0x400 : 0);
    return flags == (combo & 0x700);
}

WORD volumeKey(WORD input,const XINPUT_STATE& pad,ULONGLONG now) {
    // 同一按键只处理一次。切换光标后必须松开左右键，避免误调相邻项目。
    const bool adjustable = menu.volumeSelected || menu.scaleSelected;
    const bool fromPad=LOBYTE(input)==VK_GAMEPAD_X;
    const bool reset=menu.resetVolume.poll((pad.Gamepad.wButtons&XINPUT_GAMEPAD_X)!=0,fromPad,now);
    if (adjustable && fromPad && !reset) input=0;
    if (adjustable && reset && (!input || fromPad)) input=VK_GAMEPAD_X;
    if (adjustable) {
        const bool left=menuKeyDown(VK_LEFT) || (pad.Gamepad.wButtons&XINPUT_GAMEPAD_DPAD_LEFT);
        const bool right=menuKeyDown(VK_RIGHT) || (pad.Gamepad.wButtons&XINPUT_GAMEPAD_DPAD_RIGHT);
        const int direction=static_cast<int>(right)-static_cast<int>(left);
        const auto key=LOBYTE(input);
        const bool arrow=key==VK_LEFT || key==VK_RIGHT || key==VK_GAMEPAD_DPAD_LEFT || key==VK_GAMEPAD_DPAD_RIGHT;
        if (!direction) menu.waitForRelease=false;
        else if (input && !arrow) menu.waitForRelease=true;
        if (menu.waitForRelease && arrow) input=0;
        if (!direction || menu.waitForRelease) menu.repeatDirection=0;
        else if (menu.repeatDirection!=direction || now>=menu.repeatAt) {
            menu.repeatAt=now+(menu.repeatDirection==direction ? 95 : 400);
            menu.repeatDirection=direction;
            input=direction>0 ? VK_RIGHT : VK_LEFT;
        } else input=0;
    } else menu.repeatDirection=0;
    return input;
}

void render(HWND game, ULONGLONG now, const Snapshot& s) {
    std::vector<MenuRow> rows;
    const auto list = entries(s);
    menu.selected=std::min(menu.selected,list.size()-1);
    const auto action = list.at(menu.selected).action;
    menu.volumeSelected = action==Action::TuneStation;
    menu.scaleSelected = action==Action::RadioScale || action==Action::PoliceScale;
    for (const auto& entry : list) rows.push_back(entry.row);
    std::wstring status = std::to_wstring(s.library->songs.size()) + radio_ui::pick(L" 首歌曲   ·   ", L" songs · ") +
        std::to_wstring(s.library->withLyrics) + radio_ui::pick(L" 首有歌词   ·   设置自动保存", L" with lyrics · Auto-save");
    float progress = -1;
    if (s.scanning) {
        progress = s.progress.total ? float(s.progress.done) / float(s.progress.total) : 0;
        status = radio_ui::pick(L"扫描中   ", L"Scanning   ") + std::to_wstring(s.progress.done) + L" / " + std::to_wstring(s.progress.total);
    } else if (action == Action::Directory && !s.options.folder.empty())
        status = s.options.folder.native();
    else if (menu.page == Page::Broadcast) {
        const std::lock_guard lock(state.mutex);
        status=state.streamStatus.empty() ? radio_ui::pick(L"选中自电台后接入直播", L"Select Self Radio to start the stream") : state.streamStatus;
    }
    if (menu.naming) status = radio_ui::pick(L"输入名称或 Ctrl+V 粘贴中文，回车保存", L"Type or paste with Ctrl+V. Enter to save.");
    if (now < menu.expires) status = menu.info;
    drawSettings(game, titles()[static_cast<int>(menu.page)], rows, menu.selected, status,
        menu.volumeSelected ? radio_ui::pick(L"←→ 音量   Enter / A 收听   R / X 重置   Esc / B 返回",L"←→ Vol   Enter / A Tune   R / X Reset   Esc / B Back") :
        menu.scaleSelected ? radio_ui::pick(L"←→ 调整 5%   X 还原   Esc / B 返回", L"←→ 5% Steps   X Reset   Esc / B Back") :
        menu.page==Page::Main ? radio_ui::pick(L"↑↓ 选择    ←→ 调整    Enter / A 确认    Esc / B 关闭", L"↑↓ Move    ←→ Adjust    Enter / A Select    Esc / B Close") :
            radio_ui::pick(L"↑↓ 选择    ←→ 调整    Enter / A 确认    Esc / B 返回", L"↑↓ Move    ←→ Adjust    Enter / A Select    Esc / B Back"), progress);
}

}

// ViceHook 在脚本线程派发按键，操作放到下一帧执行，避免回调里访问文件。
bool settingsOpen() { return menu.active || state.panelRunning; }

void releaseSettingsInput() {
    if (!inputOwner) return;
    updateInputOwner(false);
}

bool captureSettingsKey(DWORD key, WORD modifiers) {
    if (!menu.active) return false;
    if (state.panelRunning || key > 255) return true;
    const WORD combo = static_cast<WORD>((modifiers << 8) | key);
    if (combo == (currentSettings().keys[0] & 0x7ff)) menu.input = 0xffff;
    else if (menuKeys().uses(key) || (key >= VK_GAMEPAD_A && key <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT))
        menu.input = combo;
    return true;
}

void updateSettings(HWND game, ULONGLONG now) {
    pollStationVolumes(now);
    WORD shortcut{};
    const bool ownsInput = isInputOwner();
    {
        const std::lock_guard lock(state.mutex);
        static ULONGLONG lastToggle{};
        shortcut = state.settings.keys[0] & 0x7ff;
        const bool pressed = menuKeyPressed(shortcut);
        const bool toggle = ownsInput && (state.togglePanel || menu.input == 0xffff || pressed);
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
    const bool active = game && menu.active && !state.panelRunning;
    updateInputOwner(active);
    if (!active || !ownsInput) {
        updateMenuWindow(nullptr, {});
        resetMenuActions();
        menu.input = 0;
        menu.repeatDirection = 0;
        return;
    }
    auto input = menu.input;
    // 仅在设置面板内补读手柄按键。
    XINPUT_STATE pad{};
    bool down=false;
    for (DWORD i=0;i<XUSER_MAX_COUNT;++i) {
        if (XInputGetState(i,&pad)==ERROR_SUCCESS) {
            down=(pad.Gamepad.wButtons & XINPUT_GAMEPAD_B)!=0;
            break;
        }
    }
    const bool forwarded=LOBYTE(input)==VK_GAMEPAD_B;
    if (menu.back.poll(down,forwarded,now)) input=VK_GAMEPAD_B;
    else if (forwarded) input=0;
    menu.input = 0;
    // 返回操作有可能在本帧关闭菜单，需在导航前处理游戏动作。
    protectMenuActions(menuKeys(), input, pad.Gamepad.wButtons, now);
    input=volumeKey(input,pad,now);
    try {
        if (input) navigate(input, snapshot());
        if (menu.active && !state.panelRunning) render(game, now, snapshot());
    } catch (const std::exception& error) {
        logError(error.what());
        message(radio_ui::pick(L"操作失败，请查看 ViceHook.log", L"Operation failed. See ViceHook.log"));
    }
    // 导航后再决定下一帧的拦截范围，关闭或弹出目录选择器时立即归还输入。
    if (!menu.active || state.panelRunning) {
        updateMenuWindow(nullptr, {});
        resetMenuActions();
        updateInputOwner(false);
        return;
    }
    blockGameInput(BLOCK_PAD_NAV);
    const MenuFilter filter{menuKeys(), true, shortcut};
    updateMenuWindow(game, filter);
    const WORD modifiers = (menuKeyDown(VK_SHIFT) ? 0x100 : 0) |
        (menuKeyDown(VK_CONTROL) ? 0x200 : 0) | (menuKeyDown(VK_MENU) ? 0x400 : 0);
    for (int vk = VK_BACK; vk <= VK_OEM_102; ++vk)
        if (filter.captures(vk, modifiers)) blockGameKey(vk);
}

}
