#include "subtitle-window.h"
#include "vicehook-api.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace radio_subtitles {
namespace {

using Microsoft::WRL::ComPtr;

constexpr ULONGLONG FRAME_LIFETIME_MS = 180;
constexpr ULONGLONG WORKER_IDLE_MS = 550;
constexpr ULONGLONG BACKGROUND_FRAME_MS = 2200;
constexpr DWORD WINDOW_POLL_MS = 16;

struct Frame {
    HWND gameWindow = nullptr;
    std::vector<SubtitleDraw> draws;
    ULONGLONG submittedAt = 0;
    std::uint64_t revision = 0;
};

std::mutex frameMutex;
Frame sharedFrame;
bool workerRunning = false;
bool workerAvailable = true;

struct Viewport {
    LONG x, y, width, height;
    LONG leftInset, topInset, drawWidth, drawHeight;
    bool operator==(const Viewport&) const = default;
};

bool readViewport(HWND gameWindow, Viewport& viewport) {
    RECT bounds{};
    POINT origin{};
    if (!gameWindow || IsIconic(gameWindow) ||
        !IsWindowVisible(gameWindow) || !GetClientRect(gameWindow, &bounds) ||
        !ClientToScreen(gameWindow, &origin) || bounds.right < 160 || bounds.bottom < 120) {
        return false;
    }

    // 只分配字幕所占的屏幕区域，坐标计算仍以完整游戏客户区为基准。
    const LONG left = bounds.right / 2;
    const LONG top = bounds.bottom * 32 / 100;
    const LONG bottom = bounds.bottom * 70 / 100;
    viewport = {origin.x, origin.y, bounds.right, bounds.bottom, left, top,
                bounds.right - left, bottom - top};
    return true;
}

std::wstring toWide(const std::string& text) {
    const int bytes = static_cast<int>(text.size());
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), bytes, nullptr, 0);
    if (count <= 0) {
        logLine("[RadioSubtitles] Could not decode a draw command as UTF-8.");
        return {};
    }
    std::wstring result(static_cast<std::size_t>(count), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), bytes, result.data(), count) != count) {
        logLine("[RadioSubtitles] Could not convert a draw command to UTF-16.");
        return {};
    }
    return result;
}

class SubtitleSurface {
public:
    SubtitleSurface() {
        dc_ = CreateCompatibleDC(nullptr);
        if (!dc_) {
            throw std::runtime_error("Could not create the subtitle drawing context.");
        }
    }

    ~SubtitleSurface() {
        accentBrush_.Reset();
        brush_.Reset();
        target_.Reset();
        if (bitmap_) {
            SelectObject(dc_, originalBitmap_);
            DeleteObject(bitmap_);
        }
        DeleteDC(dc_);
        if (window_ && IsWindow(window_)) {
            DestroyWindow(window_);
        }
    }

    SubtitleSurface(const SubtitleSurface&) = delete;
    SubtitleSurface& operator=(const SubtitleSurface&) = delete;

