#include "self-radio.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <limits>
#include <sstream>

namespace radio_subtitles::local {
namespace {

std::string readText(const fs::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (size <= 0 || size > 4 * 1024 * 1024) throw std::runtime_error("Invalid LRC size or missing file");
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!file.seekg(0).read(bytes.data(), static_cast<std::streamsize>(size))) {
        throw std::runtime_error("Failed to read LRC");
    }
    if (bytes.starts_with("\xEF\xBB\xBF")) bytes.erase(0, 3);
    if (bytes.starts_with("\xFF\xFE") || bytes.starts_with("\xFE\xFF")) {
        if (bytes.size() % 2) throw std::runtime_error("Incomplete UTF-16 lyrics");
        std::wstring text((bytes.size() - 2) / 2, L'\0');
        std::memcpy(text.data(), bytes.data() + 2, bytes.size() - 2);
        if (bytes.starts_with("\xFE\xFF")) {
            for (auto& ch : text) ch = _byteswap_ushort(ch);
        }
        return utf8(text);
    }
    if (bytes.find('\0') != bytes.npos) throw std::runtime_error("Binary LRC");
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0)) {
        return bytes;
    }
    return utf8(wide(bytes, 936));
}

bool number(std::string_view part, int& value) {
    if (part.empty()) return false;
    const auto end = part.data() + part.size();
    const auto parsed = std::from_chars(part.data(), end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

int timestamp(std::string_view value) {
    const auto sep = value.find(':');
    if (sep == value.npos) return -1;
    int minutes = 0, seconds = 0, fraction = 0;
    if (!number(value.substr(0, sep), minutes) || minutes < 0 || minutes > 35000) return -1;
    value.remove_prefix(sep + 1);
    const auto point = value.find_first_of(".:");
    if (!number(value.substr(0, point), seconds) || seconds < 0 || seconds > 59) return -1;
    if (point != value.npos) {
        const auto digits = value.substr(point + 1);
        if (digits.size() > 3 || !number(digits, fraction) || fraction < 0) return -1;
        if (digits.size() == 1) fraction *= 100;
        if (digits.size() == 2) fraction *= 10;
    }
    return (minutes * 60 + seconds) * 1000 + fraction;
}

}

std::vector<Cue> loadLyrics(const fs::path& path, int durationMs) {
    if (path.empty()) return {};
    try {
        std::istringstream input(readText(path));
        std::map<int, Cue> rows;
        int offset = 0;
        bool malformed = false;
        for (std::string line; std::getline(input, line);) {
            if (line.size() > 8192) {
                malformed = true;
                continue;
            }
            const auto first = line.find_first_not_of(" \r\t");
            if (first == line.npos) continue;
            line.erase(line.find_last_not_of(" \r\t") + 1);
            std::string_view rest(line);
            rest.remove_prefix(first);
            std::vector<int> times;
            while (rest.starts_with('[')) {
                const auto end = rest.find(']');
                if (end == rest.npos) break;
                auto part = rest.substr(1, end - 1);
                if (part.starts_with("offset:")) {
                    part.remove_prefix(7);
                    if (part.starts_with('+')) part.remove_prefix(1);
                    int parsed = 0;
                    if (number(part, parsed)) offset = parsed;
                } else if (const auto at = timestamp(part); at >= 0) {
                    times.push_back(at);
                } else if (!times.empty()) {
                    break;
                } else if (!part.empty() && part.front() >= '0' && part.front() <= '9') {
                    malformed = true;
                }
                rest.remove_prefix(end + 1);
            }
            const auto start = rest.find_first_not_of(" \t");
            if (start == rest.npos) continue;
            rest.remove_prefix(start);
            if (times.empty()) {
                malformed = true;
                continue;
            }
            if (times.size() > 64 || rows.size() > 40000) throw std::runtime_error("Excessive LRC entries");
            for (int at : times) {
                auto& cue = rows[at];
                if (cue.text.empty()) cue.text = rest;
                else if (rest != cue.text && cue.original.empty()) cue.original = rest;
            }
        }
        std::vector<Cue> cues;
        for (auto& [at, cue] : rows) {
            const auto start = std::max<std::int64_t>(0, static_cast<std::int64_t>(at) - offset);
            if (start >= durationMs) break;
            if (!cues.empty() && cues.back().startMs == start) cues.pop_back();
            if (!cues.empty()) cues.back().endMs = static_cast<int>(start);
            cue.startMs = static_cast<int>(start);
            cue.endMs = durationMs;
            cue.kind = SubtitleKind::Music;
            cues.push_back(std::move(cue));
        }
        if (cues.empty() || malformed) logError("Ignored missing or malformed timed lyrics", path);
        return cues;
    } catch (const std::exception& error) {
        logError(error.what(), path);
        return {};
    }
}

}
