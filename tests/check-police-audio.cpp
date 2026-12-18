#include "police-audio.h"
#include "dispatch-voice.h"
#include <MinHook.h>
#include "police-runtime.h"
#include <cstdio>
#include <string>

#ifdef RADIO_PUBLIC_BUILD
int main() {
    return police_runtime::allowedMode(police_runtime::Mode::Diagnostics) == police_runtime::Mode::Subtitles ? 0 : 1;
}
#else
using namespace police_audio;
static std::string logs;
static HRESULT status = S_OK;
extern "C" {
void (*__imp_logLine)(const char*) = +[](const char* line) { logs += line; logs += '\n'; };
std::uint32_t (*__imp_getGameVersion)() = +[] { return 1794606036u; };
}

// 只模拟回调注册和实例状态变化，不修改测试进程的代码段。
using EndCallback = std::uintptr_t (WINAPI*)(void*, unsigned);
static EndCallback ending{};
static std::uintptr_t WINAPI fakeEnd(void* instance, unsigned reason) {
    auto* data = static_cast<unsigned*>(instance);
    data[0x214 / 4] = 6;
    data[0x218 / 4] = reason;
    return 42;
}
MH_STATUS WINAPI MH_Initialize() { return MH_ERROR_ALREADY_INITIALIZED; }
MH_STATUS WINAPI MH_CreateHook(void*, void* callback, void** original) {
    ending = reinterpret_cast<EndCallback>(callback);
    *original = reinterpret_cast<void*>(fakeEnd);
    return MH_OK;
}
MH_STATUS WINAPI MH_EnableHook(void*) { return MH_OK; }
const char* WINAPI MH_StatusToString(MH_STATUS) { return "test"; }

static bool checkVoice(BYTE* image) {
    auto* entry = image + 0x9a11b0;
    if (!VirtualAlloc(entry, 16, MEM_COMMIT, PAGE_READWRITE)) return false;
    dispatch_voice::install(reinterpret_cast<std::uintptr_t>(image));
    if (ending) return false;
    constexpr BYTE prefix[]{0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xec,0x28,0x48,0x89,0xce};
    std::memcpy(entry, prefix, sizeof(prefix));
    dispatch_voice::install(reinterpret_cast<std::uintptr_t>(image));
    if (!ending) return false;
    std::array<std::uintptr_t, 80> task{};
    alignas(8) std::array<unsigned, 160> instance{};
    task[0x260 / 8] = reinterpret_cast<std::uintptr_t>(instance.data());
    const auto now = GetTickCount64();
    dispatch_voice::bind(task.data(), 41, now);
    for (unsigned state : {2u, 3u, 3u, 4u, 5u}) {
        instance[0x214 / 4] = state;
        dispatch_voice::update(task.data(), state == 2 ? 0 : 1);
    }
    if (ending(instance.data(), 7) != 42) return false;
    dispatch_voice::flush(now + 100);
    if (logs.find("state=3 ") == logs.npos || logs.find("state=3 ") != logs.rfind("state=3 ") ||
        logs.find("state=4 ") == logs.npos || logs.find("state=5 ") == logs.npos ||
        logs.find("phase=ending") == logs.npos || logs.find("state=6 result=7 reason=7") == logs.npos) return false;
    dispatch_voice::bind(task.data(), 42, now);
    dispatch_voice::bind(task.data(), 43, now);
    dispatch_voice::flush(now + 46000);
    dispatch_voice::reset();
    return logs.find("phase=reused") != logs.npos && logs.find("phase=timeout") != logs.npos;
}

HRESULT WINAPI fakeDequeue(void*, Result*) { return status; }

