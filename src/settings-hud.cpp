#include "settings-hud.h"
#include "language.h"
#include "hotkeys.h"
#include "vicehook-api.h"

#include <algorithm>

namespace radio_subtitles::local {
namespace {

constexpr unsigned WHITE = 0xF9FBFFFF;
constexpr unsigned MUTED = 0xADB9CCFF;
constexpr unsigned ACCENT = 0x71EAD9FF;
constexpr unsigned INK = 0x0A1822FF;
constexpr float LEFT = 0.035f;
constexpr float TOP = 0.115f;
constexpr float ROW = 0.040f;

// 以窗口高度为基准，兼容超宽屏和窄窗口。
struct Canvas {
    float unit;
    float width;
    float font;

    void rect(float y, float h, unsigned color, float scale = 1) const {
        drawRect(LEFT, y, width * scale, h, color);
    }

    void text(const std::wstring& value, float y, float size, unsigned color, bool right = false) const {
        const auto x = LEFT + (right ? width - unit * .018f : unit * .018f);
        drawText(utf8(value).c_str(), x, y, font * size, color, right ? 2 : 0);
    }
};

std::wstring clip(std::wstring text, std::size_t maxLength) {
    if (text.size() <= maxLength) return text;
    auto begin = text.size() - maxLength + 1;
    if (IS_LOW_SURROGATE(text[begin])) ++begin;
    return L"…" + text.substr(begin);
}

}

std::wstring shortcutName(WORD key) {
    std::string name = hotkeyText(key);
    const DWORD vk = LOBYTE(key);
    if (vk >= VK_LEFT && vk <= VK_DOWN) return wide(name.substr(0, name.rfind('+') + 1)) + L"←↑→↓"[vk - VK_LEFT];
    return wide(name);
}

void drawSettings(HWND game, const std::wstring& title, const std::vector<MenuRow>& rows,
    std::size_t selected, const std::wstring& status, const std::wstring& hint, float progress) {
    RECT rect{};
    const bool valid = GetClientRect(game, &rect) && rect.right > 0 && rect.bottom > 0;
    const float ratio = valid ? float(rect.bottom) / float(rect.right) : 9.f / 16.f;
    const float unit = (std::min)(ratio, 1.65f);
    const Canvas c{unit, unit * .535f, .020f * unit / ratio};
    c.rect(TOP, .09f, 0x0B1B29F5);
    c.rect(TOP, .003f, ACCENT);
    c.text(radio_ui::pick(L"R A D I O    /    电台与字幕", L"R A D I O    /    SUBTITLES"), TOP + .012f, .72f, ACCENT);
    c.text(title, TOP + .037f, 1.38f, WHITE);
    c.text(std::to_wstring(selected + 1) + L"  /  " + std::to_wstring(rows.size()), TOP + .049f, .78f, MUTED, true);
    float y = TOP + .093f;
    // 较长的频道列表随选择滚动，保留底部说明区。
    constexpr std::size_t PAGE_ROWS=15;
    const auto first=selected>=PAGE_ROWS ? selected-PAGE_ROWS+1 : 0;
    for (std::size_t i = first; i < (std::min)(rows.size(),first+PAGE_ROWS); ++i, y += ROW) {
        const auto& item = rows[i];
        const bool focus = i == selected;
        c.rect(y, ROW, focus ? ACCENT : 0x101A27EB);
        const unsigned color = focus ? INK : item.disabled ? 0x788394FF : WHITE;
        c.text(item.title, y + .0075f, 1, !focus && item.currentStation ? ACCENT : color);
        const bool ascii = std::all_of(item.value.begin(), item.value.end(), [](wchar_t ch) { return ch < 128; });
        c.text(clip(item.value, ascii ? 21 : 14), y + .009f, .89f, focus || item.disabled ? color : item.customVolume ? WHITE : MUTED, true);
    }
    c.rect(y, .104f, 0x091520F5);
    if (progress >= 0) c.rect(y, .003f, ACCENT, std::clamp(progress, 0.f, 1.f));
    // 单独保留选中项说明，扫描进度和临时提示只更新状态行。
    c.text(rows.at(selected).description, y + .010f, radio_ui::english ? .69f : .82f, WHITE);
    c.text(clip(status, radio_ui::english ? 46 : 29), y + .041f, .78f, ACCENT);
    c.text(hint, y + .071f, .75f, MUTED);
}

}
