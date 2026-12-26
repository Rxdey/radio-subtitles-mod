#include "native-frame.h"

#include <cstring>

namespace radio_subtitles::local {
namespace {

template<class T> T field(std::uintptr_t address) noexcept {
    return *reinterpret_cast<const volatile T*>(address);
}

bool ownsStation(std::uintptr_t game, const NativeTarget& t) noexcept {
    if (!t.manager || !t.station || !t.asset || t.sound > 0xcc ||
        field<std::uintptr_t>(game + 0xAB5CDF8) != t.manager ||
        field<std::uintptr_t>(t.station + 0x360) != t.asset ||
        field<unsigned>(t.asset + 8) != STATION_ID || field<WORD>(t.station + 8) != t.sound) return false;

    // 只对候选波形复核全表，防止相邻两次脚本轮询之间切台或编号被复用。
    const auto count = field<unsigned>(t.manager + 0x840);
    if (!count || count > 256) return false;
    bool found = false;
    for (unsigned i = 0; i < count; ++i) {
        const auto station = field<std::uintptr_t>(t.manager + 0x40 + i * 8);
        if (!station) return false;
        if (field<WORD>(station + 8) != t.sound) continue;
        if (found || station != t.station) return false;
        found = true;
    }
    return found;
}

bool ownsSound(std::uintptr_t game, const NativeTarget& t, ULONGLONG now) noexcept {
    if (!ownsStation(game, t)) return false;
    if ((t.vehicleOnly ? now >= t.vehicleUntil : (!t.exterior && t.voice == UINT32_MAX)) ||
        field<unsigned>(t.station + 0x61c) != t.voice) return false;

    // 上下车时 CURRENT 在本台和空指针之间切换，波形却仍在出声。
    // 只桥接已确认的车载流，其他台、过期状态或失效的玩家 voice 都不能借此接管。
    const auto current = field<std::uintptr_t>(t.manager + 0xf60);
    if (current && current != t.station) return false;
    const bool changedView = (current == 0) != t.exterior;
    if (changedView && (now >= t.vehicleUntil || t.voice == UINT32_MAX)) return false;
    return true;
}

bool inWavePool(std::uintptr_t game, std::uintptr_t wave) noexcept {
    const auto pool = game + 0x9AF29F8;
    const auto begin = field<std::uintptr_t>(pool);
    const auto count = field<unsigned>(pool + 8);
    const auto stride = field<unsigned>(pool + 12);
    return begin && count && count <= 0x500 && stride >= 0x80 && stride <= 0x800 &&
        stride % 16 == 0 && wave >= begin && (wave - begin) % stride == 0 &&
        (wave - begin) / stride < count && field<std::uintptr_t>(wave) == game + 0x65F4E20;
}

FrameResult writeFrame(std::uintptr_t game, const NativeTarget& t,
                       std::uintptr_t wave, AudioFeed stream, ULONGLONG now) noexcept {
    if (field<WORD>(wave + 0x34) != t.sound) return FrameResult::Other;
    if (!(t.unattended ? ownsStation(game, t) : ownsSound(game, t, now))) return FrameResult::Rejected;
    const auto clock = field<std::uintptr_t>(game + 0xA924088);
    WaveSlots slots{};
    if (!clock || !readWaveSlots(game, wave, slots)) return FrameResult::Rejected;
    auto* pcm = slots.data;
    const auto left = slots.left, right = slots.right;
    MixerBlock block{};
    const auto tick = field<unsigned>(clock + 0x1548);
    const bool ready = stream.pull(tick, block);
    if (slots.channels == 1) {
        for (unsigned i = 0; i < MIX_FRAMES; ++i)
            block.left[i] = (block.left[i] + block.right[i]) * .5f;
    } else {
        std::memcpy(pcm + right * MIX_FRAMES, block.right.data(), sizeof(block.right));
    }
    std::memcpy(pcm + left * MIX_FRAMES, block.left.data(), sizeof(block.left));
    return ready ? FrameResult::Written : FrameResult::Silence;
}

}

bool readWaveSlots(std::uintptr_t game, std::uintptr_t wave, WaveSlots& slots) noexcept {
    __try {
        if (!inWavePool(game, wave)) return false;
        const auto mixer = field<std::uintptr_t>(game + 0xA923120);
        if (!mixer) return false;
        // 游戏分配每槽 256 个浮点数，+0x20 是真实槽数，+0x28 是通道首地址。
        const auto capacity = field<unsigned>(mixer + 0x20);
        const auto buffer = field<std::uintptr_t>(mixer + 0x28);
        const auto channels = field<WORD>(wave + 0x78);
        if (!buffer || buffer % 16 || !capacity || capacity > 0xffff ||
            (channels != 1 && channels != 2)) return false;
        const auto left = field<WORD>(wave + 8);
        const auto right = channels == 1 ? left : field<WORD>(wave + 10);
        if (left >= capacity || right >= capacity || (channels == 2 && left == right))
            return false;
        slots = {reinterpret_cast<float*>(buffer), field<WORD>(wave + 0x34), left, right, channels};
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ?
                EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

FrameResult mixNativeFrame(std::uintptr_t game, const NativeTarget& target,
                           std::uintptr_t wave, AudioFeed stream, ULONGLONG now) noexcept {
    // 读档时游戏可能已经释放旧对象。音频线程不能分配内存或输出日志。
    __try {
        return writeFrame(game, target, wave, stream, now);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ?
                EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return FrameResult::Rejected;
    }
}

}
