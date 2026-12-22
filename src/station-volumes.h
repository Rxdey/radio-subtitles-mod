#pragma once
#include "self-radio.h"
#include <map>

namespace radio_subtitles::local::net {
using StationVolumes = std::map<std::string,int>;
inline constexpr int FOLLOW_GLOBAL = -1;

inline int stationVolume(const StationVolumes& levels,const std::string& id,int fallback) {
    const auto it=levels.find(id);
    return it==levels.end() ? fallback : it->second;
}

StationVolumes readVolumes(const fs::path& folder);
StationVolumes saveVolume(const fs::path& folder,const std::string& id,int level);
}
