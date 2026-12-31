#pragma once

#include "self-radio.h"
#include <stdexcept>
#include <xaudio2.h>

namespace radio_subtitles::local {

class MediaRuntime {
public:
    MediaRuntime();
    ~MediaRuntime();
    MediaRuntime(const MediaRuntime&) = delete;
    MediaRuntime& operator=(const MediaRuntime&) = delete;
};

int audioDuration(const fs::path& file);
void readTags(Song& song);

class OutputError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct SeekCancelled {};

class PcmReader {
public:
    PcmReader(const Song& song, int offsetMs);
    ~PcmReader();
    unsigned rate() const;
    unsigned channels() const;
    bool next(std::vector<BYTE>& buffer, bool (*cancelSeek)() = nullptr);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class AudioOutput;
std::shared_ptr<AudioOutput> openOutput();
IXAudio2SourceVoice* openPcmVoice(const std::shared_ptr<AudioOutput>& output,const WAVEFORMATEX& format);

}
