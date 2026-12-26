#include "native-frame.h"
#include "wheel-song-keys.h"
#include "radio-logo.h"
#include "logo-compat.h"
#include "logo-binding.h"
#include "local-audio.h"
#include "wave-fixture.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace radio_subtitles::local;

extern "C" {
void (*__imp_logLine)(const char*) = +[](const char* line) { std::cerr << line << '\n'; };
}

namespace {

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template<class T> void put(std::uintptr_t location, T value) {
    std::memcpy(reinterpret_cast<void*>(location), &value, sizeof(value));
}

struct Fixture {
    std::uintptr_t game = reinterpret_cast<std::uintptr_t>(VirtualAlloc(nullptr, 0xB000000, MEM_RESERVE, PAGE_NOACCESS));
    std::uintptr_t manager = game + 0x1000;
    std::uintptr_t wave = game + 0x3000;
    std::uintptr_t mixer = game + 0x4000;
    std::uintptr_t clock = game + 0x5000;
    std::uintptr_t other = game + 0x10000;
    std::uintptr_t club = other + 40 * 0x1000;
    std::uintptr_t asset = club + 0x800;
    std::uintptr_t rows = game + 0x8000;
    std::array<std::uintptr_t, 140> original{};
    std::vector<float> samples = std::vector<float>(MIX_FRAMES * 4, 7.f);
    NativeTarget target{};

