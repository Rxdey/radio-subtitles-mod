#pragma once
#include "self-radio.h"

namespace radio_subtitles::local {

// 一次混音处理 256 帧。生产端在播放线程解码，消费端只拷贝已转换好的声道。
inline constexpr unsigned MIX_RATE = 48000;
inline constexpr unsigned MIX_FRAMES = 256;
struct MixerBlock {
    std::array<float, MIX_FRAMES> left{};
    std::array<float, MIX_FRAMES> right{};
    unsigned valid = 0;
};

class MixerStream {
public:
    MixerStream(const Song& song, int offsetMs);
    ~MixerStream();
    int update(int volume);
    int positionMs() const noexcept;
    bool pull(unsigned tick, MixerBlock& output) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
