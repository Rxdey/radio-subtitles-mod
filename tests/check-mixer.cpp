#include "wave-fixture.h"
#include "local-audio.h"
#include "mixer-stream.h"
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
