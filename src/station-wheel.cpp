#include "station-wheel.h"
#include "radio-logo.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>

namespace radio_subtitles::local {
namespace {

// Xbox Series 1.0.2.1 的电台数据布局，参考 Salutatorian/our-radio v0.2.0。
// 列表前段是轮盘，后段包含环境电台。插入时必须整体保留后段及其顺序。
constexpr std::size_t TABLE = 0x08;
constexpr std::size_t LIST = 0x40;
constexpr std::size_t TOTAL = 0x840;
constexpr std::size_t VISIBLE = 0x964;
constexpr std::size_t DIRTY = 0x978;
constexpr std::size_t CURRENT = 0xF60;
constexpr std::size_t RESOURCE = 0x360;
constexpr std::size_t VOICE = 0x61C;
constexpr std::uint32_t UNUSED_ART = THRILLBILLY;
constexpr std::size_t MAX_STATIONS = (TOTAL - LIST) / sizeof(std::uintptr_t);

struct Row {
    std::uint32_t id;
    std::uint32_t label;
    std::uintptr_t art;
    std::uint64_t extra;
};

struct Table {
    Row* rows;
    std::uint16_t count;
    std::uint16_t capacity;
};

struct Station {
    alignas(16) std::array<BYTE, 0x670> data{};
    std::uintptr_t manager{}, source{};
    alignas(16) std::array<BYTE, 0x400> asset{};
    std::array<Row, 256> rows{};
};

static_assert(sizeof(Row) == 24);
Station station, nativeStation;

bool readBytes(std::uintptr_t address, void* dest, std::size_t bytes) {
    return address && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
        dest, bytes, nullptr);
}

template<class T>
T read(std::uintptr_t address) {
    T result{};
    readBytes(address, &result, sizeof(result));
    return result;
}

bool writable(std::uintptr_t address, std::size_t length) {
    MEMORY_BASIC_INFORMATION region{};
    if (!VirtualQuery(reinterpret_cast<void*>(address), &region, sizeof(region)) || region.State != MEM_COMMIT ||
        (region.Protect & PAGE_GUARD) || !(region.Protect & (PAGE_READWRITE | PAGE_WRITECOPY))) return false;
    return address - reinterpret_cast<std::uintptr_t>(region.BaseAddress) + length <= region.RegionSize;
}

template<class T>
void set(std::uintptr_t address, T value) {
    std::memcpy(reinterpret_cast<void*>(address), &value, sizeof(value));
}

bool buildStation(std::uintptr_t source, Station& dest, bool native) {
    if (read<std::uintptr_t>(source) != source || read<std::uintptr_t>(source + 0x18) != source + 0x20 ||
        read<std::uintptr_t>(source + 0x190) != source + 0x198 ||
        read<std::uintptr_t>(source + 0x268) != source + 0x270) return false;
    const auto asset = read<std::uintptr_t>(source + RESOURCE);
    if (!asset || !readBytes(source, dest.data.data(), dest.data.size()) ||
        !readBytes(asset, dest.asset.data(), 0x38)) return false;
    const auto clone = reinterpret_cast<std::uintptr_t>(dest.data.data());
    for (std::size_t i = 0; i < dest.data.size(); i += sizeof(std::uintptr_t)) {
        std::uintptr_t field{};
        std::memcpy(&field, dest.data.data() + i, sizeof(field));
        if (field >= source && field - source < dest.data.size()) set(clone + i, clone + (field - source));
    }

    // 游戏在更新电台时为 0xffff 分配声音编号，严禁沿用模板的编号。
    set(clone + 8, WORD{0xffff});
    // 原生模式保留曲目入口，让游戏为新对象创建自己的播放流。
    if (native) {
        const auto count = read<unsigned>(clone + 0x3c0);
        if (!count || count > 65535 || !read<std::uintptr_t>(clone + 0x3b8)) return false;
        set(clone + 0x652, BYTE{1}); // MUSIC_ONLY，仅作用于副本。
    } else {
        set(clone + 0x3c0, UINT64{0});
        set(clone + 0x3d8, UINT64{0});
    }
    constexpr std::pair<int, int> RESET[] = {
        {0x14, 0x18}, {0x20, 0x130}, {0x330, 0x33C}, {0x350, 0x360}, {0x368, 0x3A0},
        {0x3E7, 0x60A}
    };
    for (const auto& [begin, end] : RESET) std::fill(dest.data.begin() + begin, dest.data.begin() + end, BYTE{0});
    set(clone + 0x120, 10u);
    set(clone + 0x330, UINT32_MAX);
    set(clone + 0x340, UINT64{127});
    set(clone + 0x348, UINT64{127});
    set(clone + 0x3A0, -1.0);
    set(clone + VOICE, UINT32_MAX);
    const auto copy = reinterpret_cast<std::uintptr_t>(dest.asset.data());
    if (native) {
        // 不继承原台的插播、效果引用。游戏以全 1 表示未绑定混音效果。
        std::fill(dest.asset.begin() + 0x18, dest.asset.end(), BYTE{0});
        set(copy + 0x14, UINT32_MAX);
        set(copy + 0x2c, UINT32_MAX);
    }
    dest.source = source;
    set(copy + 8, STATION_ID);
    set(clone + RESOURCE, copy);
    return true;
}

bool syncRows(std::uintptr_t manager, bool enable, unsigned id = STATION_ID, bool* added = nullptr) {
    Table table = read<Table>(manager + TABLE);
    if (!table.rows || !table.count || table.count > 240 || table.count > table.capacity) return false;
    std::array<Row, 256> next{};
    if (!readBytes(reinterpret_cast<std::uintptr_t>(table.rows), next.data(), table.count * sizeof(Row))) return false;
    const auto end = next.begin() + table.count;
    const auto ours = std::find_if(next.begin(), end, [id](const Row& row) { return row.id == id; });
    if ((ours != end) == enable) return true;
    if (enable) {
        auto art = std::find_if(next.begin(), end, [](const Row& row) { return row.id == UNUSED_ART && row.art; });
        if (art == end) art = std::find_if(next.begin(), end, [](const Row& row) { return row.art != 0; });
        if (art == end) return false;
        next[table.count++] = Row{id, id, art->art, 0};
        if (added) *added = true;
    } else {
        std::move(ours + 1, end, ours);
        --table.count;
    }
    if (table.count > table.capacity || !writable(reinterpret_cast<std::uintptr_t>(table.rows), table.count * sizeof(Row))) {
        table.rows = station.rows.data();
        table.capacity = static_cast<std::uint16_t>(station.rows.size());
    }
    std::copy_n(next.data(), table.count, table.rows);
    // 结构尾部带填充字节，游戏紧随其后的字段不属于该表。
    std::memcpy(reinterpret_cast<void*>(manager + TABLE), &table, 12);
    return true;
}

// 1.0.2.1 的轮盘按资源 +1 中的两组标志判定可见性，再按 +0xC 排序。
// 隐藏台只切换轮盘可见性，保留它自己的标识、声音和节目。
struct ClubLease {
    std::uintptr_t manager{}, stationPtr{}, asset{};
    unsigned tail{}, order{}, newOrder{};
    BYTE flags{}, mask{};
    bool addedRow{};
};
ClubLease lease;

struct ClubInfo {
    NativeTarget target;
    unsigned index{}, maxOrder{};
};

bool inspectClub(std::uintptr_t manager, const std::uintptr_t* list, unsigned total,
                 unsigned visible, ClubInfo& info) {
    for (unsigned i = 0; i < total; ++i) {
        const auto item = list[i];
        const auto asset = read<std::uintptr_t>(item + RESOURCE);
        unsigned hash{}, order{};
        if (!item || !asset || !readBytes(asset + 8, &hash, sizeof(hash))) return false;
        if (hash == THRILLBILLY) {
            if (info.target.station) return false;
            info.target = {manager, item, asset, 0, UINT32_MAX};
            info.index = i;
        } else if (i < visible) {
            if (!readBytes(asset + 12, &order, sizeof(order))) return false;
            info.maxOrder = (std::max)(order, info.maxOrder);
        }
    }
    const auto& t = info.target;
    return t.station != 0;
}

bool borrowClub(const ClubInfo& info, unsigned visible) {
    const auto& t = info.target;
    static std::uintptr_t lastAsset{};
    const bool canEdit = writable(t.asset, 16);
    if (lastAsset != t.asset) {
        lastAsset = t.asset;
        logError("Optional Thrillbilly index=" + std::to_string(info.index) + " visible=" +
            std::to_string(visible) + " maxOrder=" + std::to_string(info.maxOrder) +
            " flags=" + std::to_string(read<BYTE>(t.asset + 1)) + " writable=" + std::to_string(canEdit));
    }
    if (info.index < visible || visible >= 39 || info.maxOrder >= 99998 || !canEdit) return false;
    const BYTE flags = read<BYTE>(t.asset + 1);
    const BYTE mask = ((flags & 0x30) == 0x10 ? 0x30 : 0) | ((flags & 0x0c) == 4 ? 0x0c : 0);
    if (!mask) return false;
    const auto order = read<unsigned>(t.asset + 12);
    bool added = false;
    if (!syncRows(t.manager, true, THRILLBILLY, &added)) return false;
    lease = {t.manager, t.station, t.asset, read<unsigned>(t.manager + TOTAL) - info.index, order, info.maxOrder + 1, flags, mask, added};
    set(t.asset + 12, lease.newOrder);
    set(t.asset + 1, static_cast<BYTE>(flags & ~mask));
    auto* list = reinterpret_cast<std::uintptr_t*>(t.manager + LIST);
    std::rotate(list + visible, list + info.index, list + info.index + 1);
    set(t.manager + VISIBLE, visible + 1);
    set(t.manager + DIRTY, BYTE{1});
    return true;
}

bool restoreClub(unsigned index, unsigned total, unsigned visible) {
    const auto& l = lease;
    if (!writable(l.asset, 16) || !l.tail || l.tail > total || (index < visible && total - l.tail < visible - 1))
        return false;
    if (l.addedRow && !syncRows(l.manager, false, THRILLBILLY)) return false;
    // 其他脚本可能在播放期间改动其余位，只恢复本插件改过的值。
    const auto flags = read<BYTE>(l.asset + 1);
    if (!(flags & l.mask)) set(l.asset + 1, static_cast<BYTE>(flags | (l.flags & l.mask)));
    if (read<unsigned>(l.asset + 12) == l.newOrder) set(l.asset + 12, l.order);
    if (index < visible) {
        auto* list = reinterpret_cast<std::uintptr_t*>(l.manager + LIST);
        std::rotate(list + index, list + index + 1, list + total - l.tail + 1);
        set(l.manager + VISIBLE, visible - 1);
    }
    set(l.manager + DIRTY, BYTE{1});
    lease = {};
    return true;
}

}

