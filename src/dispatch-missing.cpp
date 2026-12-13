#include "dispatch-missing.h"
#include "vicehook-api.h"

#include <algorithm>
#include <fstream>
#include <unordered_set>

namespace radio_subtitles {
namespace {

// 只在脚本线程记录，按原文跨会话去重，避免把日志写入音频回调。
std::filesystem::path destination;
std::unordered_set<std::string> seen;
constexpr std::size_t MAX_ROWS = 10000;

std::string clean(std::string_view input) {
    std::string line(input);
    for (char& ch : line) {
        if (ch == '\r' || ch == '\n' || ch == '\t') ch = ' ';
    }
    return line;
}

}

bool needsDispatchTranslation(std::string_view english, const DispatchText& translated) {
    if (translated.text == english) return true;
    // 英文字母残留仅作为待复核线索，保留缩写及字母呼号。
    const auto& line = translated.text;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] < 'a' || line[i] > 'z') continue;
        bool unit = false;
        for (const auto& slot : translated.variables) {
            if (i >= slot.offset && i - slot.offset < slot.length &&
                line.compare(slot.offset + slot.length, sizeof("号警组") - 1, "号警组") == 0) unit = true;
        }
        if (!unit) return true;
    }
    return false;
}

void openMissingDispatchLog(const std::filesystem::path& file) {
    seen.clear();
    destination.clear();
    std::error_code error;
    const bool exists = std::filesystem::exists(file, error);
    if (error) {
        logLine("[PoliceSubtitle] Cannot check missing translation file.");
        return;
    }
    if (exists) {
        std::ifstream input(file, std::ios::binary);
        std::string row;
        while (seen.size() < MAX_ROWS && std::getline(input, row)) {
            if (!row.empty()) seen.insert(row.substr(0, row.find('\t')));
        }
        if (!input.is_open() || input.bad()) {
            logLine("[PoliceSubtitle] Cannot read missing translation file.");
            return;
        }
    }
    destination = file;
}

void recordMissingDispatch(std::string_view english, const DispatchText& translated) {
    if (destination.empty() || seen.size() >= MAX_ROWS || !needsDispatchTranslation(english, translated)) return;
    const auto key = clean(english);
    if (seen.contains(key)) return;
    std::ofstream log(destination, std::ios::binary | std::ios::app);
    log << key << '\t' << clean(translated.text) << '\n';
    log.close();
    if (!log) {
        logLine("[PoliceSubtitle] Cannot append missing translations. Recording disabled for this session.");
        destination.clear();
        return;
    }
    seen.insert(key);
}

}
