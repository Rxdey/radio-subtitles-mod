#pragma once

#include <cstdint>

namespace radio_subtitles::local {

// 加载期间可能连续切换脚本线程、重建纹理表。回到游玩画面后再等资源稳定。
struct LogoTiming {
    bool waiting = true;
    bool refresh = false;
    std::uint64_t readyAt{};

    void observe(std::uint64_t now, bool loading, bool gameplay) {
        if (loading) waiting = true;
        if (!waiting || !gameplay || loading) return;
        waiting = false;
        refresh = true;
        readyAt = now + 1200;
    }

    bool ready(std::uint64_t now) const { return !waiting && now >= readyAt; }
};

struct LogoTexture {
    std::uintptr_t object{}, view{}, resource{};
    bool valid() const { return object && view && resource; }
    bool operator==(const LogoTexture&) const = default;
};

enum class LogoResult { Waiting, Active, Attached, Cooldown, Failed, Changed, RestoreFailed, Restored };

// 只替换已经核对过的槽位。旧场景的纹理对象即使地址可读，也不能跨槽复用。
struct LogoBinding {
    static constexpr std::uint64_t RETRY_MS = 5000;
    LogoTexture custom{}, original{};
    std::uintptr_t entry{};
    std::uint64_t retryAt{};

    template<class Backend>
    LogoResult restore(Backend& backend) {
        if (!entry) return LogoResult::Restored;
        const auto slot = backend.slot();
        if (!slot) return LogoResult::Waiting;
        if (slot == entry && backend.current(slot) == custom.object) {
            if (!original.valid() || backend.inspect(original.object) != original ||
                !backend.replace(slot, custom.object, original.object)) return LogoResult::RestoreFailed;
        }
        entry = 0;
        original = {};
        return LogoResult::Restored;
    }

    template<class Backend>
    LogoResult publish(Backend& backend, std::uint64_t now) {
        const auto slot = backend.slot();
        if (!slot) return LogoResult::Waiting;
        const auto current = backend.current(slot);
        if (!current) return LogoResult::Waiting;
        const bool owned = entry == slot && current == custom.object;
        const auto live = backend.inspect(current);
        if (owned && live.valid() && live == custom) return LogoResult::Active;
        if (!owned && !live.valid()) return LogoResult::Waiting;
        if (now < retryAt) return LogoResult::Cooldown;

        // 无法确认旧纹理是否还被渲染线程引用，不手动释放游戏对象。
        retryAt = now + RETRY_MS;
        const auto replacement = backend.inspect(backend.create());
        if (!replacement.valid() || replacement.object == current) return LogoResult::Failed;
        if (!backend.replace(slot, current, replacement.object)) return LogoResult::Changed;
        if (!owned) original = current == custom.object ? LogoTexture{} : live;
        entry = slot;
        custom = replacement;
        return LogoResult::Attached;
    }
};

}
