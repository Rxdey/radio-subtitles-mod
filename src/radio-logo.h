#pragma once
#include "self-radio.h"

namespace radio_subtitles::local {

constexpr std::uint64_t VAULT_ART = 0x718dc4e912037335;
constexpr unsigned LOGO_WIDTH = 256;
using LogoPixels = std::array<BYTE, LOGO_WIDTH * LOGO_WIDTH * 4>;

void readLogo(const fs::path& file, LogoPixels& pixels);
enum class LogoRow { Check, Attach, Refresh, Restore };
bool useLogoSlot(std::uintptr_t manager, LogoRow action);
void observeWheelScene(ULONGLONG now, bool loading, bool gameplay);
void observeLogoScene(ULONGLONG now, bool loading, bool gameplay);
void updateRadioLogo(std::uintptr_t game, std::uintptr_t manager, const fs::path& path);

}
