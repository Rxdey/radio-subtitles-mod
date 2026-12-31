#include "local-audio.h"

#include <winsqlite/winsqlite3.h>
#include <algorithm>
#include <map>
#include <stdexcept>

namespace radio_subtitles::local {
namespace {

using Db = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

void check(sqlite3* db, int rc) {
    if (rc != SQLITE_OK) throw std::runtime_error(db ? sqlite3_errmsg(db) : "Cannot open library index");
}

Db openDb(const fs::path& path, int flags) {
    sqlite3* handle = nullptr;
    const int rc = sqlite3_open_v2(utf8(path.native()).c_str(), &handle, flags, nullptr);
    Db db(handle, sqlite3_close);
    check(handle, rc);
    return db;
}

Statement prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* statement = nullptr;
    check(db, sqlite3_prepare_v2(db, sql, -1, &statement, nullptr));
    return Statement(statement, sqlite3_finalize);
}

std::wstring column(sqlite3_stmt* statement, int index) {
    const auto* value = static_cast<const wchar_t*>(sqlite3_column_text16(statement, index));
    return value ? value : L"";
}

void bindString(sqlite3* db, sqlite3_stmt* statement, int index, const std::wstring& value) {
    check(db, sqlite3_bind_text16(statement, index, value.c_str(), -1, SQLITE_TRANSIENT));
}

void execute(sqlite3* db, sqlite3_stmt* statement) {
    if (sqlite3_step(statement) != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db));
    check(db, sqlite3_reset(statement));
}

void checkCancelled(const std::atomic<bool>& cancelled) {
    if (cancelled.load()) throw std::runtime_error("Scan cancelled");
}

void saveLibrary(const fs::path& dir, const Library& library, const std::atomic<bool>& cancelled) {
    const auto folder = dir / L"self-radio";
    fs::create_directories(folder);
    const auto path = folder / L"self-radio.sqlite";
    const auto temp = folder / L"self-radio.scan.sqlite";
    // 在独立文件完成事务，只有新索引可用时才原子替换旧文件。
    fs::remove(temp);
    {
        auto db = openDb(temp, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE);
        check(db.get(), sqlite3_exec(db.get(),
            "BEGIN; PRAGMA user_version=1; CREATE TABLE library(root TEXT NOT NULL);"
            "CREATE TABLE songs(file TEXT PRIMARY KEY, lyrics TEXT, title TEXT, artist TEXT, "
            "duration INTEGER, bytes INTEGER, changed INTEGER, tags INTEGER);", nullptr, nullptr, nullptr));
        auto root = prepare(db.get(), "INSERT INTO library VALUES(?)");
        bindString(db.get(), root.get(), 1, library.root.native());
        execute(db.get(), root.get());
        auto row = prepare(db.get(), "INSERT INTO songs VALUES(?,?,?,?,?,?,?,?)");
        for (const auto& song : library.songs) {
            checkCancelled(cancelled);
            bindString(db.get(), row.get(), 1, song.file.native());
            bindString(db.get(), row.get(), 2, song.lyrics.native());
            bindString(db.get(), row.get(), 3, song.title);
            bindString(db.get(), row.get(), 4, song.artist);
            check(db.get(), sqlite3_bind_int(row.get(), 5, song.durationMs));
            check(db.get(), sqlite3_bind_int64(row.get(), 6, static_cast<sqlite3_int64>(song.bytes)));
            check(db.get(), sqlite3_bind_int64(row.get(), 7, song.changed));
            check(db.get(), sqlite3_bind_int(row.get(), 8, song.tagsRead));
            execute(db.get(), row.get());
        }
        check(db.get(), sqlite3_exec(db.get(), "COMMIT", nullptr, nullptr, nullptr));
    }
    checkCancelled(cancelled);
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "Replacing music index");
    }
}

bool supported(const fs::path& file) {
    const auto extension = file.extension();
    for (const auto* format : {L".mp3", L".ogg", L".flac", L".wav", L".m4a", L".mp4", L".aac", L".wma"}) {
        if (!_wcsicmp(extension.c_str(), format)) return true;
    }
    return false;
}

