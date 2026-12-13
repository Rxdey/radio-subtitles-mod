#include "radio-logo.h"
#include "logo-compat.h"
#include "logo-binding.h"
#include "vicehook-api.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace radio_subtitles::local {
namespace {

constexpr std::uintptr_t LOOKUP = 0x4f66960;
constexpr std::uintptr_t CREATE = 0x5204e60;
constexpr std::uintptr_t TEXTURE_SLOTS = 0x9c3e108;
using Lookup = std::uintptr_t(WINAPI*)(std::uint64_t);
using Create = std::uintptr_t(WINAPI*)(std::uint64_t, void*, UINT64, UINT64, void*, UINT64, UINT64,
                                      void*, UINT64, UINT64);

struct Logo {
    bool failed{}, missing{};
    LogoTiming timing;
    LogoBinding binding;
    LogoResult last = LogoResult::Restored;
    LogoPixels* pixels{};
    ULONGLONG next{};
};
Logo logo;

template<class T> T read(std::uintptr_t addr) {
    T value{};
    if (!addr || !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(addr),
                                   &value, sizeof(value), nullptr)) return {};
    return value;
}

bool compatible(std::uintptr_t game) {
    constexpr std::array<BYTE, 8> CREATE_ENTRY{0xe9,0x4b,0x70,0x14,0xfb,0xcc,0xcc,0xcc};
    if (getGameVersion() != 1794606036) return false;
    if (!validLogoLookup(game + LOOKUP, read<LookupBytes>(game + LOOKUP), [](std::uintptr_t addr) {
            MEMORY_BASIC_INFORMATION info{};
            if (!VirtualQuery(reinterpret_cast<void*>(addr), &info, sizeof(info)) ||
                info.State != MEM_COMMIT || info.Protect != PAGE_EXECUTE_READ) return TlsBytes{};
            return read<TlsBytes>(addr);
        })) throw std::runtime_error("Logo: texture lookup signature mismatch");
    if (read<std::array<BYTE, 8>>(game + CREATE) != CREATE_ENTRY)
        throw std::runtime_error("Logo: texture creation signature mismatch");
    return true;
}

std::uintptr_t findSlot(std::uintptr_t game) {
    const auto slots = read<std::uintptr_t>(game + TEXTURE_SLOTS);
    if (!slots) return 0;
    const auto handle = reinterpret_cast<Lookup>(game + LOOKUP)(VAULT_ART);
    const auto index = read<UINT64>(handle) >> 48;
    if (!index || index == 0xffff) return 0;
    return slots + index * 16;
}

std::uintptr_t createIcon(std::uintptr_t game) {
    // 游戏创建线性 RGBA8 纹理。描述及放置参数均单独预留空间，像素由驻留模块持有。
    alignas(16) BYTE desc[256]{0,1,0,1,1,0,1,0x1c,0,0,1,0,0x40};
    alignas(16) UINT64 placement[32]{};
    alignas(16) UINT64 clear[32]{};
    placement[2] = reinterpret_cast<UINT64>(logo.pixels);
    placement[3] = sizeof(LogoPixels);
    return reinterpret_cast<Create>(game + CREATE)(VAULT_ART, desc, 1, 2, placement, 8, 0, clear, 0, 0);
}

bool exchange(std::uintptr_t entry, std::uintptr_t expected, std::uintptr_t next) {
    MEMORY_BASIC_INFORMATION info{};
    if (!entry || entry % 8 || !VirtualQuery(reinterpret_cast<void*>(entry), &info, sizeof(info)) ||
        info.State != MEM_COMMIT || info.Protect != PAGE_READWRITE) return false;
    return InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(entry),
        reinterpret_cast<void*>(next), reinterpret_cast<void*>(expected)) == reinterpret_cast<void*>(expected);
}

struct WheelTextures {
    std::uintptr_t game;
    std::uintptr_t slot() const { return findSlot(game); }
    std::uintptr_t create() const { return createIcon(game); }
    std::uintptr_t current(std::uintptr_t address) const { return read<std::uintptr_t>(address); }

