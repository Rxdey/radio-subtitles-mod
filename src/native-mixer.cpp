#include "native-frame.h"
#include "language.h"
#include "../diagnostics/police-audio.h"
#include "vicehook-api.h"

#include <MinHook.h>
#include <algorithm>
#include <cstdio>

namespace radio_subtitles::local {
namespace {

using Generate = BYTE (WINAPI*)(void*);
Generate original{};
SRWLOCK gate = SRWLOCK_INIT;
NativeTarget route{};
FeedOwner owner{};
std::uintptr_t gameBase{};
#ifndef RADIO_PUBLIC_BUILD
std::atomic<std::uintptr_t> diagnosticBase{};
#endif
std::atomic<ULONGLONG> expires{}, lastFrame{};
std::atomic<unsigned> calls{}, written{}, silent{}, rejected{};
const wchar_t* statusText = radio_ui::pick(L"等待原生音频初始化", L"Initializing native audio");
constexpr std::uintptr_t FRAME_RVA = 0x34EB0;
constexpr unsigned NO_STATION_SOUND = UINT_MAX;
std::atomic<std::uintptr_t> stationManager{}, stationObject{}, stationAsset{};
std::atomic<unsigned> stationSound{NO_STATION_SOUND};

BYTE WINAPI generate(void* wave) {
    const auto result = original(wave);
    const auto now = GetTickCount64();
#ifndef RADIO_PUBLIC_BUILD
    // 只读观察原始混音帧，必须早于自电台可能进行的 PCM 替换。
    if (result && police_audio::observingMix(now)) {
        WaveSlots slots{};
        const auto address = reinterpret_cast<std::uintptr_t>(wave);
        if (readWaveSlots(diagnosticBase.load(), address, slots)) {
            police_audio::observeFrame(address, slots.sound, slots.left, slots.data + slots.left * MIX_FRAMES, now);
            if (slots.channels == 2)
                police_audio::observeFrame(address, slots.sound, slots.right, slots.data + slots.right * MIX_FRAMES, now);
        }
    }
#endif
    if (!result) return result;
    const auto deadline = expires.load(std::memory_order_relaxed);
    const bool routeActive = deadline && now < deadline;
    bool handled = false;
    if (routeActive && TryAcquireSRWLockShared(&gate)) {
        if (route.station) {
            ++calls;
            switch (mixNativeFrame(gameBase, route, reinterpret_cast<std::uintptr_t>(wave), owner.source, now)) {
            case FrameResult::Written: lastFrame = now; ++written; handled = true; break;
            case FrameResult::Silence: lastFrame = now; ++silent; handled = true; break;
            case FrameResult::Rejected: ++rejected; break;
            case FrameResult::Other: break;
            }
        }
        ReleaseSRWLockShared(&gate);
    }
    // 玩家未选中自电台时，公寓收音机等第三方收音机仍可能播放克隆电台。
    // 只接管已确认为克隆电台独占声音编号的波形，并等待播放线程接入解码数据。
    const auto sound = stationSound.load(std::memory_order_acquire);
    if (!handled && !routeActive && sound <= 0xcc && TryAcquireSRWLockShared(&gate)) {
        NativeTarget world{};
        world.manager = stationManager.load(std::memory_order_relaxed);
        world.station = stationObject.load(std::memory_order_relaxed);
        world.asset = stationAsset.load(std::memory_order_relaxed);
        world.sound = static_cast<WORD>(sound);
        world.voice = UINT32_MAX;
        world.unattended = true;
        switch (mixNativeFrame(gameBase, world, reinterpret_cast<std::uintptr_t>(wave), owner.source, now)) {
        case FrameResult::Written:
            lastFrame = now;
            break;
        case FrameResult::Silence:
            lastFrame = now;
            break;
        default: break;
        }
        ReleaseSRWLockShared(&gate);
    }
    return result;
}

template<std::size_t N>
bool matches(std::uintptr_t addr, const BYTE (&signature)[N]) {
    BYTE actual[N]{};
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(addr), actual, N, nullptr) &&
        std::equal(std::begin(signature), std::end(signature), actual);
}

bool install(std::uintptr_t game) {
    constexpr BYTE ENTRY[]{0x55,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x53,
        0x48,0x81,0xec,0x78,1,0,0,0x48,0x8d,0xac,0x24,0x80,0,0,0};
    constexpr BYTE CHANNEL[]{0x81,0xfa,0xfe,0xff,0,0,0x77,8,0xc1,0xe2,8,0x48,0x8d,4,0x91,0xc3};
    constexpr BYTE ORDER[]{0x8b,0x51,1,0x8b,0x41,0xc};
    std::uintptr_t table[2]{};
    if (getGameVersion() != 1794606036 || !matches(game + FRAME_RVA, ENTRY) ||
        !matches(game + 0x4d9f6a0, CHANNEL) || !matches(game + 0x1046105, ORDER) ||
        !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(game + 0x65f4e20),
                          table, sizeof(table), nullptr) ||
        table[0] != game + FRAME_RVA || table[1] != game + 0x4e38230) {
        logError("Native rejected: unsupported build or modified audio/station functions");
        return false;
    }
    // 只有已驻留并初始化 MinHook 的轮盘模块可以安装回调。
    gameBase = game;
#ifndef RADIO_PUBLIC_BUILD
    diagnosticBase.store(game);
#endif
    auto* entry = reinterpret_cast<void*>(game + FRAME_RVA);
    auto code = MH_CreateHook(entry, reinterpret_cast<void*>(generate), reinterpret_cast<void**>(&original));
    if (code == MH_OK) code = MH_EnableHook(entry);
    if (code != MH_OK) {
        logError(std::string("Native mixer hook failed: ") + MH_StatusToString(code));
        return false;
    }
    logError("Native mixer ready, target=A0D15E1F");
    return true;
}

