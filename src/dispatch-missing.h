#pragma once
#include "dispatch-localization.h"
#include <filesystem>

namespace radio_subtitles {
void openMissingDispatchLog(const std::filesystem::path& file);
void recordMissingDispatch(std::string_view english, const DispatchText& translated);
bool needsDispatchTranslation(std::string_view english, const DispatchText& translated);
}