bool refreshWheelSong(std::uintptr_t manager) {
    // 仅使当前自电台的轮盘缓存失效，不改选台、图标或混音状态。
    if (!manager || !writable(manager, CURRENT + sizeof(std::uintptr_t))) return false;
    const auto current = read<std::uintptr_t>(manager + CURRENT);
    if (current != reinterpret_cast<std::uintptr_t>(station.data.data()) &&
        current != reinterpret_cast<std::uintptr_t>(nativeStation.data.data())) return false;
    set(manager + DIRTY, BYTE{1});
    return true;
}

bool useLogoSlot(std::uintptr_t manager, LogoRow action) {
    bool enable = action != LogoRow::Restore;
    // 纹理只能借用未在轮盘显示的藏金窟图标槽。绝不改写原台 UI 行和音频资源。
    static std::uintptr_t previousArt{};
    const auto table = read<Table>(manager + TABLE);
    const auto visible = read<unsigned>(manager + VISIBLE);
    const auto base = reinterpret_cast<std::uintptr_t>(table.rows);
    if (!visible || visible > 39 || !table.count || table.count > table.capacity || table.count > 240 ||
        !writable(base, sizeof(Row) * table.count)) return false;
    Row* ours{};
    for (unsigned i = 0; i < table.count; ++i) {
        auto& row = table.rows[i];
        if (row.id == STATION_ID) ours = &row;
        else if (row.art == VAULT_ART && row.id != 0x914c61b6) enable = false;
    }
    if (!ours) return false;
    for (unsigned i = 0; enable && i < visible; ++i) {
        const auto item = read<std::uintptr_t>(manager + LIST + i * 8);
        const auto asset = read<std::uintptr_t>(item + RESOURCE);
        unsigned id{};
        if (!asset || !readBytes(asset + 8, &id, sizeof(id)) || id == 0x914c61b6) enable = false;
    }
    // 先检查借用条件，纹理发布成功前不能让轮盘引用空槽。
    if (action == LogoRow::Check) return enable;
    if (!enable) {
        if (previousArt && ours->art == VAULT_ART) {
            ours->art = previousArt;
            set(manager + DIRTY, BYTE{1});
        }
        return false;
    }
    if (ours->art != VAULT_ART) {
        previousArt = ours->art;
        ours->art = VAULT_ART;
        set(manager + DIRTY, BYTE{1});
    } else if (action == LogoRow::Refresh) {
        // 纹理表重建后图标 ID 可能没变，仍需刷新轮盘缓存。
        set(manager + DIRTY, BYTE{1});
    }
    return true;
}

