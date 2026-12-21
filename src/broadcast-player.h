#pragma once
#include "local-runtime.h"

namespace radio_subtitles::local {
class BroadcastPlayer {
public:
    ~BroadcastPlayer() { stop(); }
    void stop();
    Playback tick(const std::shared_ptr<const net::Catalog>& catalog, const Settings& options, ULONGLONG now);
private:
    std::unique_ptr<net::LiveStream> stream_;
    std::unique_ptr<net::Monitor> monitor_;
    std::shared_ptr<const net::Catalog> catalog_;
    const net::Station* station_{};
    std::shared_ptr<SubtitleTrack> track_;
    bool native_{}, retry_{};
    ULONGLONG retryAfter_{};
    std::string previous_;
};
}
