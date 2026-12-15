#pragma once

#include "dispatch-localization.h"

#include <optional>
#include <string_view>

namespace radio_subtitles {

using DispatchSlotTranslator = std::string (*)(std::string_view, std::string_view);
std::optional<DispatchText> matchDispatchGrammar(std::string_view input, DispatchSlotTranslator translate);

}