WheelResult syncClub(std::uintptr_t manager, bool enable) {
    if (!manager) return WheelResult::Waiting;
    if (lease.manager != manager) lease = {};
    if (!enable && !lease.manager) return WheelResult::Disabled;
    const auto total = read<unsigned>(manager + TOTAL);
    const auto visible = read<unsigned>(manager + VISIBLE);
    if (!total || !visible) return WheelResult::Waiting;
    if (total < 100 || total >= MAX_STATIONS || visible < 10 || visible > 39 ||
        visible >= total || !writable(manager, CURRENT + 8)) return WheelResult::Incompatible;
    const auto* list = reinterpret_cast<const std::uintptr_t*>(manager + LIST);
    ClubInfo info{};
    if (!inspectClub(manager, list, total, visible, info)) return WheelResult::Incompatible;
    const auto& t = info.target;
    if (lease.manager && (lease.stationPtr != t.station || lease.asset != t.asset))
        return WheelResult::Incompatible;
    if (enable && info.index < visible) return WheelResult::Available;
    std::uintptr_t current{};
    if (!readBytes(manager + CURRENT, &current, sizeof(current))) return WheelResult::Waiting;
    if (current == t.station) return WheelResult::SwitchAway;
    if (!enable)
        return restoreClub(info.index, total, visible) ? WheelResult::Disabled : WheelResult::Incompatible;
    if (lease.manager || !borrowClub(info, visible)) return WheelResult::Incompatible;
    return WheelResult::Available;
}

