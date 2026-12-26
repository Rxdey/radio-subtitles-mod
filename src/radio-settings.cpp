#include "hotkeys.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>
#include <stdexcept>

namespace radio_subtitles::local {
namespace {

Settings legacySettings(const fs::path& dir) {
    Settings result;
    const auto path = dir / L"self-radio.cfg";
    if (!fs::exists(path)) return result;
    std::ifstream in(path, std::ios::binary);
    std::string name, folder, schema;
    int quality = 0;
    in >> schema >> std::quoted(folder) >> std::quoted(name)
       >> result.enabled >> result.recursive >> result.random >> result.clock >> result.volume
       >> result.useFilename >> result.replaceUnderscore >> quality >> result.subtitles >> result.music
       >> result.speech >> result.localLyrics >> result.police;
    for (auto& key : result.keys) in >> key;
    if (!in || schema != "SelfRadio1" || quality < 0 || quality > 2 || name.empty() ||
        result.volume < 0 || result.volume > MAX_RADIO_VOLUME) {
        throw std::runtime_error("Invalid self-radio.cfg");
    }
    // 旧配置末尾可能带有音频输出标记；独立播放已移除，忽略该字段。
    bool legacyAudio{};
    in >> std::ws;
    if (!in.eof() && !(in >> legacyAudio)) throw std::runtime_error("Invalid audio output setting");
    result.name = wide(name);
    result.folder = wide(folder);
    result.quality = static_cast<QualityMode>(quality);
    return result;
}

std::string strip(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == text.npos) return {};
    return std::string(text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1));
}

std::string lower(std::string text) {
    for (auto& c : text) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return text;
}

using Field = std::pair<std::string, std::string>;
std::vector<Field> fields(const Settings& v) {
    auto flag = [](bool value) { return value ? "true" : "false"; };
    constexpr std::array SUFFIXES{"keep", "known", "last"};
    return {
        {"General.Language", v.english ? "en-US" : "zh-CN"},
        {"Radio.Enabled", flag(v.enabled)}, {"Radio.Name", utf8(v.name)},
        {"Radio.Logo", utf8(v.logo.native())}, {"Radio.UnlockThrillbilly", flag(v.unlockClub)},
        {"Broadcast.Online",flag(v.online)}, {"Broadcast.Station",v.stationId},
        {"Broadcast.ShowTitle",flag(v.streamInfo)}, {"Broadcast.Reconnect",flag(v.reconnect)},
        {"Music.Folder", utf8(v.folder.native())}, {"Music.Recursive", flag(v.recursive)},
        {"Music.Shuffle", flag(v.random)}, {"Music.RadioClock", flag(v.clock)},
        {"Music.Volume", std::to_string(v.volume)},
        {"Metadata.UseFilename", flag(v.useFilename)}, {"Metadata.ReplaceUnderscore", flag(v.replaceUnderscore)},
        {"Metadata.QualitySuffix", SUFFIXES.at(static_cast<int>(v.quality))},
        {"Subtitles.Enabled", flag(v.subtitles)}, {"Subtitles.Radio", flag(v.speech)},
        {"Subtitles.Podcast", flag(v.podcast)}, {"Subtitles.Music", flag(v.music)},
        {"Subtitles.SelfRadio", flag(v.localLyrics)}, {"Subtitles.Police", flag(v.police)},
        {"Subtitles.AmbientDispatch", flag(v.ambient)},
        {"Subtitles.AmbientOpacity", std::to_string(v.ambientOpacity)},
        {"Subtitles.RadioScale", std::to_string(v.radioScale)},
        {"Subtitles.PoliceScale", std::to_string(v.policeScale)},
        {"Diagnostics.PoliceCapture", flag(v.policeCapture)},
        {"Hotkeys.OpenSettings", hotkeyText(v.keys[0])}, {"Hotkeys.PreviousTrack", hotkeyText(v.keys[1])},
        {"Hotkeys.NextTrack", hotkeyText(v.keys[2])}
    };
}

