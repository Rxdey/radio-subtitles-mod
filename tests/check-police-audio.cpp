#include "police-audio.h"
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
    police_runtime::mode = police_runtime::Mode::Subtitles;
    if ((*slot)(image, &result) != S_OK || observingMix(now)) return 10;
    if (!VirtualFree(image, 0, MEM_RELEASE)) return 11;
    std::puts("Verified XApu timing, stream isolation, invalid buffers, candidate limits and exact PCM matching.");
    return 0;
}
#endif
