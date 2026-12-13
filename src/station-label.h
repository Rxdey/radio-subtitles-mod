#pragma once

#include <cstdint>

namespace radio_subtitles {

inline const char* stationName(std::uint32_t stationHash) {
    struct Label {
        std::uint32_t hash;
        const char* text;
    };

    // 游戏简中文本表 data.rpf@2f2c010，键为电台的运行时哈希。
    static constexpr Label STATION_LABELS[] = {
        {0x0D1D1DEF, "雷奥奈达爵士电台"},
        {0x1E46DD6F, "热浪电台"},
        {0x2D31AB60, "皆您电台"},
        {0x48548C26, "媒体播放器"},
        {0x52D5C2C4, "交响乐FM"},
        {0x5869FB39, "步室106.6"},
        {0x6C585BEC, "情感98.3"},
        {0x89290E4E, "闪电FM"},
        {0x8AA15692, "洞若观火"},
        {0x914C61B6, "藏金窟电台"},
        {0xA7E557A1, "VCRR"},
        {0xA9A65866, "高傲FM"},
        {0xACBC6409, "全球FM"},
        {0xBD3EE99F, "葛洛丽亚纳蓝调电台"},
        {0xBD4F1E73, "大宝贝FM"},
        {0xC93A6878, "V摇滚"},
        {0xCBC02B72, "脏南经典"},
        {0xCBCA9AA8, "卸妆"},
        {0xCBECB4F9, "大围栏FM"},
        {0xE3D4F136, "Circoloco Records电台"},
        {0xEF31C3E4, "万花筒FM"},
        {0xF2082835, "乡村民谣电台"},
        {0xF3992334, "非洲乐行FM"},
        {0xF7AA5DA0, "罪恶城FM"},
        {0xFD094486, "嗨土泥地俱乐部电台"},
    };
    for (const auto& label : STATION_LABELS) {
        if (label.hash == stationHash) {
            return label.text;
        }
    }
    return "";
}

}