    bool initialize() {
        return SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.GetAddressOf())) &&
            SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown**>(write_.GetAddressOf())));
    }

    void hide() const {
        if (visible()) {
            ShowWindow(window_, SW_HIDE);
        }
    }

    bool visible() const {
        return window_ && IsWindowVisible(window_);
    }

    bool paint(HWND owner, const Viewport& viewport, const std::vector<SubtitleDraw>& draws) {
        if (!ensureWindow(owner) || !ensureBitmap(viewport.drawWidth, viewport.drawHeight) ||
            !ensureTarget()) {
            return false;
        }

        const RECT bitmapBounds{0, 0, viewport.drawWidth, viewport.drawHeight};
        if (FAILED(target_->BindDC(dc_, &bitmapBounds))) {
            return false;
        }

        target_->BeginDraw();
        target_->Clear(D2D1::ColorF(0, 0, 0, 0));
        for (const auto& item : draws) {
            if (item.backgroundHeight > 0.0f) {
                paintBackground(item, viewport);
            }
            paintText(item, viewport);
        }
        if (FAILED(target_->EndDraw())) {
            accentBrush_.Reset();
            brush_.Reset();
            target_.Reset();
            return false;
        }

        POINT dest{viewport.x + viewport.leftInset, viewport.y + viewport.topInset};
        POINT sourceOrigin{};
        SIZE size{viewport.drawWidth, viewport.drawHeight};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        if (!UpdateLayeredWindow(window_, nullptr, &dest, &size, dc_, &sourceOrigin, 0, &blend, ULW_ALPHA)) {
            return false;
        }
        if (!visible()) {
            // 让字幕仅排在所属游戏窗口之前，切换到其他应用时不抢前台或遮住其他程序。
            HWND above = GetWindow(owner, GW_HWNDPREV);
            if (above == window_) above = GetWindow(above, GW_HWNDPREV);
            if (!above || (GetWindowLongPtrW(above, GWL_EXSTYLE) & WS_EX_TOPMOST))
                above = HWND_TOP;
            if (!SetWindowPos(window_, above, 0, 0, 0, 0,
                    SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOOWNERZORDER)) return false;
        }
        return true;
    }

