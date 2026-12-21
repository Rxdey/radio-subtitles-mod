#include "subtitle-track.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace radio_subtitles {
namespace {

constexpr std::uint32_t LEGACY_WKTT_HASH = 0xD9D6CBD1;
constexpr std::string_view METADATA_PREFIX = "@track\t";
constexpr std::string_view INSTRUMENTAL_SUFFIX = "\t@instrumental";

std::uint32_t readTrackHash(std::string_view& row, std::size_t lineNumber) {
    if (!row.starts_with("0x")) {
        return LEGACY_WKTT_HASH;  // 原型的三列 TSV 只有这一段，仍可继续读取。
    }
    const auto separator = row.find('\t');
    if (separator == std::string_view::npos || separator != 10) {
        throw std::runtime_error("Invalid track hash on line " + std::to_string(lineNumber));
    }
    const auto digits = row.substr(2, separator - 2);
    std::uint32_t result = 0;
    const auto end = digits.data() + digits.size();
    const auto parsed = std::from_chars(digits.data(), end, result, 16);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !result) {
        throw std::runtime_error("Invalid track hash on line " + std::to_string(lineNumber));
    }
    row.remove_prefix(separator + 1);
    return result;
}

void readTrackMetadata(SubtitleCatalog& catalog, std::string_view row, std::size_t lineNumber) {
    const bool original=row.starts_with("@title\t");
    row.remove_prefix(METADATA_PREFIX.size());
    if (!row.starts_with("0x")) {
        throw std::runtime_error("Missing metadata track hash on line " + std::to_string(lineNumber));
    }

    auto& track = catalog[readTrackHash(row, lineNumber)];
    const auto separator = row.find('\t');
    if (separator == std::string_view::npos || separator == 0 || !(original ? track.program : track.title).empty()) {
        throw std::runtime_error("Invalid or duplicate track metadata on line " + std::to_string(lineNumber));
    }
    if (original) {
        track.program=row.substr(0,separator);
        track.episode=row.substr(separator+1);
        return;
    }
    track.title = row.substr(0, separator);
    auto description = row.substr(separator + 1);
    if (description.ends_with(INSTRUMENTAL_SUFFIX)) {
        track.instrumental = true;
        description.remove_suffix(INSTRUMENTAL_SUFFIX.size());
    }
    track.description = description;
}

int readMillis(std::string_view value, std::size_t lineNumber) {
    int milliseconds = 0;
    const auto last = value.data() + value.size();
    const auto result = std::from_chars(value.data(), last, milliseconds);
    if (result.ec != std::errc{} || result.ptr != last || milliseconds < 0) {
        throw std::runtime_error("Invalid subtitle timestamp on line " + std::to_string(lineNumber));
    }
    return milliseconds;
}

auto nextCueAfter(const std::vector<Cue>& cues, double milliseconds) {
    return std::upper_bound(cues.begin(), cues.end(), milliseconds,
        [](double point, const Cue& cue) { return point < cue.startMs; });
}

}

