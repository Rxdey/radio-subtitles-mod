#pragma once

#include <cstdint>

namespace radio_subtitles::local {

// 同一电台内切歌时同步切换两个文本键，避免游戏继续使用上一首的缓存。
struct WheelSongKeys {
    static constexpr unsigned TITLE = 0x70C50EA3;
    static constexpr unsigned ARTIST = 0x397BD488;
    static constexpr unsigned ALT_TITLE = 0x6A971F0B;
    static constexpr unsigned ALT_ARTIST = 0x6811E7AD;

    bool alternate{};
    unsigned title() const { return alternate ? ALT_TITLE : TITLE; }
    unsigned artist() const { return alternate ? ALT_ARTIST : ARTIST; }
    static int field(unsigned id) {
        if (id == TITLE || id == ALT_TITLE) return 1;
        if (id == ARTIST || id == ALT_ARTIST) return 2;
        return 0;
    }
};

}
