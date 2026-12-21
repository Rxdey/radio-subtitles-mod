#pragma once
#include "self-radio.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace radio_subtitles::local {

// 低电平按比例放大，高峰平滑收敛到满幅。左右声道共用增益，保持声像。
class RadioGain {
    static constexpr float KNEE = .75f;
    float gain_;
    float curve_;
public:
    explicit RadioGain(int percent) noexcept
        : gain_(std::clamp(percent,0,MAX_RADIO_VOLUME)/100.f),
          curve_(gain_>1.f ? (gain_-1.f)/((1.f-KNEE)*(gain_-KNEE)) : 0.f) {}

    void apply(float& left,float& right) const noexcept {
        left*=gain_;
        right*=gain_;
        if (gain_<=1.f) return;
        const float peak=std::max(std::abs(left),std::abs(right));
        if (peak<=KNEE) return;
        const float excess=peak-KNEE;
        const float scale=std::min(1.f,KNEE+excess/(1.f+curve_*excess))/peak;
        left*=scale;
        right*=scale;
    }

    // 独立播放使用交错 16 位 PCM，按帧处理，避免短整型溢出。
    void boostPcm(std::vector<BYTE>& data,unsigned channels) const noexcept {
        if (gain_<=1.f || (channels!=1 && channels!=2)) return;
        const auto stride=channels*sizeof(short);
        for (std::size_t i=0;i+stride<=data.size();i+=stride) {
            short frame[2]{};
            std::memcpy(frame,data.data()+i,stride);
            float left=frame[0]/32768.f,right=frame[1]/32768.f;
            apply(left,right);
            const auto pcm=[](float sample) {
                return static_cast<short>(std::clamp(std::lround(sample*32768.f),-32768L,32767L));
            };
            frame[0]=pcm(left);
            if (channels==2) frame[1]=pcm(right);
            std::memcpy(data.data()+i,frame,stride);
        }
    }
};
}