void parse(Settings& v, const std::string& key, const std::string& raw) {
    const auto value = lower(raw);
    constexpr std::pair<const char*, bool Settings::*> FLAGS[]{
        {"radio.enabled",&Settings::enabled}, {"radio.unlockthrillbilly",&Settings::unlockClub},
        {"broadcast.online",&Settings::online}, {"broadcast.showtitle",&Settings::streamInfo},
        {"broadcast.reconnect",&Settings::reconnect},
        {"music.recursive",&Settings::recursive}, {"music.shuffle",&Settings::random},
        {"music.radioclock",&Settings::clock}, {"metadata.usefilename",&Settings::useFilename},
        {"metadata.replaceunderscore",&Settings::replaceUnderscore}, {"subtitles.enabled",&Settings::subtitles},
        {"subtitles.radio",&Settings::speech}, {"subtitles.podcast",&Settings::podcast},
        {"subtitles.music",&Settings::music}, {"subtitles.selfradio",&Settings::localLyrics},
        {"subtitles.police",&Settings::police}, {"diagnostics.policecapture",&Settings::policeCapture}
    };
    for (auto [name, member] : FLAGS) {
        if (key != name) continue;
        if (value == "true" || value == "1") v.*member = true;
        else if (value == "false" || value == "0") v.*member = false;
        else throw std::runtime_error("Invalid switch: " + key);
        return;
    }
    if (key == "general.language") {
        if (value!="en-us" && value!="zh-cn") throw std::runtime_error("Invalid language");
        v.english=value=="en-us";
    } else if (key == "broadcast.station") v.stationId = raw;
    else if (key == "radio.name") {
        v.name = wide(raw);
        if (v.name.empty() || v.name.size() > 48) throw std::runtime_error("Invalid radio name");
    } else if (key == "radio.logo") v.logo = wide(raw);
    else if (key == "music.folder") v.folder = wide(raw);
    else if (key == "radio.audiomode") {
        // 独立播放已移除，旧配置中的 AudioMode 不再生效。
        if (value != "native" && value != "independent") throw std::runtime_error("Invalid AudioMode");
    } else if (key == "metadata.qualitysuffix") {
        if (value != "keep" && value != "known" && value != "last") throw std::runtime_error("Invalid QualitySuffix");
        v.quality = value == "keep" ? QualityMode::Keep : value == "known" ? QualityMode::Known : QualityMode::Last;
    } else if (key == "subtitles.ambientdispatch") {
        // 沿用旧版隐藏偏好，其余显示模式统一迁移到独立背景行。
        if (value == "dim" || value == "normal" || value == "true" || value == "1") v.ambient = true;
        else if (value == "hide" || value == "false" || value == "0") v.ambient = false;
        else throw std::runtime_error("Invalid AmbientDispatch");
    } else if (key == "music.volume" || key == "subtitles.ambientopacity" ||
               key == "subtitles.radioscale" || key == "subtitles.policescale") {
        const bool scale = key == "subtitles.radioscale" || key == "subtitles.policescale";
        auto& percent = key == "music.volume" ? v.volume :
                        key == "subtitles.ambientopacity" ? v.ambientOpacity :
                        key == "subtitles.radioscale" ? v.radioScale : v.policeScale;
        const int minimum = scale ? 75 : 0;
        const int maximum = key == "music.volume" ? MAX_RADIO_VOLUME :
                            key == "subtitles.ambientopacity" ? 100 : 200;
        const auto end = value.data() + value.size();
        const auto n = std::from_chars(value.data(), end, percent);
        if (n.ec != std::errc{} || n.ptr != end || percent < minimum || percent > maximum)
            throw std::runtime_error("Invalid percentage: " + key);
    } else throw std::runtime_error("Unknown config entry: " + key);
}

