#pragma once

#include <cstdint>

void expireDispatchTasks();
void installDispatchPlayback(std::uintptr_t gameBase);
struct DispatchSelection {
    std::uint32_t rule = 0;
    std::int32_t variant = -1;
    bool known = false;
};

void rememberDispatchText(const char* text, DispatchSelection selection);
