#include "radio-probe.h"
#include "local-runtime.h"
#include "vicehook-api.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace radio_subtitles::local {
namespace {

// 仅适用于 Xbox Series 1.0.2.1。按低频快照比对电台和混音对象，不拦截实时音频线程。
constexpr std::uintptr_t WAVE_TABLE = 0x65F4E20;
constexpr std::uintptr_t FRAME = 0x34EB0;
constexpr std::uintptr_t SKIP_FRAME = 0x4E38230;
constexpr std::uintptr_t POOL = 0x9AF29F8;
constexpr std::uintptr_t AUDIO = 0xA924088;
constexpr std::uintptr_t MANAGER = 0xAB5CDF8;
constexpr std::uint32_t CLUB = 0xFD094486;
constexpr ULONGLONG WINDOW_MS = 120000;
constexpr ULONGLONG INTERVAL_MS = 500;
constexpr WORD INVALID_SOUND = 0xffff;

struct Pool {
    std::uintptr_t data;
    std::uint32_t count;
    std::uint32_t stride;
};

struct Sample {
    unsigned hash = 0;
    unsigned voice = UINT32_MAX;
    WORD sound = INVALID_SOUND;
    WORD club = INVALID_SOUND;
    unsigned matches = 0;
    unsigned assigned = 0;
    unsigned channels = 0;
    unsigned others = 0;
    unsigned unknown = 0;
    unsigned peer = 0;
    unsigned peerVoice = UINT32_MAX;
    WORD selfSound = INVALID_SOUND;
    unsigned selfVoice = UINT32_MAX;
    unsigned selfAssigned = 0;
    unsigned clubPeers = 0;
    unsigned clubAssigned = 0;
    unsigned clubVoice = UINT32_MAX;
    bool clubPresent = false;
    unsigned players = 0;
    bool stable = false;
};

struct Session {
    bool live = false;
    unsigned failures = 0;
    ULONGLONG until = 0;
    ULONGLONG next = 0;
    ULONGLONG reportAt = 0;
    Sample last;
    std::vector<BYTE> bytes;
};

Session session;

bool readBytes(std::uintptr_t address, void* dest, std::size_t length) {
    return address && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
        dest, length, nullptr);
}

template<class T> bool read(std::uintptr_t address, T& value) {
    return readBytes(address, &value, sizeof(T));
}

template<class T> T field(const BYTE* ptr) {
    T value{};
    std::memcpy(&value, ptr, sizeof(T));
    return value;
}

bool validPool(const Pool& pool) {
    return pool.data && pool.count && pool.count <= 0x500 &&
        pool.stride >= 0x80 && pool.stride <= 0x800 && pool.stride % 16 == 0;
}

void countPlayers(Sample& s, const BYTE* bytes, const Pool& pool, std::uintptr_t table) {
    for (unsigned i = 0; i < pool.count; ++i) {
        const auto* p = bytes + static_cast<std::size_t>(i) * pool.stride;
        if (field<std::uintptr_t>(p) != table) continue;
        ++s.players;
        if (s.sound == INVALID_SOUND || field<WORD>(p + 0x34) != s.sound) continue;
        ++s.matches;
        const auto channels = field<WORD>(p + 0x78);
        if (!channels || channels > 8) continue;
        unsigned slots = 0;
        for (unsigned ch = 0; ch < channels; ++ch)
            if (field<WORD>(p + 8 + ch * 2) != INVALID_SOUND) ++slots;
        if (slots) {
            ++s.assigned;
            s.channels = (std::max)(slots, s.channels);
        }
    }
}

bool stationInfo(std::uintptr_t station, unsigned& hash, WORD& sound) {
    std::uintptr_t asset{};
    return station && read(station + 8, sound) && read(station + 0x360, asset) && asset &&
        read(asset + 8, hash);
}