private:
    bool ensureWindow(HWND owner) {
        if (owner_ == owner && window_ && IsWindow(window_)) {
            return true;
        }
        if (window_ && IsWindow(window_)) {
            DestroyWindow(window_);
        }
        owner_ = owner;
        const DWORD style = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW;
        window_ = CreateWindowExW(style, L"Static", L"RadioSubtitlesOverlay", WS_POPUP,
                                  0, 0, 1, 1, owner, nullptr, nullptr, nullptr);
        return window_ != nullptr;
    }

    bool ensureBitmap(LONG width, LONG height) {
        if (bitmap_ && width_ == width && height_ == height) {
            return true;
        }

        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* pixels = nullptr;
        const auto replacement = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        if (!replacement) {
            return false;
        }
        const auto previous = SelectObject(dc_, replacement);
        if (!previous || previous == HGDI_ERROR) {
            DeleteObject(replacement);
            return false;
        }
        if (bitmap_) {
            DeleteObject(bitmap_);
        } else {
            originalBitmap_ = previous;
        }
        bitmap_ = replacement;
        width_ = width;
        height_ = height;
        return true;
    }

    bool ensureTarget() {
        if (!target_) {
            const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
            if (FAILED(factory_->CreateDCRenderTarget(&properties, target_.GetAddressOf()))) {
                return false;
            }
            target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        }
        return brush_ || SUCCEEDED(target_->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0), brush_.GetAddressOf()));
    }

    void paintBackground(const SubtitleDraw& item, const Viewport& viewport) {
        const float width = static_cast<float>(viewport.width);
        const float height = static_cast<float>(viewport.height);
        const float leftInset = static_cast<float>(viewport.leftInset);
        const float topInset = static_cast<float>(viewport.topInset);
        const auto rect = D2D1::RectF(item.backgroundLeft * width - leftInset, item.top * height - topInset,
            item.right * width - leftInset, (item.top + item.backgroundHeight) * height - topInset);
        brush_->SetColor(D2D1::ColorF(static_cast<UINT32>(item.backgroundColor >> 8),
                                     static_cast<float>(item.backgroundColor & 255) / 255.0f));
        const float radius = item.backgroundHeight * height * 0.18f;
        target_->FillRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), brush_.Get());
    }

    void highlightVariables(const SubtitleDraw& item, IDWriteTextLayout* layout) {
        if (!item.variableColor) return;
        if (!accentBrush_ && FAILED(target_->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0),
                accentBrush_.GetAddressOf()))) {
            logLine("[RadioSubtitles] Could not create the dispatch highlight brush.");
            return;
        }
        accentBrush_->SetColor(D2D1::ColorF(static_cast<UINT32>(item.variableColor >> 8),
            static_cast<float>(item.variableColor & 255) / 255.0f));
        for (const auto& range : item.variables) {
            if (!range.length || range.offset > item.text.size() || range.length > item.text.size() - range.offset) {
                continue;
            }

            // 译文标记按 UTF-8 字节记录，DirectWrite 使用 UTF-16 字符位置。
            const auto start = range.offset == 0 ? 0 : MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                item.text.data(), static_cast<int>(range.offset), nullptr, 0);
            const auto length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                item.text.data() + range.offset, static_cast<int>(range.length), nullptr, 0);
            if (length <= 0 || (range.offset && start <= 0)) {
                continue;
            }
            const DWRITE_TEXT_RANGE effect{static_cast<UINT32>(start), static_cast<UINT32>(length)};
            if (FAILED(layout->SetDrawingEffect(accentBrush_.Get(), effect))) {
                logLine("[RadioSubtitles] Could not color a dispatch variable.");
            }
        }
    }

    void paintPolice(const SubtitleDraw& item, const std::wstring& text,
                     IDWriteTextFormat* format, const D2D1_RECT_F& bounds) {
        format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        ComPtr<IDWriteTextLayout> layout;
        if (FAILED(write_->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), format,
                bounds.right - bounds.left, bounds.bottom - bounds.top, layout.GetAddressOf()))) {
            logLine("[RadioSubtitles] Could not lay out police subtitle.");
            target_->DrawText(text.data(), static_cast<UINT32>(text.size()), format, bounds, brush_.Get());
            return;
        }
        // 中英文字体回退时基线不同，按实际墨迹边界校正水平和垂直中心。
        DWRITE_OVERHANG_METRICS ink{};
        if (FAILED(layout->GetOverhangMetrics(&ink)))
            logLine("[RadioSubtitles] Using paragraph center for police subtitle.");
        const auto origin = D2D1::Point2F(bounds.left + (ink.left - ink.right) * .5f,
                                         bounds.top + (ink.top - ink.bottom) * .5f);
        const auto color = brush_->GetColor();
        brush_->SetColor(D2D1::ColorF(0u, color.a * .75f));
        const float shadow = (bounds.bottom - bounds.top) * .06f;
        target_->DrawTextLayout(D2D1::Point2F(origin.x + shadow, origin.y + shadow), layout.Get(), brush_.Get());
        brush_->SetColor(color);
        highlightVariables(item, layout.Get());
        target_->DrawTextLayout(origin, layout.Get(), brush_.Get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    }

    void paintText(const SubtitleDraw& item, const Viewport& viewport) {
        const auto text = toWide(item.text);
        if (text.empty()) {
            return;
        }
        const float size = std::max(6.0f, item.size * static_cast<float>(viewport.height));
        ComPtr<IDWriteTextFormat> format;
        if (FAILED(write_->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN", format.GetAddressOf()))) {
            logLine("[RadioSubtitles] Could not create a subtitle text format.");
            return;
        }
        format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        brush_->SetColor(D2D1::ColorF(static_cast<UINT32>(item.color >> 8),
                                     static_cast<float>(item.color & 255) / 255.0f));
        const float right = item.right * static_cast<float>(viewport.width) - static_cast<float>(viewport.leftInset);
        const float top = item.top * static_cast<float>(viewport.height) - static_cast<float>(viewport.topInset);
        if (item.backgroundHeight > 0.f) {
            const float left = item.backgroundLeft * viewport.width - viewport.leftInset;
            paintPolice(item, text, format.Get(), D2D1::RectF(left, top, right, top + item.backgroundHeight * viewport.height));
            return;
        }
        const auto bounds = D2D1::RectF(0.0f, top, right, top + size * 2.0f);
        if (item.clipRight > item.clipLeft) {
            const auto width = static_cast<float>(viewport.width);
            target_->PushAxisAlignedClip(D2D1::RectF(item.clipLeft * width - viewport.leftInset, top,
                item.clipRight * width - viewport.leftInset, bounds.bottom), D2D1_ANTIALIAS_MODE_ALIASED);
        }
        target_->DrawText(text.data(), static_cast<UINT32>(text.size()), format.Get(), bounds, brush_.Get(),
                          D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        if (item.clipRight > item.clipLeft) target_->PopAxisAlignedClip();
    }

    HWND window_ = nullptr;
    HWND owner_ = nullptr;
    HDC dc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ originalBitmap_ = nullptr;
    LONG width_ = 0;
    LONG height_ = 0;
    ComPtr<ID2D1Factory> factory_;
    ComPtr<IDWriteFactory> write_;
    ComPtr<ID2D1DCRenderTarget> target_;
    ComPtr<ID2D1SolidColorBrush> brush_;
    ComPtr<ID2D1SolidColorBrush> accentBrush_;
};

void runWindow() {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    SubtitleSurface surface;
    if (!surface.initialize()) {
        throw std::runtime_error("Could not initialize subtitle window drawing.");
    }

    Frame current;
    Viewport lastViewport{};
    std::uint64_t paintedRevision = 0;
    bool paintErrorLogged = false;
    while (true) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }

        bool fresh = false;
        {
            const std::lock_guard lock(frameMutex);
            const auto age = GetTickCount64() - sharedFrame.submittedAt;
            const bool background = sharedFrame.gameWindow && sharedFrame.gameWindow != GetForegroundWindow();
            if (age >= (background ? BACKGROUND_FRAME_MS : WORKER_IDLE_MS)) {
                workerRunning = false;
                return;
            }
            fresh = background || age < FRAME_LIFETIME_MS;
            if (sharedFrame.revision != current.revision) {
                current = sharedFrame;
            }
        }

        Viewport viewport{};
        if (!fresh || current.draws.empty() || !readViewport(current.gameWindow, viewport)) {
            surface.hide();
        } else if (!surface.visible() || viewport != lastViewport || current.revision != paintedRevision) {
            if (surface.paint(current.gameWindow, viewport, current.draws)) {
                lastViewport = viewport;
                paintedRevision = current.revision;
                paintErrorLogged = false;
            } else {
                surface.hide();
                if (!paintErrorLogged) {
                    logLine("[RadioSubtitles] Could not paint the subtitle window.");
                    paintErrorLogged = true;
                }
            }
        }
        Sleep(WINDOW_POLL_MS);
    }
}

