#pragma once

#include <Windows.h>

#include <array>
#include <cstdint>

namespace radio_subtitles {

inline constexpr std::size_t POLICE_SAMPLE_PACKET_COUNT = 3;

struct PoliceVoiceSample {
    ULONGLONG firstPacketAt = 0;
    ULONGLONG sampledAt = 0;
    const void* connection = nullptr;
    std::uint64_t context = 0;
    std::uint32_t decoder = 0;
    std::uint32_t packetSequence = 0;
    unsigned referenceMask = 0;
    std::array<std::uint64_t, POLICE_SAMPLE_PACKET_COUNT> hashes{};
};

void recordPoliceVoiceSample(const PoliceVoiceSample& sample);
void reportPoliceWantedForCapture(ULONGLONG now, bool wanted);
void flushPoliceCapture(ULONGLONG now, bool manual);

}
