#pragma once
#include <Windows.h>
namespace radio_subtitles::local {
// 同一次手柄按键可能同时收到 XInput 和 ViceHook 通知，也可能相差一帧。
struct MenuButton {
    bool held=false,callbackOnly=false;
    unsigned long long ignoreUntil=0;
    bool poll(bool down,bool forwarded,unsigned long long now) {
        const bool edge=down && !held;
        const bool fallback=forwarded && !held && !down && now>=ignoreUntil;
        held=down;
        if (!fallback && (!edge || (callbackOnly && now<ignoreUntil))) return false;
        callbackOnly=fallback;
        ignoreUntil=now+140;
        return true;
    }
};
enum class StationCommand { None, Tune, Lower, Raise, Reset };

// 仅在频道列表内使用，避免 X 触发轮盘的切换音源操作。
inline StationCommand stationCommand(WORD combo) {
    switch (combo) {
    case VK_RETURN: case VK_GAMEPAD_A: return StationCommand::Tune;
    case VK_LEFT: case VK_GAMEPAD_DPAD_LEFT: return StationCommand::Lower;
    case VK_RIGHT: case VK_GAMEPAD_DPAD_RIGHT: return StationCommand::Raise;
    case 'R': case VK_GAMEPAD_X: return StationCommand::Reset;
    default: return StationCommand::None;
    }
}

// 只在轮盘内接受新按下的键。打开时已踩住的油门、刹车必须先松开。
struct RadioKeys {
    enum Command { None, Previous, Next, Switch };
    bool active{},left{},right{},button{};
    Command poll(bool enabled,unsigned lt,unsigned rt,bool source) {
        const bool l=lt>(left?45u:160u), r=rt>(right?45u:160u);
        Command cmd=None;
        if (active && enabled) {
            if (source && !button) cmd=Switch;
            else if (!source && l!=r && ((!left && l)||(!right && r))) cmd=l?Previous:Next;
        }
        active=enabled;
        left=l;
        right=r;
        button=source;
        return cmd;
    }
};
}
