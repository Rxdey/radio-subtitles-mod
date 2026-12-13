#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

namespace radio_subtitles::local {

using LookupBytes = std::array<std::uint8_t, 14>;
using TlsBytes = std::array<std::uint8_t, 17>;

// Larp loader 的 tls.rs 将读取线程局部存储的指令改为调用寄存器专用跳板。
// 同时核对调用点、填充、跳板寄存器和槽偏移，不接受任意函数重定向。
template<class ReadThunk>
bool validLogoLookup(std::uintptr_t entry, const LookupBytes& bytes, ReadThunk readThunk) {
    constexpr LookupBytes ORIGINAL{0x56,0x48,0x83,0xec,0x20,0x65,0x48,0x8b,4,0x25,0x58,0,0,0};
    if (bytes == ORIGINAL) return true;
    constexpr std::array<std::uint8_t, 4> PAD{0x0f,0x1f,0x40,0};
    if (!std::equal(ORIGINAL.begin(), ORIGINAL.begin() + 5, bytes.begin()) ||
        bytes[5] != 0xe8 || !std::equal(PAD.begin(), PAD.end(), bytes.begin() + 10)) return false;
    std::int32_t displacement{};
    std::memcpy(&displacement, bytes.data() + 6, sizeof(displacement));
    const auto code = readThunk(entry + 10 + displacement);
    constexpr std::array<std::uint8_t, 12> LOAD{0x65,0x48,0x8b,4,0x25,0x58,0,0,0,0x48,0x8d,0x80};
    std::uint32_t offset{};
    std::memcpy(&offset, code.data() + 12, sizeof(offset));
    return std::equal(LOAD.begin(), LOAD.end(), code.begin()) && offset % 8 == 0 &&
        offset < 65536 && code.back() == 0xc3;
}

}