namespace {

WheelResult playingStatus(std::uintptr_t manager, std::uintptr_t ours, unsigned count, NativeTarget* route, bool exterior = false) {
    const auto voice = read<unsigned>(ours + VOICE);
    if (!exterior && voice == UINT32_MAX) return WheelResult::Selected;
    if (!route) return WheelResult::Playing;
    const auto asset = read<std::uintptr_t>(ours + RESOURCE);
    const auto sound = read<WORD>(ours + 8);
    if (sound == 0xffff) return WheelResult::Selected;
    if (sound > 0xcc || asset != reinterpret_cast<std::uintptr_t>(nativeStation.asset.data()) ||
        read<unsigned>(asset + 8) != STATION_ID) return WheelResult::Incompatible;
    const auto* list = reinterpret_cast<const std::uintptr_t*>(manager + LIST);
    for (unsigned i = 0; i < count; ++i) {
        if (list[i] == ours) continue;
        WORD other{};
        if (!list[i] || !readBytes(list[i] + 8, &other, sizeof(other))) return WheelResult::Waiting;
        if (sound == other) return WheelResult::Shared;
    }
    *route = {manager, ours, asset, sound, voice, exterior};
    return WheelResult::Playing;
}

bool prepareStation(Station& dest, const std::uintptr_t* list, unsigned visible,
                    unsigned total, std::uintptr_t current, bool native) {
    constexpr unsigned VCRR = 0xA7E557A1;
    std::uintptr_t source{};
    unsigned lastOrder{};
    for (unsigned i = 0; i < total; ++i) {
        const auto asset = read<std::uintptr_t>(list[i] + RESOURCE);
        if (!asset) continue;
        const auto hash = read<unsigned>(asset + 8);
        if (hash == STATION_ID) return false;
        if (i >= visible) continue;
        const auto order = read<unsigned>(asset + 12);
        if (order < 99998) lastOrder = (std::max)(lastOrder, order);
        if (hash == VCRR) source = list[i];
    }
    if (native) {
        if (!source || (source == current && source != dest.source)) return false;
        // 轮盘开关只移除入口，重新开启时复用对象，避免重复占用游戏的音源池。
        if (dest.source != source && !buildStation(source, dest, true)) return false;
    } else if (!dest.source || std::find(list, list + visible, dest.source) == list + visible) {
        const auto end = list + visible;
        const auto candidate = std::find_if(list + 1, end, [&](auto item) {
            return item && item != current && buildStation(item, dest, false);
        });
        if (candidate == end) return false;
    }
    set(reinterpret_cast<std::uintptr_t>(dest.asset.data()) + 12, lastOrder + 1);
    return true;
}

}

