#pragma once

#include "police-radio-events.h"
#include <filesystem>

namespace radio_subtitles {
bool loadPoliceReplies(const std::filesystem::path& path);
const char* policeReplyFor(const PoliceRadioEvent& event);
}
