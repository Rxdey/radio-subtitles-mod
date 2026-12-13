#pragma once
#include "self-radio.h"
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace radio_subtitles::local {

inline fs::path makeWave(unsigned rate, unsigned channels) {
    const auto path = fs::absolute(L"mixer-fixture.wav");
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    auto emit = [&](auto v) { out.write(reinterpret_cast<const char*>(&v), sizeof(v)); };
    const auto frameBytes = channels * 2;
    const unsigned bytes = rate * frameBytes;
    out.write("RIFF",4); emit(36u + bytes); out.write("WAVEfmt ",8);
    emit(16u); emit(WORD(1)); emit(WORD(channels)); emit(rate); emit(rate * frameBytes);
    emit(WORD(frameBytes)); emit(WORD(16)); out.write("data",4); emit(bytes);
    for (unsigned i = 0; i < rate; ++i) {
        const short sample = static_cast<short>(16000 * std::sin(i * 440.0 * 6.283185307179586 / rate));
        emit(sample);
        if (channels > 1) emit(static_cast<short>(-sample));
    }
    out.close();
    if (!out.good()) throw std::runtime_error("WAV fixture");
    return path;
}

}