WheelResult VehiclePlayback::follow(std::uintptr_t manager, WheelResult status, NativeTarget& target,
                                    const VehicleSnapshot& snapshot, ULONGLONG now) {
    const auto vehicle = snapshot.state;
    constexpr ULONGLONG EXIT_GRACE_MS = 1500;
    // 脚本每 100 ms 轮询，预留调度抖动。仅车载音源允许在两次轮询间跨越上下车。
    constexpr ULONGLONG VEHICLE_HANDOFF_MS = 300;
    // 双主角切换时 CURRENT 或玩家 voice 可能消失。用车载电台重新定位，但绝不接管其他台。
    const auto ours = reinterpret_cast<std::uintptr_t>(nativeStation.data.data());
    const bool sameCar = previous.manager == manager && previous.station == ours &&
        lastVehicle.vehicle == snapshot.vehicle && lastVehicle.index == snapshot.index;
    const bool inCar = vehicle == VehicleRadio::On && (snapshot.vehicle[0] || snapshot.vehicle[1]);
    if (inCar && nativeStation.manager == manager &&
        (status == WheelResult::Available || status == WheelResult::Selected)) {
        const auto count = read<unsigned>(manager + TOTAL);
        std::uintptr_t current{}, indexed{};
        const bool confirmed = snapshot.stationHash == STATION_ID ||
            (!snapshot.stationHash && sameCar && snapshot.index < count && snapshot.index < MAX_STATIONS &&
             readBytes(manager + LIST + snapshot.index * sizeof(indexed), &indexed, sizeof(indexed)) && indexed == ours);
        if (confirmed && count && count < MAX_STATIONS &&
            readBytes(manager + CURRENT, &current, sizeof(current)) && (!current || current == ours)) {
            NativeTarget candidate{};
            const auto result = playingStatus(manager, ours, count, &candidate, true);
            if (result == WheelResult::Playing) {
                candidate.exterior = !current;
                candidate.vehicleOnly = true;
                target = candidate;
                status = WheelResult::Playing;
            } else if (result == WheelResult::Shared || result == WheelResult::Incompatible) {
                *this = {};
                return result;
            }
        }
    }
    if (status == WheelResult::Playing && target.station && vehicle == VehicleRadio::On) {
        lastVehicle = snapshot;
        target.vehicleUntil = now + VEHICLE_HANDOFF_MS;
        previous = target;
        lastInCar = now;
        outside = false;
        return status;
    }
    // 车门动画期间，玩家电台和载具引用可能先后清空。主动关台或换台立即解除跟踪。
    const auto saved = *this;
    *this = {};
    if (!saved.previous.station || saved.previous.manager != manager ||
        vehicle == VehicleRadio::Unknown || vehicle == VehicleRadio::Off ||
        (inCar && (!sameCar || (snapshot.stationHash && snapshot.stationHash != STATION_ID))) ||
        (saved.outside && vehicle != VehicleRadio::OnFoot) ||
        (!saved.outside && now - saved.lastInCar > EXIT_GRACE_MS)) return status;
    // 游戏也可能先释放玩家 voice，再清空当前电台。等待期间不向失效声道写入。
    if ((status == WheelResult::Selected && !saved.outside) ||
        (status == WheelResult::Playing && target.station == saved.previous.station)) {
        if (target.station) target.vehicleUntil = saved.previous.vehicleUntil;
        *this = saved;
        return status;
    }
    std::uintptr_t current{};
    if (status != WheelResult::Available || !readBytes(manager + CURRENT, &current, sizeof(current)) ||
        current || nativeStation.manager != manager) return status;
    const auto count = read<unsigned>(manager + TOTAL);
    if (!count || count >= MAX_STATIONS) return status;
    NativeTarget candidate{};
    // 玩家 voice 可以在下车时释放，车外混音仍须匹配同一电台、资源、独占编号及实时波形。
    const auto result = playingStatus(manager, saved.previous.station, count, &candidate, true);
    if (result != WheelResult::Playing || candidate.sound != saved.previous.sound ||
        candidate.asset != saved.previous.asset) return result == WheelResult::Shared ? result : status;
    *this = saved;
    outside = vehicle == VehicleRadio::OnFoot;
    candidate.vehicleUntil = now + VEHICLE_HANDOFF_MS;
    target = candidate;
    return WheelResult::Exterior;
}

