#pragma once
#include "network-radio.h"

namespace radio_subtitles::local::net {
struct Sink {
    virtual ~Sink() = default;
    virtual void write(const MixerBlock& block) = 0;
    virtual void metadata(std::string title) = 0;
    virtual void format(const char* codec, int bitrate) = 0;
    virtual bool cancelled() const = 0;
};
class Decoder {
public:
    explicit Decoder(Sink& sink);
    ~Decoder();
    void push(std::span<const BYTE> data);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
void receive(const Station& station, const Options& options, Sink& sink);
}
