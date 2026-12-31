#pragma once
#include "radio-gain.h"

namespace radio_subtitles::local {

// 一次混音处理 256 帧。生产端在播放线程解码，消费端只拷贝已转换好的声道。
inline constexpr unsigned MIX_RATE = 48000;
inline constexpr unsigned MIX_FRAMES = 256;
struct MixerBlock {
    std::array<float, MIX_FRAMES> left{};
    std::array<float, MIX_FRAMES> right{};
    unsigned valid = 0;
    void applyVolume(int percent) noexcept {
        const RadioGain gain(percent);
        for (unsigned i=0;i<valid;++i) gain.apply(left[i],right[i]);
    }
};

class MixerStream {
public:
    MixerStream(const Song& song, int offsetMs, bool (*cancelSeek)() = nullptr);
    ~MixerStream();
    int update(int volume);
    int positionMs() const noexcept;
    // 仅在解绑并等待所有混音回调退出后调用。
    void resetMixTick() noexcept;
    bool pull(unsigned tick, MixerBlock& output) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
