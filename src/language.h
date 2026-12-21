#pragma once
#include <atomic>

// 菜单与播放线程共享语言选择，音频回调无需读取配置文件。
namespace radio_ui {
inline std::atomic<bool> english{false};
template<typename T>
inline const T* pick(const T* chinese,const T* original) noexcept {
    return english.load(std::memory_order_relaxed) ? original : chinese;
}
}
