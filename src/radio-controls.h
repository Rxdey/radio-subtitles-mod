#pragma once
namespace radio_subtitles::local {
// 同一次 B 按键可能同时收到 XInput 和 ViceHook 通知，也可能相差一帧。
struct MenuBack {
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