std::vector<fs::path> listFiles(const Settings& settings, const std::atomic<bool>& cancelled) {
    if (!settings.folder.is_absolute() || !fs::is_directory(settings.folder)) {
        throw std::runtime_error("Music folder unavailable");
    }
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(settings.folder), end; it != end; ++it) {
        checkCancelled(cancelled);
        const auto attrs = GetFileAttributesW(it->path().c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) throw std::runtime_error("Cannot read directory entry");
        if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
            if (!settings.recursive || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) it.disable_recursion_pending();
        } else if (supported(it->path()) && it->is_regular_file()) {
            files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

Song inspectSong(const fs::path& file, const Song* cached, bool useFilename) {
    Song song;
    song.file = file;
    song.bytes = fs::file_size(file);
    song.changed = fs::last_write_time(file).time_since_epoch().count();
    if (cached && cached->changed == song.changed && cached->bytes == song.bytes) {
        song = *cached;
    } else {
        song.durationMs = audioDuration(file);
    }
    if (!useFilename && !song.tagsRead) {
        try {
            readTags(song);
            song.tagsRead = true;
        } catch (const std::exception& error) {
            logError(error.what(), file);
        }
    }
    auto lrc = file;
    lrc.replace_extension(L".lrc");
    std::error_code error;
    song.lyrics = fs::is_regular_file(lrc, error) ? lrc : fs::path{};
    if (error && error != std::errc::no_such_file_or_directory) logError("Cannot read lyric file", lrc);
    return song;
}

}

Library readLibrary(const fs::path& dir) {
    // 旧索引可直接读取，下次扫描再将新索引写入 self-radio。
    auto path = dir / L"self-radio/self-radio.sqlite";
    if (!fs::exists(path)) path = dir / L"self-radio.sqlite";
    Library library;
    if (!fs::exists(path)) return library;
    auto db = openDb(path, SQLITE_OPEN_READONLY);
    auto version = prepare(db.get(), "PRAGMA user_version");
    if (sqlite3_step(version.get()) != SQLITE_ROW) throw std::runtime_error("Missing music index version");
    library.legacyMp3Durations = sqlite3_column_int(version.get(), 0) == 0;
    auto root = prepare(db.get(), "SELECT root FROM library");
    if (sqlite3_step(root.get()) != SQLITE_ROW) throw std::runtime_error("Missing music index root");
    library.root = column(root.get(), 0);
    if (!library.root.is_absolute()) throw std::runtime_error("Broken music index root");
    auto row = prepare(db.get(), "SELECT file,lyrics,title,artist,duration,bytes,changed,tags FROM songs ORDER BY rowid");
    int rc = 0;
    while ((rc = sqlite3_step(row.get())) == SQLITE_ROW) {
        Song song;
        song.file = column(row.get(), 0);
        song.lyrics = column(row.get(), 1);
        song.title = column(row.get(), 2);
        song.artist = column(row.get(), 3);
        song.durationMs = sqlite3_column_int(row.get(), 4);
        song.bytes = static_cast<uintmax_t>(sqlite3_column_int64(row.get(), 5));
        song.changed = sqlite3_column_int64(row.get(), 6);
        song.tagsRead = sqlite3_column_int(row.get(), 7) != 0;
        if (!song.file.is_absolute() || !supported(song.file) || song.durationMs <= 0) {
            throw std::runtime_error("Invalid song in music index");
        }
        library.add(std::move(song));
    }
    if (rc != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db.get()));
    return library;
}

Library scanLibrary(const fs::path& dir, const Settings& settings, const Library& previous,
                    const std::atomic<bool>& cancelled, const ReportProgress& report) {
    Library result;
    result.root = settings.folder;
    const auto files = listFiles(settings, cancelled);
    std::map<fs::path, const Song*> cached;
    // 旧版系统解码器可能误报 VBR 时长。首次重新扫描时只让旧 MP3 缓存失效。
    for (const auto& song : previous.songs) {
        if (previous.legacyMp3Durations && !_wcsicmp(song.file.extension().c_str(), L".mp3")) continue;
        cached.emplace(song.file, &song);
    }
    Progress progress{0, files.size()};
    report(progress);
    for (const auto& file : files) {
        checkCancelled(cancelled);
        const auto found = cached.find(file);
        try {
            result.add(inspectSong(file, found == cached.end() ? nullptr : found->second, settings.useFilename));
        } catch (const std::exception& error) {
            logError(error.what(), file);
            ++progress.errors;
        }
        ++progress.done;
        progress.matched = result.withLyrics;
        report(progress);
    }
    if (progress.errors && result.songs.empty()) throw std::runtime_error("All songs failed validation");
    saveLibrary(dir, result, cancelled);
    return result;
}

}