int main(int argc, char**) {
    // 在测试进程的私有页模拟游戏导入，不加载任何游戏或启动器组件。
    auto* image = static_cast<BYTE*>(VirtualAlloc(nullptr, 0x6800000, MEM_RESERVE, PAGE_NOACCESS));
    if (!image) return 1;
    auto* thunk = image + 0x05f40120;
    auto* slot = reinterpret_cast<decltype(&fakeDequeue)*>(image + 0x06794148);
    if (!VirtualAlloc(thunk, 6, MEM_COMMIT, PAGE_READWRITE) ||
        !VirtualAlloc(slot, sizeof(*slot), MEM_COMMIT, PAGE_READWRITE)) return 2;
    constexpr BYTE bytes[]{0xff, 0x25, 0x22, 0x40, 0x85, 0};
    if (argc == 1) std::memcpy(thunk, bytes, sizeof(bytes));
    *slot = fakeDequeue;
    police_runtime::mode = police_runtime::Mode::Diagnostics;
    install(reinterpret_cast<std::uintptr_t>(image));
    if (argc > 1) {
        const bool skipped = *slot == fakeDequeue && logs.find("unavailable") != logs.npos;
        return VirtualFree(image, 0, MEM_RELEASE) && skipped ? 0 : 12;
    }
    if (*slot == fakeDequeue) return 3;
    if (!checkVoice(image)) return 13;
    Window test{12, 1000, 1};
    for (const auto offset : PHASE_MS) {
        for (unsigned stream = 1; stream <= 4; ++stream)
            if (!test.reserve(1, stream, 1000 + offset)) return 14;
        if (test.reserve(1, 5, 1000 + offset)) return 15;
    }
    if (test.reserve(1, 6, 1000 + WINDOW_MS)) return 16;
    auto now = GetTickCount64();
    std::array<float, 256> pcm{};
    Result result{};
    result.id = {3, 27, 42, 0, 100};
    result.output = pcm.data();
    result.frames = 256;
    result.bytes = sizeof(pcm);
    if (measure(result).hash) return 4;
    for (unsigned i = 0; i < 256; ++i) pcm[i] = 0.75f - float(i) * .001f;
    const auto original = pcm;
    queued(image, result.id, 123, 88, now);
    status = E_PENDING;
    if ((*slot)(image, &result) != E_PENDING || observingMix(now)) return 5;
    status = S_OK;
    ++result.id.sequence;
    (*slot)(image, &result);
    --result.id.sequence;
    (*slot)(thunk, &result);
    if (observingMix(now)) return 6;
    (*slot)(image, &result);
    now = GetTickCount64();
    if (!observingMix(now)) return 7;
    auto changed = pcm;
    changed[1] = 0.f;
    observeFrame(300, 1, 2, changed.data(), now);
    observeFrame(301, 9, 7, pcm.data(), now);
    flush(now + OBSERVATION_MS);
    if (pcm != original || logs.find("officer=88") == logs.npos ||
        logs.find("sound=9 slot=7") == logs.npos) return 8;
    reset();
    logs.clear();
    beginDispatch(23, now);
    queued(image, result.id, 123, 0, now);
    queued(image, result.id, 123, 0, now);
    result.bytes = 3;
    (*slot)(image, &result);
    flush(now + OBSERVATION_MS);
    if (observingMix(now) || logs.find("source=candidate officer=0 nearbyLine=23") == logs.npos ||
        logs.find("signature=0") == logs.npos || logs.find("source=") != logs.rfind("source=")) return 9;
    reset();
    logs.clear();
    beginDispatch(21, now, 111);
    beginDispatch(22, now, 112);
    queued(image, result.id, 123, 0, now + 250);
    queued(image, result.id, 124, 0, now + 250);
    flush(now + 250 + OBSERVATION_MS);
    if (logs.find("nearbySeq=111 ageMs=250 windows=2") == logs.npos ||
        logs.find("nearbySeq=112 ageMs=250 windows=2") == logs.npos) return 17;
    police_runtime::mode = police_runtime::Mode::Subtitles;
    if ((*slot)(image, &result) != S_OK || observingMix(now)) return 10;
    if (!VirtualFree(image, 0, MEM_RELEASE)) return 11;
    std::puts("Verified XApu timing, stream isolation, invalid buffers, candidate limits and exact PCM matching.");
    return 0;
}
#endif
