#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <istream>
#include <string>
#include <vector>

namespace radio_subtitles {

enum class SubtitleKind : std::uint8_t {
    Radio,
    Music,
    Podcast,
};

struct Cue {
    int startMs;
    int endMs;
    std::string text;
    SubtitleKind kind = SubtitleKind::Radio;
    std::string original{};
    bool sourceOnly = false;
};

struct SubtitleTrack {
    std::string title;
    std::string description;
    std::vector<Cue> cues;
    bool instrumental = false;
    std::string program{}, episode{};
};

struct CueWindow {
    const Cue* previous = nullptr;
    const Cue* current = nullptr;
    const Cue* next = nullptr;
    bool highlighted = false;
};

using SubtitleCatalog = std::map<std::uint32_t, SubtitleTrack>;

SubtitleCatalog readSubtitleCatalog(std::istream& input);
SubtitleCatalog loadSubtitleCatalog(const std::filesystem::path& path);
const Cue* cueAt(const std::vector<Cue>& cues, double seconds);
CueWindow cueWindowAt(const SubtitleTrack& track, double seconds, const CueWindow& displayedCues = {});

}
