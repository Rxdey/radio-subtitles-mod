#include "mixer-stream.h"
#include "local-audio.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace radio_subtitles::local {
namespace {

constexpr unsigned QUEUE_BLOCKS = 64;

struct Stereo {
    float left;
    float right;
};

class Samples {
public:
    Samples(const Song& song, int offsetMs, bool (*cancelSeek)()) : reader_(song, offsetMs), rate_(reader_.rate()),
        stride_(reader_.channels() * sizeof(short)) {
        if (!read(a_, cancelSeek)) throw std::runtime_error("Empty mixer source");
        final_ = !read(b_);
        if (final_) b_ = a_;
    }

    void fill(MixerBlock& block) {
        block = {};
        while (!done_ && block.valid < MIX_FRAMES) {
            // 采用整数相位，跨压缩包和混音块保留插值进度，避免 44.1 kHz 歌曲逐渐偏移。
            const float fraction = static_cast<float>(phase_) / MIX_RATE;
            const auto index = block.valid++;
            block.left[index] = std::lerp(a_.left, b_.left, fraction);
            block.right[index] = std::lerp(a_.right, b_.right, fraction);
            phase_ += rate_;
            while (phase_ >= MIX_RATE) {
                phase_ -= MIX_RATE;
                if (final_) { done_ = true; break; }
                a_ = b_;
                final_ = !read(b_);
                if (final_) b_ = a_;
            }
        }
    }

    bool done() const { return done_; }

private:
    bool read(Stereo& sample, bool (*cancelSeek)() = nullptr) {
        if (pos_ == packet_.size()) {
            if (!reader_.next(packet_, cancelSeek)) return false;
            if (packet_.size() % stride_) throw std::runtime_error("Misaligned PCM packet");
            pos_ = 0;
        }
        short frame[2]{};
        std::memcpy(frame, packet_.data() + pos_, stride_);
        pos_ += stride_;
        sample = {frame[0] / 32768.f, frame[stride_ == 2 ? 0 : 1] / 32768.f};
        return true;
    }

    PcmReader reader_;
    unsigned rate_;
    std::size_t stride_;
    std::vector<BYTE> packet_;
    std::size_t pos_ = 0;
    unsigned phase_ = 0;
    Stereo a_{}, b_{};
    bool final_ = false;
    bool done_ = false;
};

}

struct MixerStream::Impl {
    Impl(const Song& song, int offsetMs, bool (*cancelSeek)()) : source(song, offsetMs, cancelSeek), origin(offsetMs) {}
    Samples source;
    int origin;
    std::array<MixerBlock, QUEUE_BLOCKS> queue{};
    std::atomic<unsigned> read{0};
    std::atomic<unsigned> written{0};
    std::atomic<UINT64> played{0};
    std::atomic<int> volume{100};
    std::atomic_flag consuming{};
    MixerBlock cached{};
    unsigned lastTick{};
    bool haveTick = false;
};

MixerStream::MixerStream(const Song& song, int offsetMs, bool (*cancelSeek)())
    : impl_(std::make_unique<Impl>(song, offsetMs, cancelSeek)) {}
MixerStream::~MixerStream() = default;

int MixerStream::update(int volume) {
    auto& s = *impl_;
    s.volume.store(std::clamp(volume, 0, MAX_RADIO_VOLUME), std::memory_order_relaxed);
    unsigned cursor = s.written.load(std::memory_order_relaxed);
    const auto limit = s.read.load(std::memory_order_acquire) + QUEUE_BLOCKS;
    while (cursor != limit && !s.source.done()) {
        s.source.fill(s.queue[cursor % QUEUE_BLOCKS]);
        s.written.store(++cursor, std::memory_order_release);
    }
    if (s.source.done() && cursor == s.read.load(std::memory_order_acquire)) return -1;
    return positionMs();
}

int MixerStream::positionMs() const noexcept {
    return impl_->origin + static_cast<int>(impl_->played.load() * 1000 / MIX_RATE);
}

void MixerStream::resetMixTick() noexcept {
    // 暂停前后游戏可能复用同一帧编号，恢复时应消费下一块而非重放上一块。
    impl_->haveTick = false;
}

bool MixerStream::pull(unsigned tick, MixerBlock& output) noexcept {
    auto& s = *impl_;
    // 同一混音周期可能同时请求车载、耳机等多个输出。只前进一次，禁止音频线程等待。
    output = {};
    if (s.consuming.test_and_set(std::memory_order_acquire)) return false;
    if (!s.haveTick || tick != s.lastTick) {
        s.lastTick = tick;
        s.haveTick = true;
        const unsigned cursor = s.read.load(std::memory_order_relaxed);
        if (cursor == s.written.load(std::memory_order_acquire)) {
            s.cached = {};
        } else {
            s.cached = s.queue[cursor % QUEUE_BLOCKS];
            s.cached.applyVolume(s.volume.load(std::memory_order_relaxed));
            s.played.fetch_add(s.cached.valid, std::memory_order_relaxed);
            s.read.store(cursor + 1, std::memory_order_release);
        }
    }
    output = s.cached;
    s.consuming.clear(std::memory_order_release);
    return output.valid != 0;
}

}