DWORD WINAPI windowThread(void* module) {
    try {
        runWindow();
    } catch (const std::exception& error) {
        char message[192]{};
        std::snprintf(message, sizeof(message), "[RadioSubtitles] %s", error.what());
        logLine(message);
        const std::lock_guard lock(frameMutex);
        workerRunning = false;
        workerAvailable = false;
    }
    // 热重载时旧脚本停止送帧，线程自行退出后再释放模块引用。
    FreeLibraryAndExitThread(static_cast<HMODULE>(module), 0);
}

}

void submitSubtitleFrame(HWND gameWindow, std::vector<SubtitleDraw> draws, ULONGLONG now) {
    if (draws.empty()) {
        hideSubtitleWindow();
        return;
    }
    const std::lock_guard lock(frameMutex);
    if (!workerAvailable) {
        return;
    }

    sharedFrame.submittedAt = now;
    if (sharedFrame.gameWindow != gameWindow || sharedFrame.draws != draws) {
        sharedFrame.gameWindow = gameWindow;
        sharedFrame.draws = std::move(draws);
        ++sharedFrame.revision;
    }
    if (workerRunning) {
        return;
    }

    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCWSTR>(&frameMutex), &module)) {
        workerAvailable = false;
        logLine("[RadioSubtitles] Could not retain the subtitle window module.");
        return;
    }
    const auto thread = CreateThread(nullptr, 0, windowThread, module, 0, nullptr);
    if (!thread) {
        FreeLibrary(module);
        workerAvailable = false;
        logLine("[RadioSubtitles] Could not start the subtitle window.");
        return;
    }
    workerRunning = true;
    CloseHandle(thread);
}

void hideSubtitleWindow() {
    const std::lock_guard lock(frameMutex);
    if (sharedFrame.gameWindow) {
        sharedFrame.gameWindow = nullptr;
        sharedFrame.draws.clear();
        ++sharedFrame.revision;
    }
}

}