WheelResult syncWheel(std::uintptr_t manager, bool enabled, NativeTarget* route) {
    if (route) *route = {};
    if (!manager) return WheelResult::Waiting;
    auto& dest = route ? nativeStation : station;
    auto& previous = route ? station : nativeStation;
    const auto ours = reinterpret_cast<std::uintptr_t>(dest.data.data());
    const auto old = reinterpret_cast<std::uintptr_t>(previous.data.data());
    auto total = read<unsigned>(manager + TOTAL);
    auto visible = read<unsigned>(manager + VISIBLE);
    if (!total || !visible) return WheelResult::Waiting;
    if (total < 100 || total >= MAX_STATIONS || visible < 10 || visible > 39 || visible >= total ||
        !writable(manager, CURRENT + 8)) return WheelResult::Incompatible;
    std::uintptr_t current{};
    if (!readBytes(manager + CURRENT, &current, sizeof(current))) return WheelResult::Waiting;
    auto* list = reinterpret_cast<std::uintptr_t*>(manager + LIST);
    auto* end = list + visible;
    const auto present = std::find_if(list, end, [=](auto slot) { return slot == old || slot == ours; });
    if (present != end) {
        if (*present == ours && enabled) {
            if (current == ours) return playingStatus(manager, ours, total, route);
            return WheelResult::Available;
        }
        // 游戏仍持有当前台时不能将其从表中移除，也不能启动另一条播放路径。
        if (current == *present) return WheelResult::SwitchAway;
        if (!syncRows(manager, false)) return WheelResult::Incompatible;
        std::move(present + 1, list + total, present);
        list[--total] = 0;
        --end;
        set(manager + TOTAL, total);
        set(manager + VISIBLE, --visible);
        set(manager + DIRTY, BYTE{1});
    }
    if (!enabled) return WheelResult::Disabled;
    if (visible == 39 || total + 1 >= MAX_STATIONS || current == ours ||
        std::find(end, list + total, ours) != list + total) return WheelResult::Incompatible;
    if (dest.manager != manager) dest.source = 0;
    if (!prepareStation(dest, list, visible, total, current, route != nullptr)) return WheelResult::Waiting;
    dest.manager = manager;
    if (!syncRows(manager, true)) return WheelResult::Incompatible;
    std::move_backward(end, list + total, list + total + 1);
    *end = ours;
    set(manager + TOTAL, total + 1);
    set(manager + VISIBLE, visible + 1);
    set(manager + DIRTY, BYTE{1});
    return WheelResult::Available;
}

bool nativeSelfStation(NativeTarget& out) {
    const auto manager = nativeStation.manager;
    if (!manager) return false;
    const auto total = read<unsigned>(manager + TOTAL);
    if (!total || total > MAX_STATIONS) return false;
    const auto ours = reinterpret_cast<std::uintptr_t>(nativeStation.data.data());
    bool present = false;
    for (unsigned i = 0; i < total; ++i) {
        std::uintptr_t item{};
        if (!readBytes(manager + LIST + i * sizeof(item), &item, sizeof(item))) return false;
        if (item == ours) {
            present = true;
            break;
        }
    }
    if (!present) return false;
    const auto asset = read<std::uintptr_t>(ours + RESOURCE);
    const auto sound = read<WORD>(ours + 8);
    if (!asset || asset != reinterpret_cast<std::uintptr_t>(nativeStation.asset.data()) ||
        sound == 0xffff || sound > 0xcc) return false;
    out = {manager, ours, asset, sound, UINT32_MAX, false};
    out.unattended = true;
    return true;
}

}
