#include "wave-fixture.h"
#include "local-audio.h"
#include "radio-bridge.h"
#include <iostream>
#include <fstream>
#include <cmath>
#include <stdexcept>

using namespace radio_subtitles::local;

extern "C" {
void (*__imp_logLine)(const char*) = +[](const char* line) { std::cerr << line << '\n'; };
}

namespace {
void check(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}

void checkBoost() {
    for (int percent : {0,50,100,105,150,200}) {
        RadioGain gain(percent);
        float previous=0;
        for (int i=0;i<=32768;++i) {
            float left=i/32768.f,right=-left*.5f;
            gain.apply(left,right);
            check(left>=previous-1e-6f && left<=1.000001f && right==-left*.5f,"Peak or balance");
            if (i<=8192 || percent<=100) check(left==i/32768.f*(percent/100.f),"Linear gain");
            previous=left;
        }
    }
    short samples[]={4096,-2048,32767,-32768};
    std::vector<BYTE> pcm(sizeof(samples));
    std::memcpy(pcm.data(),samples,sizeof(samples));
    RadioGain(200).boostPcm(pcm,2);
    std::memcpy(samples,pcm.data(),sizeof(samples));
    check(samples[0]==8192 && samples[1]==-4096 && samples[2]>32760 && samples[3]==-32768,"PCM gain");
    Song song;
    song.file=makeWave(48000,2);
    MixerStream stream(song,0);
    stream.update(200);
    MixerBlock block;
    check(stream.pull(1,block) && std::abs(block.left[20])>.4f,"200% mixer gain");
}

void checkReload() {
    Song song;
    song.file = makeWave(48000, 2);
    MixerStream first(song, 0), second(song, 0);
    first.update(80);
    second.update(80);
    FeedOwner owner;
    MixerBlock block{};
    owner.change(0, &first, AudioFeed::pullLocal);
    check(owner.source.pull(1, block), "Initial audio missing");
    const auto session = owner.takeOver();
    check(!owner.source.pull(2, block), "Reload retained old source");
    owner.change(session, &second, AudioFeed::pullLocal);
    owner.change(0, &first, nullptr);
    owner.change(0, &first, AudioFeed::pullLocal);
    check(owner.source.pull(3, block) && std::abs(block.left[20]) > .1f &&
          first.update(80) == 5 && second.update(80) == 5, "Stale worker replaced new stream");
    const auto next = owner.takeOver();
    owner.change(next, &first, AudioFeed::pullLocal);
    owner.change(session, &second, nullptr);
    check(owner.source.pull(4, block) && first.update(80) == 10, "Second reload failed");
    owner.change(next, &first, nullptr);
    check(!owner.source.pull(5, block), "Unbound source still active");
}

void checkStream(unsigned rate, unsigned channels) {
    Song song;
    song.file = makeWave(rate, channels);
    MixerStream stream(song, 0);
    MixerBlock block, duplicate;
    check(!stream.pull(0, block) && block.left[10] == 0, "Empty stream must return silence");
    check(stream.update(50) == 0, "Buffered data must not advance lyrics");
    unsigned frames = 0;
    for (unsigned tick = 1; tick < 300; ++tick) {
        check(stream.pull(tick, block), "Unexpected underrun");
        check(stream.pull(tick, duplicate) && block.left == duplicate.left &&
              block.right == duplicate.right && duplicate.valid == block.valid, "Repeated tick");
        for (unsigned i = 0; i < block.valid; ++i) {
            check(std::abs(block.left[i]) < .25f, "Gain limit");
            check(block.left[i] == (channels == 1 ? block.right[i] : -block.right[i]), "Channels crossed");
        }
        if (tick == 1) check(std::abs(block.left[20]) > .1f, "No signal");
        frames += block.valid;
        check(stream.positionMs() == static_cast<int>(frames / 48), "checkpoint before producer update");
        const auto position = stream.update(50);
        if (position < 0) break;
        check(position == static_cast<int>(frames / 48), "Clock advanced more than once");
    }
    check(frames == MIX_RATE && block.valid == 128 && block.left[128] == 0, "Tail padding or resample drift");
    check(!stream.pull(400, block) && !block.valid, "Stale audio after end");
}

}

int main() {
    try {
        MediaRuntime runtime;
        checkBoost();
        checkReload();
        for (unsigned input : {32000u, 44100u, 48000u, 96000u}) {
            checkStream(input, 1);
            checkStream(input, 2);
        }
        std::cout << "Checked 48kHz mixer, stereo, mono, clock, gain, silence and tail padding.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