void report(const NativeTarget& target, ULONGLONG now) {
    static ULONGLONG next{}, lastHit{};
    static unsigned previous{};
    const unsigned hits = written.load();
    if (hits != previous) lastHit = now;
    previous = hits;
    if (target.station) {
        statusText = lastHit && now - lastHit < 2000 ? radio_ui::pick(L"自电台 · 已写入游戏混音", L"Native mix active")
            : radio_ui::pick(L"等待有效声道，请稍候", L"No channel yet. Wait a moment.");
        if (now < next) return;
    }
#ifndef RADIO_PUBLIC_BUILD
    char line[224]{};
    std::snprintf(line, sizeof(line),
        "Native %s sound=%04X voice=%08X calls=%u written=%u silence=%u rejected=%u",
        target.exterior ? "exterior" : target.station ? "active" : "stopped", unsigned(target.sound), target.voice,
        calls.load(), hits, silent.load(), rejected.load());
    logError(line);
#endif
    if (target.station) {
        next = now + 5000;
    } else {
        next = lastHit = previous = 0;
        calls = written = silent = rejected = 0;
    }
}

}

bool prepareNativeMixer(std::uintptr_t game) {
    static const bool ready = install(game);
    if (!ready) statusText = radio_ui::pick(L"原生接口不可用，请完整重启游戏", L"Native audio unavailable. Restart the game.");
    return ready;
}

const wchar_t* nativeAudioStatus() { return statusText; }

void setNativeStationSource(std::uintptr_t manager, std::uintptr_t station, std::uintptr_t asset, WORD sound) {
    if (!manager || !station || !asset || sound > 0xcc) {
        stationSound.store(NO_STATION_SOUND, std::memory_order_release);
        return;
    }
    stationManager.store(manager, std::memory_order_relaxed);
    stationObject.store(station, std::memory_order_relaxed);
    stationAsset.store(asset, std::memory_order_relaxed);
    stationSound.store(sound, std::memory_order_release);
}

void setResidentStatus(const wchar_t* status) { statusText = status; }

ULONGLONG takeNativeFeed() {
    AcquireSRWLockExclusive(&gate);
    const auto generation = owner.takeOver();
    ReleaseSRWLockExclusive(&gate);
    return generation;
}

void WINAPI changeNativeFeed(ULONGLONG client, void* token, PullAudio fn) {
    // 解绑返回后混音线程不再执行该工作线程的回调，之后才能销毁解码器并卸载模块。
    AcquireSRWLockExclusive(&gate);
    owner.change(client, token, fn);
    ReleaseSRWLockExclusive(&gate);
}

bool recentNativeFrame(ULONGLONG now) {
    const auto last = lastFrame.load(std::memory_order_relaxed);
    return last && (now < last || now - last < 750);
}

void routeNativeAudio(std::uintptr_t game, WheelResult status, const NativeTarget& target, bool paused) {
    const auto now = GetTickCount64();
    const bool enable = (status == WheelResult::Playing || status == WheelResult::Exterior) && target.station && !paused;
    const bool active = expires.load() != 0;
    if (enable || active) {
        AcquireSRWLockExclusive(&gate);
        gameBase = game;
        if (!enable || route.station != target.station || route.sound != target.sound) lastFrame = 0;
        route = enable ? target : NativeTarget{};
        expires = enable ? now + 2200 : 0;
        ReleaseSRWLockExclusive(&gate);
        report(route, now);
    }
    if (enable) return;
    switch (status) {
    case WheelResult::Shared: statusText = radio_ui::pick(L"音源编号被共享，已停止替换", L"Shared source. Audio replacement stopped."); break;
    case WheelResult::SwitchAway: statusText = radio_ui::pick(L"请先切到其他电台，再切回自电台", L"Switch away from Self Radio and back."); break;
    case WheelResult::Incompatible: statusText = radio_ui::pick(L"无法确认自电台音源，请重启游戏", L"Unknown source. Restart the game."); break;
    case WheelResult::Selected: statusText = radio_ui::pick(L"自电台 · 等待游戏分配音源", L"Waiting for an audio source"); break;
    case WheelResult::Available: statusText = radio_ui::pick(L"请在轮盘选择自电台", L"Select Self Radio on the wheel"); break;
    case WheelResult::Disabled: statusText = radio_ui::pick(L"原生不可用，请完整重启游戏", L"Native audio unavailable. Restart the game."); break;
    case WheelResult::Waiting: statusText = radio_ui::pick(L"等待电台初始化，若在 VCRR 请先换台", L"Waiting for radio. Switch away from VCRR."); break;
    default: statusText = radio_ui::pick(L"等待电台或游戏恢复播放", L"Waiting for playback"); break;
    }
}

}