bool capture(std::uintptr_t game, Sample& s, unsigned& tick) {
    std::uintptr_t manager{}, current{}, audio{};
    Pool pool{};
    unsigned count{};
    if (!read(game + MANAGER, manager) || !manager || !read(manager + 0xf60, current) ||
        !read(game + AUDIO, audio) || !audio || !read(audio + 0x1548, tick) ||
        !read(game + POOL, pool) || !validPool(pool) || !read(manager + 0x840, count) ||
        !count || count > 256) return false;
    if (current && (!stationInfo(current, s.hash, s.sound) || !read(current + 0x61c, s.voice))) return false;

    // 声音 ID 会复用。把同号电台数量也记下来，防止误判克隆电台有专属音源。
    std::array<std::uintptr_t, 256> stations{};
    if (!readBytes(manager + 0x40, stations.data(), count * sizeof(std::uintptr_t))) return false;
    std::array<WORD, 256> ids{};
    ids.fill(INVALID_SOUND);
    for (unsigned i = 0; i < count; ++i) {
        const auto station = stations[i];
        if (!station) continue;
        unsigned hash{};
        WORD sound{};
        if (!stationInfo(station, hash, sound)) { ++s.unknown; continue; }
        ids[i] = sound;
        if (hash == STATION_ID) {
            s.selfSound = sound;
            if (!read(station + 0x61c, s.selfVoice)) ++s.unknown;
        }
        if (hash == CLUB) {
            s.clubPresent = true;
            s.club = sound;
            if (!read(station + 0x61c, s.clubVoice)) ++s.unknown;
        }
        if (station != current && s.sound != INVALID_SOUND && sound == s.sound) {
            ++s.others;
            s.peer = hash;
            if (!read(station + 0x61c, s.peerVoice)) ++s.unknown;
        }
    }
    session.bytes.resize(static_cast<std::size_t>(pool.count) * pool.stride);
    if (!readBytes(pool.data, session.bytes.data(), session.bytes.size())) return false;
    countPlayers(s, session.bytes.data(), pool, game + WAVE_TABLE);
    if (s.selfSound != INVALID_SOUND) {
        Sample self;
        self.sound = s.selfSound;
        countPlayers(self, session.bytes.data(), pool, game + WAVE_TABLE);
        s.selfAssigned = self.assigned;
    }
    if (s.club != INVALID_SOUND) {
        Sample club;
        club.sound = s.club;
        countPlayers(club, session.bytes.data(), pool, game + WAVE_TABLE);
        s.clubAssigned = club.assigned;
        s.clubPeers = static_cast<unsigned>(std::count(ids.begin(), ids.end(), s.club)) - 1;
    }
    std::uintptr_t after{};
    WORD afterSound{};
    s.stable = read(manager + 0xf60, after) && current == after &&
        (!current || (read(current + 8, afterSound) && afterSound == s.sound));
    return true;
}

void finish(const char* reason) {
    session.live = false;
    logError(std::string("Probe finished: ") + reason);
    session.bytes.clear();
}

void start(ULONGLONG now) {
    session = {};
    session.live = true;
    session.until = now + WINDOW_MS;
    logError("Probe started: read-only station and mixer snapshots, 120 seconds");
}

}

bool probeActive() { return session.live; }

void toggleProbe() {
    if (session.live) finish("manual");
    else start(GetTickCount64());
}

void pollRadioProbe(std::uintptr_t game, ULONGLONG now, bool tuned, bool paused) {
    if (session.live && now >= session.until) { finish("timeout"); return; }
    if (!session.live || paused || !game || now < session.next) return;
    session.next = now + INTERVAL_MS;
    std::array<std::uintptr_t, 2> table{};
    if (getGameVersion() != 1794606036 || !read(game + WAVE_TABLE, table) ||
        table[0] != game + FRAME || table[1] != game + SKIP_FRAME) {
        finish("unsupported audio layout"); return;
    }
    Sample s;
    unsigned tick{};
    try {
        if (!capture(game, s, tick)) {
            if (++session.failures == 1) logError("Probe: station or mixer pool unavailable");
            if (session.failures >= 10) finish("invalid or unavailable audio data");
            return;
        }
    } catch (const std::exception& error) {
        finish(error.what()); return;
    }
    session.failures = 0;
    const auto& last = session.last;
    if (now < session.reportAt && s.hash == last.hash && s.voice == last.voice &&
        s.sound == last.sound && s.assigned == last.assigned && s.stable == last.stable &&
        s.selfSound == last.selfSound && s.selfVoice == last.selfVoice && s.selfAssigned == last.selfAssigned &&
        s.peer == last.peer && s.peerVoice == last.peerVoice && s.clubAssigned == last.clubAssigned) return;
    session.reportAt = now + 2000;
    session.last = s;
    char line[448]{};
    std::snprintf(line, sizeof(line),
        "Probe station=%08X tuned=%d voice=%08X sound=%04X matching=%u assigned=%u channels=%u "
        "shared=%u unreadable=%u stable=%d players=%u tick=%u club=%d clubSound=%04X "
        "peer=%08X peerVoice=%08X clubVoice=%08X clubPeers=%u clubAssigned=%u selfSound=%04X selfVoice=%08X selfAssigned=%u",
        s.hash, tuned, s.voice, unsigned(s.sound), s.matches, s.assigned, s.channels,
        s.others, s.unknown, s.stable, s.players, tick, s.clubPresent, unsigned(s.club),
        s.peer, s.peerVoice, s.clubVoice, s.clubPeers, s.clubAssigned,
        unsigned(s.selfSound), s.selfVoice, s.selfAssigned);
    logError(line);
}

}
