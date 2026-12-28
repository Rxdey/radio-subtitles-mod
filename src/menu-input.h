#pragma once

#include "settings-input.h"

namespace radio_subtitles::local {

// 仅由脚本线程更新。窗口线程只过滤消息，不直接调用菜单或游戏接口。
void updateMenuWindow(HWND window, MenuFilter filter);
void protectMenuActions(SettingsKeys keys, WORD input, WORD buttons, ULONGLONG now);
void resetMenuActions();
bool menuKeyDown(int key);

}
