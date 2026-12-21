#include "radio-controls.h"
#include "language.h"
#include "settings-hud.h"
#include "radio-state.h"
#include "vicehook-api.h"
#include <Xinput.h>

namespace radio_subtitles::local {
bool recentStationQuery();

void pollRadioControls(std::uintptr_t game,bool allowed,bool tuned) {
    static RadioKeys keys;
    // 歌名可能只在轮盘展开时查询一次，锁定到本次轮盘关闭或离开自电台。
    if (!allowed || !tuned || !radioWheelOpen(game)) { keys={}; return; }
    if (!keys.active && !recentStationQuery()) return;
    XINPUT_STATE pad{};
    for (DWORD i=0;i<XUSER_MAX_COUNT;++i) if (XInputGetState(i,&pad)==ERROR_SUCCESS) break;
    const auto down=[](int key){return (GetAsyncKeyState(key)&0x8000)!=0;};
    const auto& p=pad.Gamepad;
    const bool plain=!down(VK_CONTROL) && !down(VK_MENU) && !down(VK_SHIFT);
    const auto command=keys.poll(true,plain && down(VK_OEM_COMMA) ? 255 : p.bLeftTrigger,
        plain && down(VK_OEM_PERIOD) ? 255 : p.bRightTrigger,(plain && down(VK_NEXT)) || (p.wButtons & XINPUT_GAMEPAD_X));
    const auto options=currentSettings();
    drawText(options.online ? radio_ui::pick("LT / 逗号  上一台     X / PgDn  切换音源     RT / 句号  下一台", "LT / ,  Previous     X / PgDn  Source     RT / .  Next") :
        radio_ui::pick("LT / 逗号  上一首     X / PgDn  切换音源     RT / 句号  下一首", "LT / ,  Previous     X / PgDn  Source     RT / .  Next"),.5f,.88f,.017f,0xFFFFFFFF,1);
    try {
        if (command==RadioKeys::Switch) switchSource();
        if (command==RadioKeys::Previous || command==RadioKeys::Next)
            stepStation(command==RadioKeys::Previous?-1:1);
    } catch (const std::exception& e) {
        logError(e.what());
        showNotification(radio_ui::pick("切换失败，请检查自电台配置", "Check your Self Radio settings"));
    }
}
}
