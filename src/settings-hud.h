#pragma once

#include "local-runtime.h"
#include <vector>

namespace radio_subtitles::local {

struct MenuRow {
    std::wstring title;
    std::wstring value;
    bool disabled = false;
    const wchar_t* description;
    bool currentStation = false;
    bool customVolume = false;
};

void drawSettings(HWND game, const std::wstring& title, const std::vector<MenuRow>& rows,
    std::size_t selected, const std::wstring& status, const std::wstring& hint, float progress);
std::wstring shortcutName(WORD key);
bool settingsOpen();
bool captureSettingsKey(DWORD key, WORD modifiers);
void releaseSettingsInput();
void updateSettings(HWND game, ULONGLONG now);
void chooseMusicFolder();
void applySettings(const Settings& settings, bool fromFile = false);

}
