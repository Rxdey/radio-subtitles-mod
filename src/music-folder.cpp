#include "settings-hud.h"
#include "language.h"
#include "hotkeys.h"

#include <shobjidl.h>
#include <wrl/client.h>
#include <stdexcept>

namespace radio_subtitles::local {

void applySettings(const Settings& settings, bool fromFile) {
    if (!fromFile) saveMenuChanges(state.dir, currentSettings(), settings);
    const std::lock_guard lock(state.mutex);
    if (state.settings.folder != settings.folder) {
        state.status = state.toast = radio_ui::pick(L"音乐目录已更改，请手动扫描建立索引", L"Folder changed. Scan to build the index.");
    }
    if (state.settings.nativeAudio != settings.nativeAudio || state.settings.online != settings.online ||
        state.settings.stationId != settings.stationId) {
        // 等待下一次轮盘确认，禁止在旧电台上启动另一条音频路径。
        state.playing = false;
        state.playback = {};
    }
    state.settings = settings;
    radio_ui::english=settings.english;
}

namespace {

fs::path browse() {
    Microsoft::WRL::ComPtr<IFileOpenDialog> picker;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&picker))) ||
        FAILED(picker->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR))) {
        throw std::runtime_error("Unable to open folder picker");
    }
    picker->SetTitle(radio_ui::pick(L"选择自电台音乐目录", L"Select your music folder"));
    const auto hr = picker->Show(GetForegroundWindow());
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return {};
    Microsoft::WRL::ComPtr<IShellItem> item;
    PWSTR selected = nullptr;
    if (FAILED(hr) || FAILED(picker->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &selected))) {
        throw std::runtime_error("Unable to read music folder");
    }
    const std::unique_ptr<WCHAR, decltype(&CoTaskMemFree)> path(selected, CoTaskMemFree);
    return fs::path(path.get());
}

DWORD WINAPI folderThread(void* module) {
    // 文件选择器需要独立的 STA 线程，不能阻塞游戏脚本或修改音频线程的 COM 模式。
    const auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    try {
        if (FAILED(com)) throw std::runtime_error("Folder picker COM initialization failed");
        const auto path = browse();
        if (!path.empty()) {
            auto settings = currentSettings();
            settings.folder = path;
            applySettings(settings);
        }
    } catch (const std::exception& error) {
        logError(error.what());
        const std::lock_guard lock(state.mutex);
        state.toast = radio_ui::pick(L"音乐目录选择失败，请查看日志", L"Folder selection failed. Check the log.");
    }
    if (SUCCEEDED(com)) CoUninitialize();
    state.panelRunning = false;
    FreeLibraryAndExitThread(static_cast<HMODULE>(module), 0);
}

}

void chooseMusicFolder() {
    if (state.panelRunning.exchange(true)) return;
    if (!startWorker(folderThread)) {
        state.panelRunning = false;
        throw std::runtime_error("Cannot start folder picker");
    }
}

}
