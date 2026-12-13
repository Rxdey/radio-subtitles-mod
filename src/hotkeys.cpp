#include "hotkeys.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <cctype>
#include <cstdio>
#include <stdexcept>

namespace radio_subtitles::local {
namespace {

constexpr std::array ACTIONS{"OpenSettings", "PreviousTrack", "NextTrack"};
constexpr std::pair<int, const char*> NAMES[]{
    {VK_LEFT,"Left"}, {VK_RIGHT,"Right"}, {VK_UP,"Up"}, {VK_DOWN,"Down"}, {VK_RETURN,"Enter"},
    {VK_SPACE,"Space"}, {VK_TAB,"Tab"}, {VK_PRIOR,"PageUp"}, {VK_NEXT,"PageDown"}, {VK_HOME,"Home"},
    {VK_END,"End"}, {VK_DELETE,"Delete"}, {VK_BACK,"Backspace"}, {VK_OEM_PLUS,"Plus"}, {VK_OEM_MINUS,"Minus"}
};

std::string trim(std::string_view value) {
    const auto a = value.find_first_not_of(" \t\r\n");
    if (a == value.npos) return {};
    return std::string(value.substr(a, value.find_last_not_of(" \t\r\n") - a + 1));
}

int number(std::string_view token, int base = 10) {
    int result{};
    auto end = token.data() + token.size();
    auto parsed = std::from_chars(token.data(), end, result, base);
    return parsed.ec == std::errc{} && parsed.ptr == end ? result : -1;
}

WORD parseKey(const std::string& text) {
    for (auto [code, name] : NAMES) if (!_stricmp(text.c_str(), name)) return static_cast<WORD>(code);
    if (text.size() == 1 && (std::isdigit(static_cast<unsigned char>(text[0])) ||
        (text[0] >= 'A' && text[0] <= 'Z'))) return static_cast<WORD>(text[0]);
    if (text.starts_with("F")) {
        const int n = number(std::string_view(text).substr(1));
        if (n >= 1 && n <= 24) return static_cast<WORD>(VK_F1 + n - 1);
    }
    if (text.starts_with("NUMPAD")) {
        const int n = number(std::string_view(text).substr(6));
        if (n >= 0 && n <= 9) return static_cast<WORD>(VK_NUMPAD0 + n);
    }
    if (text.starts_with("VK_")) {
        const int n = number(std::string_view(text).substr(3), 16);
        if (n > 0 && n < 255) return static_cast<WORD>(n);
    }
    throw std::runtime_error("Unknown keyboard key: " + text);
}

WORD parseCombo(std::string_view value) {
    WORD flags = 0;
    for (;;) {
        auto plus = value.find('+');
        std::string token = trim(value.substr(0, plus));
        for (auto& ch : token) if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        if (plus == value.npos) return static_cast<WORD>(flags | parseKey(token));
        const WORD bit = token == "CTRL" || token == "CONTROL" ? 0x200 :
            token == "ALT" ? 0x400 : token == "SHIFT" ? 0x100 : 0;
        if (!bit || (flags & bit)) throw std::runtime_error("Invalid keyboard modifier: " + token);
        flags |= bit;
        value.remove_prefix(plus + 1);
    }
}

}

bool validHotkeys(const Hotkeys& keys) {
    for (std::size_t i = 0; i < keys.size(); ++i) {
        // 旧配置由 Win32 控件写入，扩展键标志不影响实际组合键。
        const WORD combo = keys[i] & 0x7ff;
        const auto key = LOBYTE(combo);
        if (!(combo & 0x700) || key < VK_BACK || key == 255 || key == VK_INSERT || key == VK_ESCAPE ||
            key == VK_LWIN || key == VK_RWIN || (key >= VK_SHIFT && key <= VK_MENU) ||
            (key >= VK_LSHIFT && key <= VK_RMENU) || (key >= VK_GAMEPAD_A && key <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT) ||
            combo == (CTRL_SHIFT | VK_F2) || combo == (CTRL_SHIFT | VK_F4) || combo == (0x400 | VK_F4)) return false;
        for (std::size_t j = 0; j < i; ++j) if ((keys[j] & 0x7ff) == combo) return false;
    }
    return true;
}

std::string hotkeyText(WORD combination) {
    std::string result;
    if (combination & 0x200) result += "Ctrl+";
    if (combination & 0x100) result += "Shift+";
    if (combination & 0x400) result += "Alt+";
    const auto vk = LOBYTE(combination);
    for (auto [code, name] : NAMES) if (vk == code) return result + name;
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return result + static_cast<char>(vk);
    if (vk >= VK_F1 && vk <= VK_F24) return result + "F" + std::to_string(vk - VK_F1 + 1);
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return result + "NumPad" + std::to_string(vk - VK_NUMPAD0);
    char code[8]{};
    std::snprintf(code, sizeof(code), "VK_%02X", unsigned(vk));
    return result + code;
}

Hotkeys readHotkeys(const fs::path& dir) {
    std::ifstream in(dir / HOTKEY_FILE, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open self-radio-hotkeys.ini");
    return parseHotkeys(in);
}

Hotkeys parseHotkeys(std::istream& in) {
    Hotkeys keys{};
    std::string line;
    while (std::getline(in, line)) {
        if (line.starts_with("\xef\xbb\xbf")) line.erase(0, 3);
        line = trim(line.substr(0, line.find_first_of(";#")));
        if (line.empty() || !_stricmp(line.c_str(), "[Hotkeys]")) continue;
        const auto eq = line.find('=');
        const auto name = trim(line.substr(0, eq));
        const auto it = std::find_if(ACTIONS.begin(), ACTIONS.end(),
            [&](const char* action) { return !_stricmp(action, name.c_str()); });
        if (eq == line.npos || it == ACTIONS.end()) throw std::runtime_error("Invalid hotkey entry: " + name);
        auto& slot = keys[it - ACTIONS.begin()];
        if (slot) throw std::runtime_error("Duplicate hotkey entry: " + name);
        slot = parseCombo(std::string_view(line).substr(eq + 1));
    }
    if (in.bad() || !validHotkeys(keys)) throw std::runtime_error("Missing, reserved or conflicting hotkeys");
    return keys;
}

void writeHotkeys(const fs::path& dir, const Hotkeys& keys) {
    if (!validHotkeys(keys)) throw std::runtime_error("Cannot save invalid hotkeys");
    const auto path = dir / HOTKEY_FILE;
    const auto temp = dir / L"self-radio-hotkeys.ini.tmp";
    std::ofstream out(temp, std::ios::trunc | std::ios::binary);
    out << "; Ctrl, Shift, Alt + key. Reload from the in-game hotkeys menu.\n[Hotkeys]\n";
    for (std::size_t i = 0; i < keys.size(); ++i) out << ACTIONS[i] << '=' << hotkeyText(keys[i]) << '\n';
    out.close();
    if (!out || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Cannot save self-radio-hotkeys.ini");
}

}
