#pragma once

#include <atomic>
#include <cstdint>

void installDispatchTextProbe(std::uintptr_t gameBase, std::atomic<unsigned>& capture);