SubtitleCatalog readSubtitleCatalog(std::istream& input) {
    SubtitleCatalog catalog;
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(input, line)) {
        ++lineNumber;
        if (lineNumber == 1 && line.starts_with("\xEF\xBB\xBF")) {
            line.erase(0, 3);
        }
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }

        std::string_view row(line);
        if (row.starts_with(METADATA_PREFIX) || row.starts_with("@title\t")) {
            readTrackMetadata(catalog, row, lineNumber);
            continue;
        }
        auto& cues = catalog[readTrackHash(row, lineNumber)].cues;
        const auto first = row.find('\t');
        const auto second = first == std::string_view::npos ? first : row.find('\t', first + 1);
        if (second == std::string_view::npos || second + 1 == row.size()) {
            throw std::runtime_error("Invalid subtitle row on line " + std::to_string(lineNumber));
        }
        const int startMs = readMillis(row.substr(0, first), lineNumber);
        const int endMs = readMillis(row.substr(first + 1, second - first - 1), lineNumber);
        if (startMs >= endMs || (!cues.empty() && startMs < cues.back().startMs)) {
            throw std::runtime_error("Invalid subtitle interval on line " + std::to_string(lineNumber));
        }
        auto text = row.substr(second + 1);
        auto kind = SubtitleKind::Radio;
        // 新字幕表可带类型列。旧表的正文仍按原来的规则读取。
        if (const auto tagSeparator = text.rfind('\t'); tagSeparator != std::string_view::npos) {
            const auto tag = text.substr(tagSeparator + 1);
            if (tag == "@music") {
                kind = SubtitleKind::Music;
            } else if (tag == "@podcast") {
                kind = SubtitleKind::Podcast;
            }
            if (kind != SubtitleKind::Radio) {
                text = text.substr(0, tagSeparator);
            }
        }
        constexpr std::string_view SOURCE_SEPARATOR = "\t@source\t";
        std::string_view original;
        const bool raw=text.find("\t@raw\t")!=text.npos;
        const std::string_view marker=raw ? "\t@raw\t" : SOURCE_SEPARATOR;
        if (const auto separator = text.find(marker); separator != std::string_view::npos) {
            original = text.substr(separator + marker.size());
            text = text.substr(0, separator);
        }
        if (text.empty()) {
            throw std::runtime_error("Missing subtitle text on line " + std::to_string(lineNumber));
        }
        cues.push_back({startMs, endMs, std::string(text), kind, std::string(original),raw});
    }

    bool hasSubtitles = false;
    for (auto& entry : catalog) {
        auto& track = entry.second;
        // 无词人声是字幕库的音频说明。有歌词的曲目只过滤说明，全程只有说明的曲目显示纯音乐。
        const auto removed = std::erase_if(track.cues, [](const Cue& cue) {
            return cue.kind == SubtitleKind::Music && (cue.text == "[无词人声]" || cue.text == "[无人声]");
        });
        if (removed && track.cues.empty()) {
            track.instrumental = true;
        }
        hasSubtitles = hasSubtitles || track.instrumental || !track.cues.empty();
    }
    if (input.bad() || !hasSubtitles) {
        throw std::runtime_error("Subtitle track is empty or could not be read.");
    }
    return catalog;
}

SubtitleCatalog loadSubtitleCatalog(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Cannot open self-radio/radio-subtitles.tsv or legacy radio-subtitles.tsv.");
    }
    return readSubtitleCatalog(input);
}

const Cue* cueAt(const std::vector<Cue>& cues, double seconds) {
    if (!std::isfinite(seconds) || seconds < 0.0) {
        return nullptr;
    }
    const double milliseconds = seconds * 1000.0;
    auto next = nextCueAfter(cues, milliseconds);

    // 相邻台词有重叠时，优先显示最新开始且尚未结束的那句。
    while (next != cues.begin()) {
        --next;
        if (milliseconds < next->endMs) {
            return &*next;
        }
    }
    return nullptr;
}

CueWindow cueWindowAt(const SubtitleTrack& track, double seconds, const CueWindow& displayedCues) {
    const auto& cues = track.cues;
    if (track.instrumental || cues.empty() || !std::isfinite(seconds) || seconds < 0.0) {
        return {};
    }

    const auto* activeCue = cueAt(cues, seconds);
    if (cues.front().kind != SubtitleKind::Music) {
        return {nullptr, activeCue, nullptr, activeCue != nullptr};
    }

    // 歌词间隙保留本曲的上下文，只有处于实际时间区间的歌词才高亮。
    const auto* currentCue = activeCue;
    if (!currentCue) {
        const auto next = nextCueAfter(cues, seconds * 1000.0);
        if (next == cues.begin()) {
            return {};  // 第一行到播放时才出现，前奏期间不预告。
        }
        currentCue = &*(next - 1);
    }

    // 换台或换歌后，上一行必须已在这次播放中显示过。
    const auto* previousCue = currentCue == cues.data() ? nullptr : currentCue - 1;
    if (previousCue != displayedCues.current && previousCue != displayedCues.previous) {
        previousCue = nullptr;
    }
    const auto* nextCue = currentCue == &cues.back() ? nullptr : currentCue + 1;
    return {previousCue, currentCue, nextCue, activeCue != nullptr};
}

}
