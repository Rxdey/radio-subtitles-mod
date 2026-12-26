#pragma once

#include <Windows.h>
#include <cstdint>

// 使用 ViceHook 的公开 C ABI；这些声明只覆盖字幕插件用到的接口。
extern "C" {
__declspec(dllimport) void blockGameInput(std::uint32_t what);
__declspec(dllimport) void blockGameKey(std::uint32_t vk);
__declspec(dllimport) void drawRect(float x, float y, float width, float height, std::uint32_t color);
__declspec(dllimport) void drawText(const char* text, float x, float y, float size, std::uint32_t color, int align);
__declspec(dllimport) void scriptRegister(HMODULE module, void (*entry)());
__declspec(dllimport) void scriptUnregister(HMODULE module);
__declspec(dllimport) void scriptWait(DWORD milliseconds);

using KeyboardHandler = void (*)(
    DWORD key, WORD repeats, BYTE scanCode, BOOL extended, BOOL alt, BOOL wasDown, BOOL isUp);
__declspec(dllimport) void keyboardHandlerRegister(KeyboardHandler handler);
__declspec(dllimport) void keyboardHandlerUnregister(KeyboardHandler handler);

__declspec(dllimport) void nativeInit(std::uint64_t id);
__declspec(dllimport) void nativePush64(std::uint64_t cell);
__declspec(dllimport) std::uint64_t* nativeCall();
__declspec(dllimport) BOOL nativeExists(std::uint64_t id);

__declspec(dllimport) std::uint32_t getGameVersion();
__declspec(dllimport) void* getGameBase();
__declspec(dllimport) void logLine(const char* utf8);
__declspec(dllimport) void showNotification(const char* utf8);
}
