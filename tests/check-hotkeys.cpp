#include "hotkeys.h"
#include "settings-input.h"
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace radio_subtitles::local;

namespace {

// 普通导航不占用驾驶、菜单快捷键及其他页面的重置键。
constexpr SettingsKeys NAVIGATION{}, STATION{false, true, false}, SCALE{false, false, true}, NAMING{true, false, false};
static_assert(NAVIGATION.uses(VK_LEFT) && NAVIGATION.uses(VK_DOWN) && NAVIGATION.uses(VK_RETURN) &&
              NAVIGATION.uses(VK_BACK) && NAVIGATION.uses(VK_ESCAPE));
static_assert(!NAVIGATION.uses('W') && !NAVIGATION.uses('7') && !NAVIGATION.uses(VK_CONTROL) &&
              !NAVIGATION.uses(VK_MENU) && !NAVIGATION.uses('R') && !NAVIGATION.uses('X'));
static_assert(STATION.uses('R') && !STATION.uses('X') && SCALE.uses('X') && !SCALE.uses('R'));
static_assert(NAMING.uses('W') && NAMING.uses('V') && NAMING.uses(VK_SPACE) && NAMING.uses(VK_OEM_MINUS) &&
              !NAMING.uses(VK_LEFT) && !NAMING.uses(VK_F2) && !NAMING.uses(VK_LBUTTON));

void expect(bool pass, const char* message) {
    if (!pass) throw std::runtime_error(message);
}

void checkInvalid(const fs::path& dir, const std::string& body) {
    std::ofstream(dir / HOTKEY_FILE) << body;
    try {
        readHotkeys(dir);
    } catch (const std::runtime_error& error) {
        std::cout << "Rejected as expected: " << error.what() << '\n';
        return;
    }
    throw std::runtime_error("Invalid shortcut file was accepted");
}

}

int main() {
    try {
        // 测试文件只放在 build 下独立目录，不触碰玩家设置。
        const auto dir = fs::absolute(L"check-hotkeys-fixture");
        fs::create_directories(dir);
        const auto defaults = Settings{}.keys;
        writeHotkeys(dir, defaults);
        const auto normalized = readHotkeys(dir);
        for (std::size_t i = 0; i < defaults.size(); ++i)
            expect((defaults[i] & 0x7ff) == normalized[i], "Legacy key conversion");
        expect(hotkeyText(normalized[0]) == "Ctrl+Alt+7", "Default menu binding");
        std::ofstream(dir / HOTKEY_FILE, std::ios::binary) <<
            "\xef\xbb\xbf[hotkeys]\r\n OpenSettings = alt + f10 ; menu\r\n"
            "PreviousTrack = Ctrl + PageUp\nNextTrack=SHIFT+NumPad8\n";
        auto custom = readHotkeys(dir);
        expect(custom == Hotkeys{0x400 | VK_F10, 0x200 | VK_PRIOR, 0x100 | VK_NUMPAD8}, "Read custom shortcuts");
        writeHotkeys(dir, custom);
        expect(readHotkeys(dir) == custom, "Write custom shortcuts");
        const std::string songs = "\nPreviousTrack=Ctrl+Left\nNextTrack=Ctrl+Right\n";
        for (const auto* value : {"F8", "Ctrl+Shift+F2", "Alt+F4", "Ctrl+Insert", "Ctrl+Left", "Alt+Unknown",
                                  "Alt+F0", "Ctrl+Ctrl+F8", "Shift+F9\nOpenSettings=Ctrl+F8"})
            checkInvalid(dir, std::string("OpenSettings=") + value + songs);
        checkInvalid(dir, songs);
        std::cout << "Checked self-radio-hotkeys.ini and legacy hotkeys.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
