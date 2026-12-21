#include "network-decoder.h"
#include "local-audio.h"
#include <xaudio2.h>
#include <algorithm>
#include <thread>
#include <mutex>

namespace radio_subtitles::local::net {

struct LiveStream::Impl : Sink {
    static constexpr unsigned CAPACITY = 1200;
    Station station;
    Options options;
    bool reconnect;
    mutable std::mutex mutex;
    Info state;
    std::array<MixerBlock,CAPACITY> queue{};
    std::atomic<unsigned> read{},written{},start{};
    std::atomic<bool> ready{},stop{};
    std::atomic<int> gain{100};
    std::atomic_flag consuming{};
    unsigned lastTick{};
    bool sampled{};
    MixerBlock cached{};
    std::thread worker;

    Impl(Station s, Options o, bool retry):station(std::move(s)),options(std::move(o)),reconnect(retry),
        worker([this]{ run(); }) {}
    ~Impl() override {
        stop=true;
        worker.join();
    }
    bool cancelled() const override { return stop.load(); }
    void format(const char* codec,int bitrate) override {
        std::lock_guard guard(mutex);
        state.codec=codec;
        state.bitrate=bitrate;
        state.status="缓冲中";
    }
    void metadata(std::string title) override {
        std::lock_guard guard(mutex);
        state.title=std::move(title);
    }
    void write(const MixerBlock& block) override {
        auto cursor=written.load();
        const auto prefill=static_cast<unsigned>(options.buffer)*48/MIX_FRAMES;
        // 背压只发生在下载线程。游戏音频回调不加锁，也不访问网络。
        while (!stop && cursor-read.load()>=prefill+32) Sleep(5);
        if (stop) return;
        queue[cursor%CAPACITY]=block;
        written.store(++cursor);
        if (!ready && cursor-start.load()>=prefill && cursor-read.load()>=prefill) {
            std::lock_guard guard(mutex);
            state.status="播放中";
            state.live=true;
            ready=true;
        }
    }
    void run() {
        try {
            MediaRuntime media;
            unsigned retry=0;
            while (!stop) {
                {
                    std::lock_guard guard(mutex);
                    state={};
                    state.status=retry ? "重新连接中" : "正在连接";
                    state.attempt=retry;
                }
                try {
                    receive(station,options,*this);
                } catch (const std::exception& e) {
                    if (stop) return;
                    if (ready.exchange(false)) retry=0;
                    start=written.load();
                    logError(std::string("Broadcast: ")+e.what());
                    {
                        std::lock_guard guard(mutex);
                        state.status=std::string(reconnect ? "等待重连 · " : "连接失败 · ")+e.what();
                        state.live=false;
                        state.title.clear();
                    }
                    if (!reconnect) return;
                    const auto wait=1000u<<std::min(4u,retry++);
                    for (unsigned i=0;!stop && i<wait;i+=40) Sleep(40);
                }
            }
        } catch (const std::exception& e) {
            logError(e.what());
            std::lock_guard guard(mutex);
            state.status=std::string("音频服务错误 · ")+e.what();
            state.live=false;
        }
    }
};

LiveStream::LiveStream(Station s, Options o, bool retry):impl_(std::make_unique<Impl>(std::move(s),std::move(o),retry)) {}
LiveStream::~LiveStream()=default;
Info LiveStream::info() const {
    std::lock_guard guard(impl_->mutex);
    auto info=impl_->state;
    if (info.live && !impl_->ready) {
        info.live=false;
        info.status="重新缓冲中";
    }
    return info;
}
void LiveStream::volume(int percent) { impl_->gain=std::clamp(percent,0,MAX_RADIO_VOLUME); }
bool LiveStream::pull(unsigned tick,MixerBlock& block) noexcept {
    auto& s=*impl_;
    block={};
    if (s.consuming.test_and_set(std::memory_order_acquire)) return false;
    if (!s.sampled || s.lastTick!=tick) {
        s.lastTick=tick;
        s.sampled=true;
        s.cached={};
        auto i=s.read.load();
        const auto start=s.start.load();
        if (start-i<=Impl::CAPACITY && start!=i) {
            i=start;
            s.read.store(i);
        }
        if (s.ready) {
            if (i!=s.written.load()) {
                s.cached=s.queue[i%Impl::CAPACITY];
                s.read.store(i+1);
                s.cached.applyVolume(s.gain.load());
            } else s.ready=false;
        }
    }
    block=s.cached;
    s.consuming.clear(std::memory_order_release);
    return block.valid!=0;
}

struct Monitor::Impl {
    std::shared_ptr<AudioOutput> output=openOutput();
    IXAudio2SourceVoice* voice{};
    std::array<std::array<float,2*MIX_FRAMES>,20> buffers{};
    unsigned next{},tick{};
    Impl() {
        WAVEFORMATEX format{WAVE_FORMAT_IEEE_FLOAT,2,MIX_RATE,MIX_RATE*8,8,32,0};
        voice=openPcmVoice(output,format);
        if (FAILED(voice->Start())) {
            voice->DestroyVoice();
            throw OutputError("Cannot start broadcast output");
        }
    }
    ~Impl(){voice->DestroyVoice();}
};
Monitor::Monitor():impl_(std::make_unique<Impl>()) {}
Monitor::~Monitor()=default;
void Monitor::pump(LiveStream& stream) {
    auto& s=*impl_;
    XAUDIO2_VOICE_STATE state{};
    s.voice->GetState(&state);
    while (state.BuffersQueued<s.buffers.size()) {
        MixerBlock block;
        if (!stream.pull(++s.tick,block)) break;
        auto& buffer=s.buffers[s.next];
        for (unsigned i=0;i<MIX_FRAMES;++i) {
            buffer[2*i]=block.left[i];
            buffer[2*i+1]=block.right[i];
        }
        XAUDIO2_BUFFER out{};
        out.AudioBytes=sizeof(buffer);
        out.pAudioData=reinterpret_cast<const BYTE*>(buffer.data());
        if (FAILED(s.voice->SubmitSourceBuffer(&out))) throw OutputError("Broadcast device unavailable");
        s.next=(s.next+1)%static_cast<unsigned>(s.buffers.size());
        ++state.BuffersQueued;
    }
}
}