    void page(std::uintptr_t address, unsigned length = 16) {
        check(VirtualAlloc(reinterpret_cast<void*>(address), length, MEM_COMMIT, PAGE_READWRITE) != nullptr, "page");
    }
    Fixture() {
        check(game != 0, "fixture reservation");
        page(game, 0xa0000);
        for (auto offset : {0xAB5CDF8, 0x9AF29F8, 0xA924088, 0xA923120}) page(game + offset);
        put(game + 0xAB5CDF8, manager);
        put(manager + 8, rows);
        put(manager + 0x10, WORD(1));
        put(manager + 0x12, WORD(8));
        put(rows, 123u);
        put(rows + 8, UINT64(123));
        put(manager + 0x840, unsigned(original.size()));
        put(manager + 0x964, 22u);
        for (unsigned i = 0; i < original.size(); ++i) {
            const auto station = other + i * 0x1000;
            original[i] = station;
            put(manager + 0x40 + i * 8, station);
            put(station + 8, WORD(i + 1));
            put(station + 0x360, station + 0x800);
            put(station + 0x808, station == club ? THRILLBILLY : i + 1);
            put(station + 0x80c, i);
        }
        put(asset + 1, BYTE(0x91));
        put(club + 0x61c, UINT32_MAX);
        put(game + 0x9AF29F8, wave);
        put(game + 0x9AF2A00, 1u);
        put(game + 0x9AF2A04, 0x200u);
        put(wave, game + 0x65F4E20);
        put(wave + 0x34, WORD(41));
        put(wave + 0x78, WORD(2));
        put(wave + 8, WORD(1));
        put(wave + 10, WORD(2));
        put(game + 0xA924088, clock);
        put(game + 0xA923120, mixer);
        put(mixer + 0x20, 4u);
        put(mixer + 0x28, samples.data());
    }
    ~Fixture() { VirtualFree(reinterpret_cast<void*>(game), 0, MEM_RELEASE); }
    WheelResult sync(bool on = true) { return syncWheel(manager, on, &target); }
    bool unchanged() const {
        return std::all_of(samples.begin(), samples.end(), [](float s) { return s == 7.f; });
    }
    void verifyRestored(WORD count) const {
        check(*reinterpret_cast<unsigned*>(manager + 0x964) == 22 &&
            *reinterpret_cast<unsigned*>(manager + 0x840) == original.size() &&
            !std::memcmp(original.data(), reinterpret_cast<void*>(manager + 0x40), sizeof(original)),
            "station order/count changed");
        check(*reinterpret_cast<BYTE*>(asset + 1) == 0x91 &&
            *reinterpret_cast<unsigned*>(asset + 12) == 40 &&
            *reinterpret_cast<WORD*>(manager + 0x10) == count, "flags or UI not restored");
    }
};

void checkExterior(Fixture& f, std::uintptr_t clone, MixerStream& stream) {
    using radio_subtitles::VehicleRadio;
    using radio_subtitles::allowLocalCaptions;
    check(!allowLocalCaptions({VehicleRadio::Off, {10, 11}}, STATION_ID), "off with stale playing voice");
    check(!allowLocalCaptions({VehicleRadio::On, {10, 11}, 5, THRILLBILLY}, STATION_ID), "foreign station captions");
    check(allowLocalCaptions({VehicleRadio::OnFoot}, STATION_ID), "headphones");
    check(allowLocalCaptions({VehicleRadio::Unknown}, STATION_ID), "unknown vehicle fallback");
    check(allowLocalCaptions({VehicleRadio::On, {10, 11}, 22, 0}, STATION_ID), "vehicle slot handoff");
    check(allowLocalCaptions({VehicleRadio::On, {10, 11}, 22, STATION_ID}, STATION_ID), "self captions");
    VehiclePlayback car;
    auto poll = [&](VehicleRadio vehicle, ULONGLONG now) {
        const auto result = f.sync();
        return car.follow(f.manager, result, f.target, {vehicle}, now);
    };
    auto enter = [&] {
        put(f.manager + 0xf60, clone);
        put(clone + 0x61c, 3u);
        check(poll(VehicleRadio::On, 100) == WheelResult::Playing, "in car");
        put(f.manager + 0xf60, std::uintptr_t{});
    };
    auto frame = [&] { return mixNativeFrame(f.game, f.target, f.wave, &stream); };
    auto betweenPolls = [&](ULONGLONG now) { return mixNativeFrame(f.game, f.target, f.wave, &stream, now); };
    enter();
    check(betweenPolls(180) == FrameResult::Written && f.samples[276] > .1f, "exit audio gap");
    check(betweenPolls(401) == FrameResult::Rejected, "stale vehicle handoff");
    put(f.other + 8, WORD(165));
    check(betweenPolls(185) == FrameResult::Rejected, "handoff to shared sound");
    put(f.other + 8, WORD(1));
    put(f.manager + 0xf60, f.other);
    check(betweenPolls(190) == FrameResult::Rejected, "handoff to another station");
    put(f.manager + 0xf60, std::uintptr_t{});
    check(poll(VehicleRadio::OnFoot, 200) == WheelResult::Exterior, "exit poll");
    put(f.manager + 0xf60, clone);
    check(betweenPolls(260) == FrameResult::Written, "return audio gap");
    enter();
    check(poll(VehicleRadio::Off, 200) == WheelResult::Available && !f.target.station, "radio off");
    check(poll(VehicleRadio::OnFoot, 300) == WheelResult::Available, "off resurrected");
    enter();
    put(f.manager + 0xf60, f.other);
    check(poll(VehicleRadio::On, 200) == WheelResult::Available && !f.target.station, "switch away");
    enter();
    check(poll(VehicleRadio::On, 2000) == WheelResult::Available, "exit timeout");
    enter();
    put(clone + 8, WORD(166));
    check(poll(VehicleRadio::OnFoot, 200) == WheelResult::Available && !f.target.station, "changed id");
    put(clone + 8, WORD(165));
    enter();
    put(f.manager + 0xf60, clone);
    put(clone + 0x61c, UINT32_MAX);
    check(poll(VehicleRadio::On, 150) == WheelResult::Selected && !f.target.station, "transition pending");
    put(f.manager + 0xf60, std::uintptr_t{});
    check(poll(VehicleRadio::On, 200) == WheelResult::Exterior, "late vehicle exit");
    put(clone + 0x61c, UINT32_MAX);
    check(poll(VehicleRadio::OnFoot, 300) == WheelResult::Exterior && f.target.exterior &&
        poll(VehicleRadio::OnFoot, 60000) == WheelResult::Exterior, "exterior voice released");
    put(f.other + 8, WORD(165));
    check(frame() == FrameResult::Rejected, "shared exterior sound");
    put(f.other + 8, WORD(1));
    put(f.manager + 0xf60, f.club);
    check(frame() == FrameResult::Rejected, "foreign current station");
    put(f.manager + 0xf60, std::uintptr_t{});
    check(frame() == FrameResult::Written && f.samples[276] > .1f, "exterior PCM");
    put(f.manager + 0xf60, clone);
    put(clone + 0x61c, 3u);
    check(poll(VehicleRadio::On, 61000) == WheelResult::Playing && !f.target.exterior &&
        frame() == FrameResult::Written, "return to car");

    radio_subtitles::VehicleSnapshot ride{VehicleRadio::On, {10, 11}, 22, STATION_ID};
    auto onboard = [&](ULONGLONG now) {
        const auto status = f.sync();
        return car.follow(f.manager, status, f.target, ride, now);
    };
    check(onboard(62000) == WheelResult::Playing, "driver");
    put(f.manager + 0xf60, std::uintptr_t{});
    put(clone + 0x61c, UINT32_MAX);
    check(onboard(66000) == WheelResult::Playing && f.target.vehicleOnly &&
        betweenPolls(66100) == FrameResult::Written, "passenger after driver voice released");
    check(betweenPolls(66400) == FrameResult::Rejected, "stale passenger lease");
    car = {};
    check(onboard(67000) == WheelResult::Playing && f.target.vehicleOnly, "passenger reacquire");
    put(f.manager + 0xf60, clone);
    check(onboard(68000) == WheelResult::Playing && betweenPolls(68050) == FrameResult::Written,
        "passenger without player voice");
    put(f.manager + 0xf60, f.other);
    check(onboard(68100) == WheelResult::Available && !f.target.station, "foreign player station");
    put(f.manager + 0xf60, std::uintptr_t{});
    check(onboard(68200) == WheelResult::Playing, "passenger restored");
    ride.stationHash = 0;
    check(onboard(68300) == WheelResult::Playing, "same vehicle verified by slot");
    ride.vehicle[1]++;
    check(onboard(68400) == WheelResult::Available && !f.target.station, "vehicle changed");
    ride.stationHash = STATION_ID;
    check(onboard(68500) == WheelResult::Playing, "new car tuned to self");
    ride.stationHash = THRILLBILLY;
    check(onboard(68600) == WheelResult::Available && !f.target.station, "vehicle retuned");
    ride.stationHash = STATION_ID;
    put(f.other + 8, WORD(165));
    check(onboard(68700) == WheelResult::Shared && !f.target.station, "shared passenger audio");
    put(f.other + 8, WORD(1));
    check(onboard(68800) == WheelResult::Playing, "exclusive passenger audio");
    check(poll(VehicleRadio::Off, 68900) == WheelResult::Available && !f.target.station, "passenger off");
    put(f.manager + 0xf60, clone);
    put(clone + 0x61c, 3u);
    check(onboard(69000) == WheelResult::Playing && !f.target.vehicleOnly, "return to driver");
}

void checkRoute() {
    NativeDecodeGate gate;
    check(gate.shouldDecode(true, false, 10) && !gate.shouldDecode(true, false, 800) &&
        !gate.shouldDecode(true, false, 5000) && gate.shouldDecode(true, true, 5100) &&
        !gate.shouldDecode(false, true, 5200) && gate.shouldDecode(true, false, 5300),
        "native decoder must release a stalled stream and resume");
    Fixture f;
    WaveSlots observed{};
    check(readWaveSlots(f.game, f.wave, observed) && observed.left == 1 && observed.right == 2 &&
          observed.sound == 41 && observed.data == f.samples.data() && f.unchanged(), "read-only mixer observation");
    check(!readWaveSlots(f.game, f.wave + 1, observed), "invalid waveform rejected");
    const auto tpl = f.original[1];
    for (unsigned off : {0u, 0x18u, 0x190u, 0x268u}) put(tpl + off, tpl + (off ? off + 8 : 0));
    put(tpl + 0x808, 0xA7E557A1u);
    put(tpl + 0x3b8, tpl + 0x900);
    put(tpl + 0x3c0, 5u);
    check(f.sync() == WheelResult::Available && f.sync() == WheelResult::Available, "wheel activation");
    const auto clone = *reinterpret_cast<std::uintptr_t*>(f.manager + 0x40 + 22 * 8);
    check(clone != tpl && clone != f.club && *reinterpret_cast<WORD*>(clone + 8) == 0xffff &&
        *reinterpret_cast<unsigned*>(clone + 0x3c0) == 5 && *reinterpret_cast<WORD*>(tpl + 8) == 2 &&
        *reinterpret_cast<BYTE*>(f.asset + 1) == 0x91, "clone must request its own sound, without unlocking club");
    check(syncClub(f.manager, true) == WheelResult::Available &&
        *reinterpret_cast<unsigned*>(f.manager + 0x964) == 24 &&
        *reinterpret_cast<std::uintptr_t*>(f.manager + 0x40 + 23 * 8) == f.club, "both stations coexist");
    check(useLogoSlot(f.manager, LogoRow::Check) && *reinterpret_cast<UINT64*>(f.rows + 32) == 123,
        "checking must keep original logo");
    check(useLogoSlot(f.manager, LogoRow::Attach) && *reinterpret_cast<UINT64*>(f.rows + 32) == VAULT_ART,
        "logo key on custom row");
    put(f.manager + 0x978, BYTE{0});
    check(useLogoSlot(f.manager, LogoRow::Refresh) && *reinterpret_cast<BYTE*>(f.manager + 0x978) == 1,
        "refresh cached wheel after scene reload");
    check(!useLogoSlot(f.manager, LogoRow::Restore) && *reinterpret_cast<UINT64*>(f.rows + 32) == 123,
        "fallback to prior artwork");
    check(useLogoSlot(f.manager, LogoRow::Attach), "reattach");
    put(f.other + 0x808, 0x914c61b6u);
    check(!useLogoSlot(f.manager, LogoRow::Attach) && *reinterpret_cast<UINT64*>(f.rows + 32) == 123,
        "visible Vault must block custom logo");
    put(f.other + 0x808, 1u);
    put(f.manager + 0xf60, f.club);
    put(f.manager + 0x978, BYTE{0});
    check(!refreshWheelSong(f.manager) && !*reinterpret_cast<BYTE*>(f.manager + 0x978),
        "Song refresh must not touch other stations");
    check(f.sync() == WheelResult::Available && !f.target.station, "club should keep its audio");
    check(syncClub(f.manager, false) == WheelResult::SwitchAway, "hide active club");
    put(f.manager + 0xf60, clone);
    put(clone + 0x61c, 3u);
    check(f.sync() == WheelResult::Selected && !f.target.station, "wait for sound");
    put(clone + 8, WORD(41));
    check(f.sync() == WheelResult::Shared && !f.target.station, "unrelated station owns sound");
    put(clone + 8, WORD(165));
    check(f.sync() == WheelResult::Playing && f.target.station == clone, "new sound allocation");
    const WheelSongKeys first{}, next{true};
    check(first.title() != next.title() && first.artist() != next.artist() &&
        WheelSongKeys::field(first.title()) == 1 && WheelSongKeys::field(next.title()) == 1 &&
        WheelSongKeys::field(first.artist()) == 2 && WheelSongKeys::field(next.artist()) == 2 &&
        WheelSongKeys::field(STATION_ID) == 0, "Song and artist cache keys");
    put(f.manager + 0x978, BYTE{0});
    check(refreshWheelSong(f.manager) && *reinterpret_cast<BYTE*>(f.manager + 0x978) == 1 &&
        *reinterpret_cast<std::uintptr_t*>(f.manager + 0xf60) == clone &&
        f.sync() == WheelResult::Playing, "Refresh current song without retuning");
    {
        // 玩家电台切到其他频道且没有玩家 voice 时，第三方收音机仍播放克隆电台。
        NativeTarget self{};
        check(nativeSelfStation(self) && self.manager == f.manager && self.station == clone &&
            self.asset == *reinterpret_cast<std::uintptr_t*>(clone + 0x360) && self.sound == 165 &&
            self.unattended && self.voice == UINT32_MAX, "third-party station lookup");
        NativeTarget world{};
        world.manager = self.manager;
        world.station = self.station;
        world.asset = self.asset;
        world.sound = self.sound;
        world.voice = UINT32_MAX;
        world.unattended = true;
        put(f.wave + 0x34, WORD(165));
        put(f.manager + 0xf60, f.other);
        put(clone + 0x61c, UINT32_MAX);
        Song worldSong;
        worldSong.file = makeWave(48000, 2);
        MixerStream worldStream(worldSong, 0);
        check(worldStream.update(100) == 0, "third-party prebuffer");
        check(mixNativeFrame(f.game, world, f.wave, &worldStream) == FrameResult::Written &&
            f.samples[276] > .1f, "third-party radio self audio");
        AudioFeed empty{};
        check(mixNativeFrame(f.game, world, f.wave, empty) == FrameResult::Silence &&
            f.samples[276] == 0, "third-party radio waits for feed");
        put(f.other + 8, WORD(165));
        check(mixNativeFrame(f.game, world, f.wave, &worldStream) == FrameResult::Rejected,
            "third-party radio rejects shared sound");
        put(f.other + 8, WORD(1));
        put(f.manager + 0xf60, clone);
        put(clone + 0x61c, 3u);
        check(mixNativeFrame(f.game, world, f.wave, &worldStream) == FrameResult::Written,
            "third-party radio ignores player current state");
        std::fill(f.samples.begin(), f.samples.end(), 7.f);
    }
    Song song;
    song.file = makeWave(48000, 2);
    MixerStream stream(song, 0);
    check(stream.update(100) == 0, "prebuffer");
    auto frame = [&]() { return mixNativeFrame(f.game, f.target, f.wave, &stream); };
    put(f.wave + 0x34, WORD(8));
    check(frame() == FrameResult::Other, "unrelated source");
    put(f.wave + 0x34, WORD(165));
    put(f.wave + 10, WORD(4));
    check(frame() == FrameResult::Rejected, "out-of-range slot");
    put(f.wave + 10, WORD(2));
    put(f.manager + 0xf60, f.other);
    check(frame() == FrameResult::Rejected, "retune between polls");
    put(f.manager + 0xf60, f.club);
    check(frame() == FrameResult::Rejected, "retune to club");
    put(f.manager + 0xf60, clone);
    put(clone + 0x61c, UINT32_MAX);
    check(frame() == FrameResult::Rejected, "off between polls");
    put(clone + 0x61c, 3u);
    put(f.other + 8, WORD(165));
    check(frame() == FrameResult::Rejected && f.unchanged() && stream.update(100) == 0, "shared wave changed");
    put(f.other + 8, WORD(1));
    put(f.manager + 0xf60, std::uintptr_t{});
    check(frame() == FrameResult::Rejected, "non-vehicle handoff");
    put(f.manager + 0xf60, clone);
    checkExterior(f, clone, stream);
    check(frame() == FrameResult::Written && frame() == FrameResult::Written &&
        stream.update(100) == 5, "duplicate mixer tick");
    check(f.samples[276] > .1f && f.samples[276] == -f.samples[532] &&
        f.samples[0] == 7 && f.samples[768] == 7, "stereo or adjacent slot");
    put(f.clock + 0x1548, 1u);
    put(f.wave + 0x78, WORD(1));
    check(frame() == FrameResult::Written && f.samples[276] == 0 && stream.update(100) == 10, "mono");
    check(f.sync(false) == WheelResult::SwitchAway, "removed active station");
    put(f.manager + 0xf60, f.other);
    check(f.sync(false) == WheelResult::Disabled, "remove");
    check(syncClub(f.manager, false) == WheelResult::Disabled, "restore optional club");
    f.verifyRestored(1);
    put(f.rows, THRILLBILLY);
    check(syncClub(f.manager, true) == WheelResult::Available && f.sync() == WheelResult::Available &&
        syncClub(f.manager, false) == WheelResult::Disabled && f.sync(false) == WheelResult::Disabled, "reuse UI row");
    f.verifyRestored(1);
    check(*reinterpret_cast<unsigned*>(f.rows) == THRILLBILLY, "original UI lost");
}

// 模拟游戏重新加载时更换槽位、复用对象地址和创建失败。
struct TestTextures {
    std::uintptr_t address = 10, value = 1;
    unsigned creates = 0;
    bool failed = false, changed = false;
    std::array<LogoTexture, 12> textures{};

