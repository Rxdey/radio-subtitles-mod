#include "dispatch-text-probe.h"
#include "police-runtime.h"
#include "dispatch-playback.h"

#include "vicehook-api.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <intrin.h>

namespace {

constexpr std::uintptr_t BUILD_RETURN_RVA = 0x0243863B;
constexpr std::uintptr_t FORMAT_RETURN_RVA = 0x02438657;
constexpr std::size_t TEXT_BYTES = 4096;
constexpr std::size_t RELAY_BYTES = 12;
constexpr std::size_t NEAR_JUMP_BYTES = 5;
constexpr SHORT ORIGINAL_ENTRY = 0x5741;
constexpr SHORT JUMP_TO_PADDING = -0x0615;  // EB F9

struct CodeSite {
    std::uintptr_t entry;
    std::uintptr_t relay;
    std::array<std::uint8_t, 12> prologue;
};

constexpr CodeSite BUILD_SITE{0x024386D0, 0x024383D2, {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53
}};
constexpr CodeSite FORMAT_SITE{0x02438B40, 0x02438554, {
    0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x38
}};

struct TrampolineCode {
    std::array<std::uint8_t, 2> prologue{0x41, 0x57};  // push r15
    std::array<std::uint8_t, 6> jump{0xFF, 0x25, 0, 0, 0, 0};
    std::array<std::uint8_t, sizeof(std::uintptr_t)> continuation{};
    // Windows 栈展开需要知道跳板已经执行了 push r15。
    std::array<std::uint8_t, 8> unwind{1, 2, 1, 0, 2, 0xF0, 0, 0};
};

struct Hook {
    std::atomic<void*> original{nullptr};
    RUNTIME_FUNCTION unwind{
        0, offsetof(TrampolineCode, continuation), offsetof(TrampolineCode, unwind)
    };
};

struct GrammarSelection {
    std::uint32_t rule;
    std::array<std::uint8_t, 20> intermediate;
    std::int32_t variant;
};

struct PendingLine {
    unsigned capture;
    const void* output;
    GrammarSelection selection;
    bool hasSelection;
    ULONGLONG builtAt;
};

using BuildLine = bool (WINAPI*)(void*, void*, void*, const void*);
using FormatLine = void (WINAPI*)(void*);
Hook buildHook;
Hook formatHook;
std::atomic<unsigned>* captureState = nullptr;
std::uintptr_t imageBase = 0;
thread_local PendingLine pending{};

bool readMemory(const void* source, void* output, std::size_t size) {
    SIZE_T read = 0;
    return ReadProcessMemory(GetCurrentProcess(), source, output, size, &read) && read == size;
}

bool readLine(const void* source, char (&text)[TEXT_BYTES]) {
    std::array<std::uint8_t, 16> value{};
    if (!readMemory(source, value.data(), value.size())) {
        return false;
    }

    // 引擎字符串的末字节标明内联或堆存储，堆字符串的长度位于偏移 8。
    std::size_t length = value.back() & 0x7F;
    if (value.back() & 0x80) {
        if (!length || length > value.size() - 1) {
            return false;
        }
        std::memcpy(text, value.data(), length);
    } else {
        std::uint16_t size = 0;
        const char* characters = nullptr;
        std::memcpy(&size, value.data() + 8, sizeof(size));
        std::memcpy(&characters, value.data(), sizeof(characters));
        length = size;
        if (!length || length >= sizeof(text) || !readMemory(characters, text, length)) {
            return false;
        }
    }

    text[length] = '\0';

    return text[0] != '\0';
}

void logSelection(const char* phase, const PendingLine& line, const void* output) {
    char text[TEXT_BYTES]{};
    const bool readable = output && readLine(output, text);
    for (char& character : text) {
        if (character == '\r' || character == '\n' || character == '\t') {
            character = ' ';
        }
    }
    char message[TEXT_BYTES + 145]{};
    std::snprintf(message, sizeof(message),
        "[PoliceDispatchProbe] capture=%u phase=%s rule=0x%08X variant=%d text=%s",
        line.capture, phase, line.hasSelection ? line.selection.rule : 0,
        line.hasSelection ? line.selection.variant : -1,
        readable ? text : "(no text)");
    logLine(message);
}

bool WINAPI observeBuildLine(void* grammar, void* output, void* fragments, const void* context) {
    const auto original = reinterpret_cast<BuildLine>(buildHook.original.load(std::memory_order_acquire));
    const auto capture = captureState->load(std::memory_order_relaxed);
    const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    const bool result = original(grammar, output, fragments, context);
    if (caller == imageBase + BUILD_RETURN_RVA && police_runtime::diagnostics()) {
        pending = {capture, output, {}, false, GetTickCount64()};
        pending.hasSelection = readMemory(context, &pending.selection, sizeof(pending.selection));
        if (capture) logSelection(result ? "assembled" : "unresolved", pending, result ? output : nullptr);
        if (!result) {
            pending = {};
        }
    }
    return result;
}

void WINAPI observeFormatLine(void* output) {
    const auto original = reinterpret_cast<FormatLine>(formatHook.original.load(std::memory_order_acquire));
    const auto capture = captureState->load(std::memory_order_relaxed);
    const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    original(output);
    if (!police_runtime::enabled() || caller != imageBase + FORMAT_RETURN_RVA) {
        return;
    }
    // 只有同线程、同一输出对象的相邻构造和格式化才携带语法选择。
    const auto line = pending;
    pending = {};
    DispatchSelection selection{};
    if (police_runtime::diagnostics()) {
        const bool paired = line.output == output && GetTickCount64() - line.builtAt <= 1000;
        if (paired && line.hasSelection) {
            selection = {line.selection.rule, line.selection.variant, true};
        }
        if (capture) {
            logSelection("formatted", paired && line.capture == capture ? line :
                PendingLine{capture, output, {}, false, 0}, output);
        }
    }

    char text[TEXT_BYTES]{};
    if (readLine(output, text)) {
        rememberDispatchText(text, selection);
    }
}

bool isPadding(const std::uint8_t* address, std::size_t size) {
    std::array<std::uint8_t, RELAY_BYTES> bytes{};
    return readMemory(address, bytes.data(), size) &&
        std::all_of(bytes.begin(), bytes.begin() + size, [](auto byte) { return byte == 0xCC; });
}

void* createTrampoline(std::uintptr_t entry, Hook& hook) {
    TrampolineCode code{};
    const auto continuation = entry + code.prologue.size();
    std::memcpy(code.continuation.data(), &continuation, sizeof(continuation));

    void* const memory = VirtualAlloc(nullptr, sizeof(code), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!memory) {
        return nullptr;
    }
    std::memcpy(memory, &code, sizeof(code));

    DWORD protection = 0;
    if (VirtualProtect(memory, sizeof(code), PAGE_EXECUTE_READ, &protection) &&
        FlushInstructionCache(GetCurrentProcess(), memory, sizeof(code)) &&
        RtlAddFunctionTable(&hook.unwind, 1, reinterpret_cast<DWORD64>(memory))) {
        return memory;
    }

    VirtualFree(memory, 0, MEM_RELEASE);
    return nullptr;
}

bool installHook(const CodeSite& site, Hook& hook, std::uintptr_t observer) {
    const auto entry = imageBase + site.entry;
    auto* const padding = reinterpret_cast<std::uint8_t*>(entry - NEAR_JUMP_BYTES);
    auto* const relay = reinterpret_cast<std::uint8_t*>(imageBase + site.relay);
    std::array<std::uint8_t, CodeSite{}.prologue.size()> prologue{};
    if (entry % alignof(SHORT) ||
        !readMemory(reinterpret_cast<void*>(entry), prologue.data(), prologue.size()) ||
        prologue != site.prologue || !isPadding(padding, NEAR_JUMP_BYTES) || !isPadding(relay, RELAY_BYTES)) {
        return false;
    }

    void* const trampoline = createTrampoline(entry, hook);
    if (!trampoline) {
        return false;
    }

    // 两处跳转位于同一页。先完成跳转目标，再原子替换入口的两字节指令。
    const auto span = site.entry - site.relay + sizeof(SHORT);
    DWORD protection = 0;
    if (!VirtualProtect(relay, span, PAGE_EXECUTE_READWRITE, &protection)) {
        RtlDeleteFunctionTable(&hook.unwind);
        VirtualFree(trampoline, 0, MEM_RELEASE);
        return false;
    }

    std::array<std::uint8_t, RELAY_BYTES> farJump{0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0};
    std::array<std::uint8_t, NEAR_JUMP_BYTES> nearJump{0xE9, 0, 0, 0, 0};
    const auto displacement = static_cast<std::int32_t>(
        static_cast<std::intptr_t>(site.relay) - static_cast<std::intptr_t>(site.entry));
    std::memcpy(farJump.data() + 2, &observer, sizeof(observer));
    std::memcpy(nearJump.data() + 1, &displacement, sizeof(displacement));
    std::memcpy(relay, farJump.data(), farJump.size());
    std::memcpy(padding, nearJump.data(), nearJump.size());

    const bool ready = FlushInstructionCache(GetCurrentProcess(), relay, span) != FALSE;
    hook.original.store(trampoline, std::memory_order_release);
    const bool installed = ready &&
        InterlockedCompareExchange16(reinterpret_cast<volatile SHORT*>(entry), JUMP_TO_PADDING, ORIGINAL_ENTRY) == ORIGINAL_ENTRY;
    if (!installed) {
        std::memset(relay, 0xCC, RELAY_BYTES);
        std::memset(padding, 0xCC, NEAR_JUMP_BYTES);
        RtlDeleteFunctionTable(&hook.unwind);
        VirtualFree(trampoline, 0, MEM_RELEASE);
    }
    if (!FlushInstructionCache(GetCurrentProcess(), relay, span)) {
        logLine("[PoliceDispatchProbe] Could not flush dispatch code instructions.");
    }
    DWORD unused = 0;
    if (!VirtualProtect(relay, span, protection, &unused)) {
        logLine("[PoliceDispatchProbe] Could not restore dispatch code page protection.");
    }
    return installed;
}

}

void installDispatchTextProbe(std::uintptr_t gameBase, std::atomic<unsigned>& capture) {
    imageBase = gameBase;
    captureState = &capture;
    const bool build = installHook(BUILD_SITE, buildHook, reinterpret_cast<std::uintptr_t>(observeBuildLine));
    const bool format = installHook(FORMAT_SITE, formatHook, reinterpret_cast<std::uintptr_t>(observeFormatLine));

    char message[192]{};
    std::snprintf(message, sizeof(message),
        "[PoliceDispatchProbe] Build observer: %s. Format observer: %s.",
        build ? "ready" : "unavailable", format ? "ready" : "unavailable");
    logLine(message);
}
