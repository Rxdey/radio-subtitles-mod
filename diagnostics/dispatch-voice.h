#pragma once
#ifndef RADIO_PUBLIC_BUILD
#include <Windows.h>
#include <cstdint>

namespace dispatch_voice {
void install(std::uintptr_t game);
void bind(void* task, std::uint64_t line, ULONGLONG now, const void* controller = nullptr, const void* command = nullptr);
void update(void* task, unsigned outer);
void flush(ULONGLONG now);
void reset();
}
#endif
