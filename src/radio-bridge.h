#pragma once

#include "mixer-stream.h"
#include <algorithm>

namespace radio_subtitles::local {

// 解码器始终由创建它的音频工作线程持有。驻留端只向回调请求一帧 PCM。
using PullAudio = BOOL (WINAPI*)(void*, unsigned, float*, float*, unsigned*) noexcept;
struct AudioFeed {
    void* context{};
    PullAudio read{};

    AudioFeed() = default;
    AudioFeed(void* token, PullAudio fn) : context(token), read(fn) {}
    AudioFeed(MixerStream* stream) : context(stream), read(pullLocal) {}

    static BOOL WINAPI pullLocal(void* token, unsigned tick, float* left, float* right, unsigned* valid) noexcept {
        MixerBlock block{};
        if (!static_cast<MixerStream*>(token)->pull(tick, block)) return FALSE;
        std::copy_n(block.left.data(), MIX_FRAMES, left);
        std::copy_n(block.right.data(), MIX_FRAMES, right);
        *valid = block.valid;
        return TRUE;
    }

    bool pull(unsigned tick, MixerBlock& block) const noexcept {
        return context && read && read(context, tick, block.left.data(), block.right.data(), &block.valid);
    }
};

// 所有切换均在混音器独占锁内执行。重载后的旧线程可能仍在解码或延迟解绑。
struct FeedOwner {
    ULONGLONG generation{};
    AudioFeed source{};

    ULONGLONG takeOver() noexcept {
        source = {};
        return ++generation;
    }
    void change(ULONGLONG client, void* token, PullAudio fn) noexcept {
        if (client != generation) return;
        if (fn) source = {token, fn};
        else if (source.context == token) source = {};
    }
};

using ChangeFeed = void (WINAPI*)(ULONGLONG, void*, PullAudio);
using WheelTick = int (WINAPI*)(std::uintptr_t, BOOL, const wchar_t*, const char*, const char*,
    BOOL, BOOL, BOOL, const wchar_t*, BOOL*, const wchar_t**);

struct RadioBridge {
    ULONGLONG generation{};
    ChangeFeed change{};
    WheelTick tick{};
    void (WINAPI* scene)(ULONGLONG, BOOL, BOOL){};
};

}
