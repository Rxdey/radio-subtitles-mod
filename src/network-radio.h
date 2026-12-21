#pragma once
#include "mixer-stream.h"
#include <map>
#include <span>

namespace radio_subtitles::local::net {
struct Options {
    std::string mode = "system", host = "127.0.0.1";
    bool enabled = false;
    int port = 7890, timeout = 8000, buffer = 1600;
    bool operator==(const Options&) const = default;
};
struct Station {
    std::string id, name, url, description;
    std::string proxy = "inherit";
    Options resolved;
    std::map<std::string, std::string> headers;
    bool operator==(const Station&) const = default;
};
struct Catalog {
    std::vector<Station> stations;
    Options options;
    unsigned skipped{};
    const Station* select(std::string_view id, int step = 0) const;
};
Catalog readCatalog(const fs::path& dir);
std::pair<Station, Options> parsePreview(std::string_view input);
void validateUrl(std::string_view url);
std::string decodeIcyTitle(std::string_view raw,std::string_view charset={});

struct Info {
    std::string status, title, codec;
    int bitrate{};
    bool live{};
    unsigned attempt{};
};
class LiveStream {
public:
    LiveStream(Station station, Options options, bool reconnect);
    ~LiveStream();
    Info info() const;
    void volume(int percent);
    bool pull(unsigned tick, MixerBlock& block) noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class Monitor {
public:
    Monitor();
    ~Monitor();
    void pump(LiveStream& stream);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
