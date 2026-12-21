#include "police-replies.h"
#include "language.h"
#include "vicehook-api.h"

#include <charconv>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace radio_subtitles {
namespace {
struct Reply {
    unsigned duration;
    std::string text, original;
};

// 字幕表由脚本线程持有，音频回调只传递资源编号。
std::unordered_map<std::string, Reply> replies;

void parseReply(const std::string& line) {
    const auto first = line.find('\t');
    const auto second = line.find('\t', first + 1);
    const auto third=line.find('\t',second+1);
    if (!line.starts_with("audio_") || first == line.npos || second == line.npos ||
        second + 1 >= line.size() || third==second+1 || (third!=line.npos && line.find('\t',third+1)!=line.npos)) {
        throw std::runtime_error("Malformed reply row");
    }
    unsigned duration = 0;
    const auto end = line.data() + second;
    const auto parsed = std::from_chars(line.data() + first + 1, end, duration);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !duration) {
        throw std::runtime_error("Invalid reply duration");
    }
    const auto text = line.substr(second + 1);
    if (text.size() > 4096 || text.find('\0') != text.npos ||
        !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0)) {
        throw std::runtime_error("Invalid reply text");
    }
    if (!replies.emplace(line.substr(0, first), Reply{duration, line.substr(second+1,third-second-1),third==line.npos ? "" : line.substr(third+1)}).second) {
        throw std::runtime_error("Duplicate reply ID");
    }
}
}

bool loadPoliceReplies(const std::filesystem::path& path) {
    replies.clear();
    unsigned row = 0;
    char message[256]{};
    try {
        std::ifstream input(path);
        if (!input) throw std::runtime_error("Cannot open police-replies.tsv");
        std::string line;
        bool header = false;
        while (std::getline(input, line)) {
            ++row;
            if (line.empty() || line.front() == '#') continue;
            if (!header) {
                if (line != "audio_id\tduration_ms\tzh_hans" && line != "audio_id\tduration_ms\tzh_hans\tsource_text") throw std::runtime_error("Invalid reply header");
                header = true;
                continue;
            }
            parseReply(line);
        }
        if (input.bad() || replies.empty()) throw std::runtime_error("Empty or unreadable reply table");
        std::snprintf(message, sizeof(message), "[PoliceReplies] Loaded %zu replies.", replies.size());
        logLine(message);
        return true;
    } catch (const std::exception& error) {
        replies.clear();
        std::snprintf(message, sizeof(message), "[PoliceReplies] Row %u: %s. Using summaries.", row, error.what());
        logLine(message);
        return false;
    }
}

const char* policeReplyFor(const PoliceRadioEvent& event) {
    if (!event.bank || replies.empty()) return nullptr;
    char id[40]{};
    std::snprintf(id, sizeof(id), "audio_%llx_%08x", event.bank, event.stream);
    const auto found = replies.find(id);
    if (found == replies.end()) return nullptr;
    // 构建端按毫秒四舍五入，播放端按毫秒向下取整。
    const auto duration = found->second.duration;
    if (duration < event.durationMs || duration - event.durationMs > 1) return nullptr;
    if (radio_ui::english) return found->second.original.empty() ? nullptr : found->second.original.c_str();
    return found->second.text.c_str();
}
}
