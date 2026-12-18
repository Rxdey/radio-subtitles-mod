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

enum class VehicleRadio { Unknown, OnFoot, Off, On };
struct VehicleSnapshot {
    VehicleRadio state = VehicleRadio::Unknown;
    std::array<std::uint64_t, 2> vehicle{};
    std::uint32_t index = 0xff;
    std::uint32_t stationHash{};
};
VehicleSnapshot vehicleRadioState();
bool canReadRadio();
bool isLocalPlayerWanted();
bool playbackPaused(std::uintptr_t gameBase, const char* viewReason);
const char* subtitleBlockReason(std::uintptr_t gameBase);
RadioSnapshot readRadioSnapshot();
std::optional<float> readTrackSeconds(const RadioSnapshot& snapshot);

}