Settings readIni(const fs::path& path, bool allowKeyFallback = false) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open config.ini");
    Settings v;
    std::set<std::string> seen;
    std::string section, line;
    std::stringstream keys;
    while (std::getline(input, line)) {
        if (line.starts_with("\xef\xbb\xbf")) line.erase(0, 3);
        line = strip(line);
        if (line.empty() || line.front() == ';' || line.front() == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            section = lower(strip(line.substr(1, line.size() - 2)));
            continue;
        }
        if (section == "hotkeys") { keys << line << '\n'; continue; }
        const auto eq = line.find('=');
        const auto key = section + "." + lower(strip(line.substr(0, eq)));
        if (eq == line.npos || !seen.insert(key).second || line.find('\0') != line.npos)
            throw std::runtime_error("Malformed or duplicate setting: " + key);
        parse(v, key, strip(line.substr(eq + 1)));
    }
    if (input.bad() || seen.empty()) throw std::runtime_error("Incomplete config.ini");
    try {
        v.keys = parseHotkeys(keys);
    } catch (const std::exception& error) {
        if (!allowKeyFallback) throw;
        logError(error.what(), path);
        logError("Using default shortcuts until the config is corrected");
    }
    return v;
}

}

Settings loadSettings(const fs::path& dir, bool allowKeyFallback) {
    if (fs::exists(dir / CONFIG_FILE)) return readIni(dir / CONFIG_FILE, allowKeyFallback);
    auto v = legacySettings(dir);
    v.podcast = v.speech;
    if (fs::exists(dir / HOTKEY_FILE)) v.keys = readHotkeys(dir);
    if (!validHotkeys(v.keys)) throw std::runtime_error("Invalid legacy hotkeys");
    // 只在迁移时替换旧默认键，不能覆盖已经自定义的组合键。
    if ((v.keys[0] & 0x7ff) == (CTRL_SHIFT | VK_F7)) {
        auto next = v.keys;
        next[0] = CTRL_ALT | '7';
        if (validHotkeys(next)) v.keys = next;
        else logError("Ctrl+Alt+7 already used by track controls, retaining legacy shortcut");
    }
    for (auto& k : v.keys) k &= 0x7ff;
    return v;
}

void saveSettings(const fs::path& dir, const Settings& options) {
    if (!validHotkeys(options.keys)) throw std::runtime_error("Invalid hotkeys");
    const auto path = dir / CONFIG_FILE;
    fs::create_directories(path.parent_path());
    auto temp = path;
    temp += ".tmp";
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out << "; UTF-8  自电台与字幕。修改后请在设置中重新载入，或重启游戏。\n"
           "; Logo 相对本文件，换图后需重启游戏，留空关闭。音频输出固定为游戏原生混音，旧 AudioMode 配置会忽略。\n"
           "; 音量 0 至 200，100 为原始音量。QualitySuffix 可选 keep / known / last。\n"
           "; Police 可单独关闭实验性警用字幕。PoliceCapture 仅用于诊断，会产生大量日志。\n"
           "; 背景调度 AmbientDispatch 可选 true / false，AmbientOpacity 设置黑底不透明度（0–100），不影响白字。\n"
           "; RadioScale 与 PoliceScale 设置电台字幕和警用字幕大小（75–200，100 为默认）。\n"
           "; Broadcast.Online 使用网络音源，Station 为频道 ID，ShowTitle 显示曲名，Reconnect 开启重连。\n"
           "; 快捷键只在此文件编辑，7 为主键盘，NumPad7 为数字小键盘。\n";
    std::string section;
    for (const auto& [key, value] : fields(options)) {
        const auto pos = key.find('.');
        if (section != key.substr(0, pos)) {
            section = key.substr(0, pos);
            out << "\n[" << section << "]\n";
        }
        out << key.substr(pos + 1) << '=' << value << '\n';
    }
    out.close();
    if (!out || readIni(temp) != options ||
        !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Cannot save config.ini");
}

void saveMenuChanges(const fs::path& dir, const Settings& previous, const Settings& options) {
    // 面板只更新本次改过的字段，外部手动编辑的快捷键和路径不能被旧快照覆盖。
    auto disk = fs::exists(dir / CONFIG_FILE) ? readIni(dir / CONFIG_FILE) : previous;
    const auto before = fields(previous);
    const auto after = fields(options);
    for (std::size_t i = 0; i < after.size(); ++i) {
        if (before[i] != after[i] && !after[i].first.starts_with("Hotkeys."))
            parse(disk, lower(after[i].first), strip(after[i].second));
    }
    saveSettings(dir, disk);
}

}
