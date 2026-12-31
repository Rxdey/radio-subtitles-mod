#pragma once

#include "subtitle-track.h"
#include "ambient-dispatch.h"

#include <Windows.h>
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <random>

namespace radio_subtitles::local {

namespace fs = std::filesystem;
inline constexpr int MAX_RADIO_VOLUME = 200;

enum class QualityMode { Keep, Known, Last };
constexpr WORD CTRL_SHIFT = 0x0300;
constexpr WORD CTRL_ALT = 0x0600;

struct Settings {
    bool english = false;
    fs::path folder;
    std::wstring name = L"Self Radio";
    fs::path logo = L"logo.png";
    bool unlockClub = false;
    bool podcast = true;
    bool enabled = true;
    bool recursive = true;
    bool random = true;
    bool clock = true;
    int volume = 80;
    // 通用默认值优先使用标签，保留无标签歌曲的完整文件名。
    bool useFilename = false;
    bool replaceUnderscore = true;
    QualityMode quality = QualityMode::Known;
    bool subtitles = true;
    bool music = true;
    bool speech = true;
    bool localLyrics = true;
    bool police = true;
    bool policeCapture = false;
    bool ambient = true;
    int ambientOpacity = DEFAULT_AMBIENT_OPACITY;
    int radioScale = 100;
    int policeScale = 100;
    bool online = false;
    bool streamInfo = true;
    bool reconnect = true;
    std::string stationId;
    std::array<WORD, 3> keys{CTRL_ALT | '7', CTRL_ALT | VK_LEFT, CTRL_ALT | VK_RIGHT};
    bool operator==(const Settings&) const = default;
};

struct Song {
    fs::path file;
    fs::path lyrics;
    std::wstring title;
    std::wstring artist;
    int durationMs = 0;
    uintmax_t bytes = 0;
    std::int64_t changed = 0;
    bool tagsRead = false;
};

struct Library {
    fs::path root;
    std::vector<Song> songs;
    std::size_t withLyrics = 0;
    std::int64_t durationMs = 0;
    bool legacyMp3Durations = false;
    void add(Song song);
};

struct Progress {
    std::size_t done = 0;
    std::size_t total = 0;
    std::size_t matched = 0;
    std::size_t errors = 0;
};

using ReportProgress = std::function<void(const Progress&)>;
std::string utf8(std::wstring_view value);
std::wstring wide(std::string_view value, UINT encoding = CP_UTF8);
void logError(std::string_view message, const fs::path& path = {});
inline constexpr auto CONFIG_FILE = L"self-radio/config.ini";
void saveMenuChanges(const fs::path& dir, const Settings& previous, const Settings& options);
Settings loadSettings(const fs::path& dir, bool allowKeyFallback = false);
void saveSettings(const fs::path& dir, const Settings& settings);
std::pair<std::wstring, std::wstring> songLabels(const Song& song, const Settings& settings);
std::vector<Cue> loadLyrics(const fs::path& path, int durationMs);
Library readLibrary(const fs::path& dir);
Library scanLibrary(const fs::path& dir, const Settings& settings, const Library& previous,
                    const std::atomic<bool>& cancelled, const ReportProgress& report);

class Playlist {
public:
    void reset(const Library& library, bool random);
    void step(int direction);
    void advance(const Library& library, std::int64_t elapsed);
    std::size_t current() const { return order_.at(index_); }
    int offsetMs = 0;
private:
    std::vector<std::size_t> order_;
    std::size_t index_ = 0;
    bool random_ = false;
    std::mt19937 rng_{std::random_device{}()};
};

}
