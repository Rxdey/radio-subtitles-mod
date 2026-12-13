#pragma once
#include "self-radio.h"

namespace radio_subtitles::local {

using Hotkeys = std::array<WORD, 3>;
inline constexpr auto HOTKEY_FILE = L"self-radio-hotkeys.ini";

bool validHotkeys(const Hotkeys& keys);
std::string hotkeyText(WORD combination);
Hotkeys parseHotkeys(std::istream& in);
Hotkeys readHotkeys(const fs::path& dir);
void writeHotkeys(const fs::path& dir, const Hotkeys& keys);

}
