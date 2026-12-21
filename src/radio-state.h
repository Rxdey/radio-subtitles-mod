#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace radio_subtitles {

inline constexpr char LOADING_VIEW[] = "loading or screen transition";

struct RadioSnapshot {
    std::uint32_t stationHash = 0;
    std::uint32_t trackHash = 0;
    bool retuning = false;
    bool hasSubtitleTrack = false;
    std::optional<float> seconds;
};

bool radioWheelOpen(std::uintptr_t gameBase);

enum class VehicleRadio { Unknown, OnFoot, Off, On };
struct VehicleSnapshot {
    VehicleRadio state = VehicleRadio::Unknown;
    std::array<std::uint64_t, 2> vehicle{};
    std::uint32_t index = 0xff;
    std::uint32_t stationHash{};
};
// 车载电台关台或换台后，轮盘可能仍保留自电台音源。只修正字幕，不中断音频交接。
inline bool allowLocalCaptions(const VehicleSnapshot& car, std::uint32_t localStation) {
    if (car.state == VehicleRadio::Off) return false;
    return car.state != VehicleRadio::On || !car.stationHash || car.stationHash == localStation;
}

VehicleSnapshot vehicleRadioState();
bool canReadRadio();
bool isLocalPlayerWanted();
bool playbackPaused(std::uintptr_t gameBase, const char* viewReason);
const char* subtitleBlockReason(std::uintptr_t gameBase);
RadioSnapshot readRadioSnapshot();
std::optional<float> readTrackSeconds(const RadioSnapshot& snapshot);

}
