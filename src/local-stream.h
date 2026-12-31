#pragma once

#include "native-mixer.h"
#include <optional>

namespace radio_subtitles::local {

// 只由音频工作线程持有。暂停仅撤下混音回调，保留解码器及未消费的 PCM。
class LocalStream {
public:
    ~LocalStream() { detach(); }

    bool open() const { return mixer_.has_value(); }

    int play(const Song& song, int offsetMs, int volume, bool (*cancelSeek)() = nullptr) {
        if (!mixer_) mixer_.emplace(song, offsetMs, cancelSeek);
        const int position = mixer_->update(volume);
        if (!bound_ && position >= 0) {
            bindNativeStream(&*mixer_);
            bound_ = true;
        }
        return position;
    }

    void pause(int& offsetMs) {
        if (!bound_) return;
        detach();
        // 解绑会等待最后一个回调退出，此时才能安全读取实际进度并清除帧缓存。
        offsetMs = mixer_->positionMs();
        mixer_->resetMixTick();
    }

    void close(int& offsetMs) {
        pause(offsetMs);
        mixer_.reset();
    }

private:
    void detach() {
        if (!bound_) return;
        unbindNativeStream(&*mixer_);
        bound_ = false;
    }

    std::optional<MixerStream> mixer_;
    bool bound_ = false;
};

}