    LogoTexture inspect(std::uintptr_t object) const {
        const auto view = object ? read<std::uintptr_t>(object + 0x28) : 0;
        return {object, view, view ? read<std::uintptr_t>(view + 0x18) : 0};
    }

    bool replace(std::uintptr_t address, std::uintptr_t expected, std::uintptr_t next) const {
        return address == slot() && exchange(address, expected, next);
    }
};

LogoResult safeUpdate(std::uintptr_t game, bool wanted, ULONGLONG now) {
    WheelTextures backend{game};
    __try {
        return wanted ? logo.binding.publish(backend, now) : logo.binding.restore(backend);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ?
                EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        logo.binding.retryAt = now + LogoBinding::RETRY_MS;
        return LogoResult::Failed;
    }
}

void report(LogoResult result) {
    if (result == logo.last && result != LogoResult::Attached) return;
    logo.last = result;
    switch (result) {
    case LogoResult::Waiting: logError("Logo: waiting for a valid wheel slot, using original icon"); break;
    case LogoResult::Attached: logError("Logo: fresh texture attached, wheel refresh requested"); break;
    case LogoResult::Failed: logError("Logo: invalid texture or access failure, retry in 5s"); break;
    case LogoResult::Changed: logError("Logo: slot changed during publication, retry in 5s"); break;
    case LogoResult::RestoreFailed: logError("Logo: cannot safely restore changed slot"); break;
    default: break;
    }
}

void prepare(std::uintptr_t game, const fs::path& path) {
    if (!compatible(game)) throw std::runtime_error("Logo: unsupported texture functions");
    auto* pixels = static_cast<LogoPixels*>(VirtualAlloc(nullptr, sizeof(LogoPixels),
        MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!pixels) throw std::runtime_error("Logo: failed to allocate pixels");
    try {
        // 发布包永远不写入用户的 logo.png，缺省时才使用自带图标。
        const auto image = path.filename() == L"logo.png" && !fs::exists(path)
            ? path.parent_path() / L"default-logo.png" : path;
        readLogo(image, *pixels);
    } catch (...) {
        VirtualFree(pixels, 0, MEM_RELEASE);
        throw;
    }
    logo.pixels = pixels;
    logError("Logo: ready, waiting for wheel", path);
}

}

void observeLogoScene(ULONGLONG now, bool loading, bool gameplay) {
    logo.timing.observe(now, loading, gameplay);
}

void updateRadioLogo(std::uintptr_t game, std::uintptr_t manager, const fs::path& path) {
    const auto now = GetTickCount64();
    if (!manager || logo.failed || !logo.timing.ready(now) || now < logo.next) return;
    logo.next = now + 400;
    try {
        if (!logo.pixels && !path.empty()) prepare(game, path);
        if (!logo.pixels) return;
        const bool wanted = !path.empty() && useLogoSlot(manager, LogoRow::Check);
        if (!wanted && !logo.missing && !path.empty()) logError("Logo: slot unavailable, keeping original icons");
        logo.missing = !wanted;
        const auto result = safeUpdate(game, wanted, now);
        report(result);
        if (result == LogoResult::Attached || result == LogoResult::Active) {
            const bool refresh = logo.timing.refresh || result == LogoResult::Attached;
            if (useLogoSlot(manager, refresh ? LogoRow::Refresh : LogoRow::Attach)) {
                if (logo.timing.refresh && result == LogoResult::Active)
                    logError("Logo: existing texture verified after loading, wheel refresh requested");
                logo.timing.refresh = false;
                return;
            }
        }
        useLogoSlot(manager, LogoRow::Restore);
        if (wanted && logo.binding.entry && safeUpdate(game, false, now) == LogoResult::RestoreFailed)
            report(LogoResult::RestoreFailed);
    } catch (const std::exception& error) {
        logo.failed = true;
        logError(error.what(), path);
        useLogoSlot(manager, LogoRow::Restore);
    }
}

}