    TestTextures() { textures[1] = {1, 11, 101}; }
    std::uintptr_t slot() const { return address; }
    std::uintptr_t current(std::uintptr_t id) const { return id == address ? value : 0; }
    LogoTexture inspect(std::uintptr_t id) const { return textures.at(id); }
    std::uintptr_t create() {
        const std::uintptr_t id = 2 + creates++;
        if (failed) return 0;
        textures.at(id) = {id, id + 10, id + 100};
        return id;
    }
    bool replace(std::uintptr_t id, std::uintptr_t expected, std::uintptr_t next) {
        if (changed || address != id || value != expected) return false;
        value = next;
        return true;
    }
};

void checkLogoBinding() {
    LogoTiming timing;
    timing.observe(10, true, false);
    timing.observe(20, false, false);
    check(!timing.ready(3000), "do not attach to loading screen");
    timing.observe(3000, false, true);
    check(!timing.ready(4199) && timing.ready(4200) && timing.refresh, "wait for stable scene");
    timing.refresh = false;
    timing.observe(4300, false, false);
    timing.observe(4400, false, true);
    check(timing.ready(4400) && !timing.refresh, "menu must not reload texture");
    timing.observe(4500, true, false);
    timing.observe(4800, false, true);
    check(!timing.ready(5999) && timing.ready(6000) && timing.refresh, "recheck after transition");

    TestTextures backend;
    LogoBinding binding;
    check(binding.publish(backend, 6000) == LogoResult::Attached && backend.value == 2, "new logo");
    check(binding.publish(backend, 6400) == LogoResult::Active && backend.creates == 1, "reuse healthy texture");
    backend.textures[2].resource = 0;
    check(binding.publish(backend, 7000) == LogoResult::Cooldown &&
          binding.restore(backend) == LogoResult::Restored && backend.value == 1, "restore on stale resource");
    backend.failed = true;
    check(binding.publish(backend, 11000) == LogoResult::Failed && backend.value == 1, "failed creation");
    check(binding.publish(backend, 15000) == LogoResult::Cooldown && backend.creates == 2, "retry throttle");
    backend.failed = false;
    check(binding.publish(backend, 16000) == LogoResult::Attached && backend.value == 4, "recover after failure");
    backend.textures[4].view++;
    check(binding.publish(backend, 22000) == LogoResult::Attached && backend.value == 5, "changed texture view");
    check(binding.restore(backend) == LogoResult::Restored && backend.value == 1, "keep original across rebuild");
    check(binding.publish(backend, 28000) == LogoResult::Attached, "re-enable");
    backend.address = 0;
    check(binding.publish(backend, 33000) == LogoResult::Waiting, "slot unavailable");
    backend.address = 20;
    backend.value = 1;
    check(binding.publish(backend, 34000) == LogoResult::Attached && backend.value == 7, "new slot, fresh object");
    backend.value = 1;
    backend.changed = true;
    check(binding.publish(backend, 40000) == LogoResult::Changed && backend.value == 1, "concurrent replacement");
}

void checkLookup() {
    LookupBytes bytes{0x56,0x48,0x83,0xec,0x20,0xe8,0xf6,0xfe,0xff,0xff,0x0f,0x1f,0x40,0};
    TlsBytes thunk{0x65,0x48,0x8b,4,0x25,0x58,0,0,0,0x48,0x8d,0x80,0x18,0,0,0,0xc3};
    auto read = [&](std::uintptr_t p) { return p == 0x1000 ? thunk : TlsBytes{}; };
    check(validLogoLookup(0x1100, bytes, read), "Larp TLS lookup");
    thunk[11] = 0x89;
    check(!validLogoLookup(0x1100, bytes, read), "foreign thunk");
    bytes = {0x56,0x48,0x83,0xec,0x20,0x65,0x48,0x8b,4,0x25,0x58,0,0,0};
    check(validLogoLookup(0x1100, bytes, read), "original lookup");
}

void checkSongLabels() {
    Settings options;
    Song song;
    song.file = L"歌名.mp3";
    check(!options.useFilename && songLabels(song, options) == std::make_pair(std::wstring(L"歌名"), std::wstring{}),
          "plain filename fallback");
    song.file = L"Live - Part 2 - A_B_HQ.ogg";
    check(songLabels(song, options).first == song.file.stem().wstring(), "keep original filename");
    song.title = L"标签标题";
    song.artist = L"标签歌手";
    check(songLabels(song, options) == std::make_pair(song.title, song.artist), "prefer tags");
    options.useFilename = true;
    auto [title, artist] = songLabels(song, options);
    check(title == L"Live - Part 2" && artist == L"A B", "optional QQ filename");
    options.quality = QualityMode::Keep;
    options.replaceUnderscore = false;
    check(songLabels(song, options).second == L"A_B_HQ", "optional suffix");
}

void checkOptions() {
    const auto dir = fs::absolute("native-check");
    fs::create_directories(dir);
    fs::remove(dir / CONFIG_FILE);
    fs::remove(dir / "self-radio.cfg");
    auto fresh = loadSettings(dir);
    check(fresh.volume == 80, "default volume");
    fs::remove(dir / CONFIG_FILE);
    std::ofstream(dir / "self-radio.cfg", std::ios::binary)
        << "SelfRadio1\n\"\"\n\"自电台\"\n1 1 1 1 40\n1 1 1\n1 1 1 1 1\n886 1573 1575 ";
    auto options = loadSettings(dir);
    check(options.useFilename && options.volume == 40, "legacy output");
    check(options.keys[0] == (CTRL_ALT | '7'), "migrate old shortcut");
    check(!options.policeCapture, "diagnostics default off");
    options.policeCapture = true;
    check(options.ambient && options.ambientOpacity == 50, "legacy ambient default");
    options.ambient = false;
    options.ambientOpacity = 65;
    options.radioScale = 135;
    options.policeScale = 150;
    options.podcast = false;
    options.name = L"星河 #7";
    options.english = true;
    options.volume = 200;
    options.logo = L"新图标.png";
    options.unlockClub = true;
    saveSettings(dir, options);
    check(loadSettings(dir) == options, "saved output");
    {
        std::ifstream input(dir / CONFIG_FILE, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(input)), {});
        const auto marker = text.find("[Radio]\n");
        check(marker != std::string::npos, "radio section");
        text.insert(marker + 8, "AudioMode=independent\n");
        std::ofstream output(dir / CONFIG_FILE, std::ios::binary | std::ios::trunc);
        output << text;
    }
    check(loadSettings(dir) == options, "ignore legacy AudioMode");
    auto disk = options;
    disk.keys[0] = CTRL_ALT | '8';
    saveSettings(dir, disk);
    auto menu = options;
    menu.volume = 35;
    saveMenuChanges(dir, options, menu);
    check(loadSettings(dir).keys == disk.keys && loadSettings(dir).volume == 35, "manual shortcuts lost");
}

}

int main() {
    try {
        MediaRuntime runtime;
        checkSongLabels();
        checkOptions();
        checkLookup();
        checkLogoBinding();
        checkRoute();
        LogoPixels pixels{};
        readLogo(fs::absolute(L"self-radio/logo.png"), pixels);
        check(pixels[3] == 0 && pixels[4 * (128 * 256 + 128) + 3] == 255, "logo alpha");
        std::cout << "Checked logo recovery, fallback, vehicle exit, re-entry, radio off, native wheel, restore, legacy config, station isolation, live retune, mono/stereo and clock.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
