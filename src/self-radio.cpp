#include "self-radio.h"
#ifdef RADIO_STANDALONE
extern "C" void logLine(const char*);
#else
#include "vicehook-api.h"
#endif

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <numeric>
#include <sstream>
#include <stdexcept>

namespace radio_subtitles::local {

std::string utf8(std::wstring_view value) {
    if (value.empty()) return {};
    const int length = static_cast<int>(value.size());
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, value.data(), length, nullptr, 0, nullptr, nullptr);
    std::string result(bytes, '\0');
    if (!bytes || !WideCharToMultiByte(CP_UTF8, 0, value.data(), length, result.data(), bytes, nullptr, nullptr)) {
        throw std::runtime_error("UTF-8 conversion failed");
    }
    return result;
}

std::wstring wide(std::string_view value, UINT encoding) {
    if (value.empty()) return {};
    const int length = static_cast<int>(value.size());
    const int chars = MultiByteToWideChar(encoding, MB_ERR_INVALID_CHARS, value.data(), length, nullptr, 0);
    std::wstring result(chars, L'\0');
    if (!chars || !MultiByteToWideChar(encoding, MB_ERR_INVALID_CHARS, value.data(), length, result.data(), chars)) {
        throw std::runtime_error("Invalid text encoding");
    }
    return result;
}

void logError(std::string_view message, const fs::path& path) {
    std::string line = "[SelfRadio] ";
    line += message;
    if (!path.empty()) line += " | " + utf8(path.native());
    logLine(line.c_str());
}

namespace {

std::wstring trim(std::wstring_view value) {
    const auto first = value.find_first_not_of(L" \r\n\t");
    if (first == value.npos) return {};
    return std::wstring(value.substr(first, value.find_last_not_of(L" \r\n\t") - first + 1));
}

}

std::pair<std::wstring, std::wstring> songLabels(const Song& song, const Settings& settings) {
    auto stem = song.file.stem().wstring();
    if (!settings.useFilename) {
        return {song.title.empty() ? stem : song.title, song.artist};
    }
    // 仅改变显示名称，LRC 始终按磁盘上的原始文件名关联。
    const auto suffix = stem.rfind(L'_');
    if (suffix != stem.npos && suffix > 0 && suffix + 1 < stem.size()) {
        const auto token = stem.c_str() + suffix + 1;
        const bool known = !_wcsicmp(token, L"H") || !_wcsicmp(token, L"HQ") || !_wcsicmp(token, L"SQ");
        if (settings.quality == QualityMode::Last || (settings.quality == QualityMode::Known && known)) {
            stem.resize(suffix);
        }
    }
    const auto sep = stem.rfind(L" - ");
    if (sep == stem.npos || sep == 0) return {trim(stem), L""};
    auto artist = trim(stem.substr(sep + 3));
    if (settings.replaceUnderscore) {
        std::replace(artist.begin(), artist.end(), L'_', L' ');
        artist.erase(std::unique(artist.begin(), artist.end(), [](wchar_t a, wchar_t b) {
            return a == L' ' && b == L' ';
        }), artist.end());
    }
    return {trim(stem.substr(0, sep)), trim(artist)};
}

void Library::add(Song song) {
    durationMs += song.durationMs;
    if (!song.lyrics.empty()) ++withLyrics;
    songs.push_back(std::move(song));
}

void Playlist::reset(const Library& library, bool random) {
    order_.resize(library.songs.size());
    std::iota(order_.begin(), order_.end(), std::size_t{0});
    index_ = 0;
    offsetMs = 0;
    random_ = random;
    if (random) std::shuffle(order_.begin(), order_.end(), rng_);
}

void Playlist::step(int direction) {
    if (order_.empty()) return;
    offsetMs = 0;
    if (direction < 0) {
        index_ = index_ ? index_ - 1 : order_.size() - 1;
    } else if (++index_ == order_.size()) {
        const auto last = order_.back();
        index_ = 0;
        if (random_ && order_.size() > 1) {
            std::shuffle(order_.begin(), order_.end(), rng_);
            if (order_.front() == last) std::swap(order_[0], order_[1]);
        }
    }
}

void Playlist::advance(const Library& library, std::int64_t elapsed) {
    if (order_.empty() || elapsed <= 0 || !library.durationMs) return;
    auto total = elapsed + offsetMs;
    if (total >= library.durationMs * 2) total = library.durationMs + total % library.durationMs;
    while (total >= library.songs[current()].durationMs) {
        total -= library.songs[current()].durationMs;
        step(1);
    }
    offsetMs = static_cast<int>(total);
}

}
