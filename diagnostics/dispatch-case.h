#pragma once
#include <Windows.h>
#include <array>
#include <cstdint>

namespace dispatch_case {
using Address = std::uintptr_t;
struct Params {
    unsigned count{};
    std::array<unsigned, 4> values{};
};

template<class T> T field(Address object, unsigned offset) {
    return *reinterpret_cast<const volatile T*>(object + offset);
}

#ifndef RADIO_PUBLIC_BUILD
constexpr unsigned INDEX_MASK = 0x1ffff;
constexpr int UNKNOWN = -2;
struct Context {
    Address controller{};
    int incident{UNKNOWN};
    unsigned category{}, selector{};
};
// 仅在调度命令同步创建期间使用，嵌套调用返回后恢复外层上下文。
inline thread_local Context current{};
// 句柄低位是池索引，高位是代次。读前、读后校验，避免复用的池槽被误关联。
inline int incidentId(Address pool, unsigned handle) {
    if (handle == INDEX_MASK) return -1;
    const unsigned index = handle & INDEX_MASK;
    if (!pool || field<int>(pool, 12) <= static_cast<int>(index)) return UNKNOWN;
    const auto base = field<Address>(pool, 0);
    const auto stride = field<unsigned>(pool, 8);
    const auto slots = field<Address>(pool, 0x28);
    const auto mask = field<unsigned>(pool, 0x30);
    if (!base || !slots || stride < 0x2c30 || stride > 0x100000) return UNKNOWN;
    const auto flags = field<unsigned>(slots, index * 4);
    if ((flags ^ handle) > INDEX_MASK || (flags & mask) != mask) return UNKNOWN;
    const auto id = field<int>(base + Address(index) * stride, 0x2c2c);
    return flags == field<unsigned>(slots, index * 4) && id >= 0 ? id : UNKNOWN;
}

inline bool readContext(Address game, Address report, Context& ctx) {
    __try {
        ctx.controller = field<Address>(report, 0x70);
        ctx.category = field<unsigned>(report, 0xb4);
        ctx.selector = field<unsigned>(report, 0xc0);
        ctx.incident = incidentId(field<Address>(game, 0xa02ceb8), field<unsigned>(report, 0x88));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

#endif

inline bool readParams(Address command, Params& params) {
    __try {
        params.count = field<unsigned>(command, 0xd4);
        if (params.count > params.values.size()) return false;
        for (unsigned i = 0; i < params.count; ++i)
            params.values[i] = field<unsigned>(command, 0xc4 + 4 * i);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// 只检测命令实际携带的参数，未使用的槽可能残留上一条的值。
inline bool isPlayerDispatch(const Params& params) {
    constexpr unsigned PLAYER_DISPATCH = 0xB6435A42;
    if (params.count > params.values.size()) return false;
    for (unsigned i = 0; i < params.count; ++i)
        if (params.values[i] == PLAYER_DISPATCH) return true;
    return false;
}
}
