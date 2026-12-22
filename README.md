# GTA VI 自电台与无线电字幕

**简体中文** · [English](README.en.md)

**切换语言**　插件和 RadioManager 均支持简体中文与英文。游戏内按 **Ctrl+Alt+7 → 语言 / Language**，用左右键切换，立即生效并保存。默认简体中文。管理器在主列表左下角点击 **简体中文 / English** 即可切换。首次使用跟随插件语言，手动切换后独立保存。

用游戏原有的电台轮盘切换本地音乐和网络直播，在屏幕右侧查看歌词、电台节目对白和警用无线电字幕。原版电台和警用字幕在本地匹配，无需麦克风或在线语音识别。

[下载最新版](https://github.com/Rxdey/radio-subtitles-mod/releases/latest) · [安装与升级](#安装与升级) · [自电台设置](#自电台设置) · [网络广播指南](docs/network-radio.md) · [常见问题](#常见问题) · [开发文档](https://github.com/Rxdey/radio-subtitles-mod/blob/main/DEVELOPMENT.md)

## 功能介绍

- **自电台**　在车里或戴着耳机时，从电台轮盘选择自己的曲库。支持随机或顺序播放、同名 LRC 歌词、自定义电台名称和图标。
- **网络广播**　在同一个自电台入口收听直播。使用随附的 RadioManager 发现、试听、收藏和管理频道，支持 MP3、AAC 和 HLS。
- **原版电台与播客**　歌曲显示曲名、歌手和滚动歌词，保留当前句及前后各一句。中文模式在有双语歌词时同时显示两种语言。电台节目和播客只显示当前对白。
- **警用无线电**　在歌词上方显示调度中心、现场警员和空警的通报。其他警情单独显示，可独立关闭。

![游戏实景，屏幕右侧上方为警员与调度通报，下方为歌曲信息和歌词](docs/screenshots/ep_compressed.png)

<details>
<summary>查看英文界面与原文歌词</summary>

![英文模式下的 Ni Le Cabe，右侧显示歌名、歌手和三行西班牙语原词](docs/screenshots/ep_en.png)

英文模式保留歌曲的原始语言。图中的西班牙语歌词不会被翻译成英文。

</details>

### 警用无线电的显示方式

警用字幕默认开启，日常追捕中已基本可用，仍属实验功能。

| 通报                     | 显示方式                                                                                                 |
| ------------------------ | -------------------------------------------------------------------------------------------------------- |
| 调度中心、现场警员、空警 | 分别用蓝色、橙色、绿色标识，共保留最近三条，随后淡出                                                     |
| 背景调度                 | 非玩家案件的事件播报，游戏中听不见。在上方单独显示最新一条，使用小号白字和黑色底板，不占用追捕通报的位置 |

按 **Ctrl+Alt+7 → 字幕显示**，可单独关闭「警用无线电（实验）」或「背景调度」。黑色底板默认不透明度为 50%，调至 0% 仍保留白字。

**英文模式**下，调度显示原始英文，警员与空警优先显示匹配的录音原文，方括号表示事件摘要。原版歌曲、节目和播客只显示原文，非英语对白保留原语言，缺少原文的行跳过。切换语言不会改变自电台的本地歌词、曲名或直播元信息。

## 安装与升级

适用于 Windows x64，实测游戏版本为 Xbox Series 1.0.2.1。需要支持原生模组的启动器和 **ViceHook 0.10.1 或更高版本**。

**发布包只提供本模组及配套资源**，包含 RadioManager、字幕表和默认图标。启动器、ViceHook 和加载器需自行准备。已有符合要求的 ViceHook 可与其他模组共用。具体安装方式根据启动器说明进行。

- 插件依赖　[ViceHook 下载](https://github.com/0x000NULL/vicehook/releases) · [ViceHook 安装说明](https://github.com/0x000NULL/vicehook/blob/main/docs/INSTALL.md)

1. 完整退出游戏和 RadioManager，确认已安装 ViceHook 并启用原生模组加载。
2. 从 [Releases](https://github.com/Rxdey/radio-subtitles-mod/releases/latest) 下载 `radio-subtitles-v版本号.zip`，解压到**启动器根目录**，合并已有的 `mods` 文件夹。
3. 启动游戏。进入可操作画面后，看到插件版本和设置快捷键就表示加载成功。原版电台和警用字幕可直接使用，首次播放本地音乐需要扫描曲库，网络广播无需扫描。

**升级**时同样退出游戏再覆盖安装。压缩包不含个人配置、曲库索引或自定义图标，覆盖安装会保留收藏、分组和代理设置。新版优先读取 `mods/self-radio/` 中的字幕和索引，旧文件留在 `mods/` 里也可以。跨版本更新后请完整重启游戏，按 Insert 无法替换已驻留的模块。

<details>
<summary>核对安装目录</summary>

以下路径相对于启动器根目录。若已有 `mods` 文件夹，注意避免解压成 `mods/mods/`。

```text
mods/
├── radio-subtitles.asi
└── self-radio/
    ├── radio-subtitles.tsv
    ├── police-replies.tsv
    ├── radio-subtitles-licenses.txt
    ├── radio-subtitles-LICENSE.txt
    ├── radio-subtitles-README.md
    ├── radio-subtitles-README.en.md
    ├── radio-network.md
    ├── radio-network.en.md
    ├── default-logo.png
    └── RadioManager/
        ├── RadioManager.exe
        └── RadioPreview.dll
```

旧版 `-larp.zip` 整合包可能附带依赖。已有 ViceHook 时，只复制上面列出的模组文件。

</details>

## 常用操作

| 默认按键                | 操作                  |
| ----------------------- | --------------------- |
| Ctrl+Alt+7（主键盘）    | 打开或关闭设置        |
| ↑ ↓ / ← →               | 选择项目 / 调整选项   |
| Enter / Esc             | 确认 / 返回           |
| Ctrl+Alt+← / Ctrl+Alt+→ | 上一首 / 下一首，网络模式下切换频道 |

用键盘打开面板后，可用手柄十字键选择或调整，A 确认，B 返回上一级，在首页按 B 关闭。选中设置项时，面板底部会显示说明。设置自动保存。

在「字幕显示」中可分别开关原版歌词、电台节目、播客、自电台歌词和警用无线电。「全部字幕」只控制本模组的字幕。

![自电台英文设置面板，选中「语言 / Language」](docs/screenshots/menu_compressed.png)

## 自电台设置

### 网络广播

**首次使用先收藏一个频道。** 网络广播无需扫描曲库，游戏运行时也可以关闭管理器。

1. 在启动器目录打开 `mods/self-radio/RadioManager/RadioManager.exe`。
2. 进入「发现电台」，按名称、地区、分类或语言筛选，点播放键试听。点「收藏」后，频道会加入默认分组并自动启用。已有直播地址也可以点右上角「添加电台」。
3. 在游戏中按 **Ctrl+Alt+7**。如果游戏已经启动，先进入「网络广播 → 重新载入频道配置」。返回首页，启用自电台，将「音源」设为「网络广播」。
4. 打开电台轮盘，选择 **Self Radio** 或你自定义的电台名称。

![RadioManager 发现电台页面，左侧为收藏与分组，右侧可筛选、试听、检测连接和收藏频道](docs/screenshots/radio%20manager.png)

图中为英文界面的「发现电台」（Discover）。点击左下角的「简体中文 / English」即可切回中文。列表底部可以输入页码，按回车跳转。

**只有勾选的频道会出现在游戏里。** 在「全部收藏」里拖动频道左侧的六点手柄可调整切台顺序。游戏运行中改过频道、顺序或代理后，重新载入频道配置即可。

### 轮盘按键

打开轮盘并选中自电台时，可以用以下按键切换。关闭电台会断开直播，再次收听时接入当前节目。

| 操作 | 键盘 | 手柄（XInput） |
| --- | --- | --- |
| 上一频道或上一首 | 逗号 `,` | LT |
| 下一频道或下一首 | 句号 `.` | RT |
| 切换网络广播与本地音乐 | Page Down | X |

网络直播可显示电台提供的歌手和曲名，目前不支持同步网络歌词。分组管理、连接检测、代理设置和自定义直播地址详见 [网络广播与 RadioManager 使用指南](docs/network-radio.md)。安装包内可打开 `mods/self-radio/radio-network.md` 离线阅读。

### 第一次播放本地音乐

1. 按 **Ctrl+Alt+7**，在「本地音乐 → 音乐目录」选择存放歌曲的文件夹。
2. 选择「扫描」。默认包含子文件夹，关闭面板后扫描仍会继续。
3. 收到完成通知后，打开游戏电台轮盘，选择 **Self Radio**。

插件启动时读取曲库缓存。增删歌曲、修改标签或歌词、更换目录后，请手动「重新扫描」。需要忽略缓存、重新读取全部文件时，选择「重建索引」。

支持 MP3、OGG（Vorbis）、FLAC、WAV、M4A、MP4、AAC 和 WMA。除 Vorbis 外，解码能力取决于 Windows Media Foundation。无法解码的歌曲会自动跳过。

### 歌名、歌手和歌词

**文件名没有格式要求。** 默认从音频标签读取歌名和歌手。缺少歌名时使用文件名，缺少歌手时留空。

把 `夜曲.mp3` 和 `夜曲.lrc` 放在同一个文件夹即可配对。同一时间戳有两行歌词时支持双语显示。歌词缺失或解析失败不影响歌曲播放。

<details>
<summary>可选设置 · 从 QQ 音乐等播放器下载的文件名中提取歌名和歌手</summary>

如果下载时选择了「包含歌词」和「歌名 - 歌手」命名格式(歌名在前)，可在「歌曲信息」中开启「从文件名解析歌名和歌手」。此选项默认关闭，开启后忽略音频标签。

```text
夜曲 - 周杰伦_H.ogg
夜曲 - 周杰伦_H.lrc
```

插件按最后一个两侧带空格的 `-` 拆分。按默认后缀规则，上例显示歌名「夜曲」、歌手「周杰伦」。没有分隔符时只显示歌名。

- **音质后缀**　默认移除末尾的 `_H`、`_HQ`、`_SQ`。也可全部保留，或移除最后一个下划线及其后的内容。后一种方式可能误删名字。
- **歌手下划线转空格**　默认开启，可单独关闭。

以上设置只影响显示，配对 LRC 时仍使用完整文件名。

</details>

### 播放、名称和图标

- **播放顺序**　默认随机，关闭随机后按路径排序。「切台后继续计时」默认开启，切回时跟随电台进度。关闭后可接着听。暂停和加载会冻结计时，单纯失焦不会。
- **播放音量**　游戏内自电台支持 0%–200%。100% 保留原始音量，继续调高会放大本地音乐和网络广播，并对峰值进行软限幅。
- **频道音量**　网络频道默认跟随全局。在「网络广播」列表高亮任意频道，左右调节音量，每次 5%。按 R 或手柄 X 恢复跟随全局，按 Enter 或手柄 A 才切台。也可在 RadioManager 编辑频道时试听并保存。单独调节音量无需重新载入或重连。
- **音频输出**　新安装默认使用游戏原生混音，可在游戏内调节电台音量。下车后如果车辆仍在播放，音乐继续，歌词收起。
- **切换模式**　升级会保留已有设置。若要启用原生混音，先切到普通电台（避开 VCRR），再选择「更多设置 → 音频输出 → 游戏原生」。**保存后必须完整重启游戏**，无需重新扫描。
- **电台名称**　在「更多设置 → 电台名称」中输入新名称，可用 Ctrl+V 粘贴中文，按回车保存。
- **自定义图标**　将正方形 PNG 放到 `mods/self-radio/logo.png`，推荐 256 或 512 像素，最大 4096 像素。更换后重启游戏。保留 `default-logo.png` 作为默认图标。

## 配置与改键

快捷键在 `mods/self-radio/config.ini` 的 `[Hotkeys]` 下修改。保存后用原快捷键打开「更多设置 → 重新载入全部配置」，或重启游戏。载入失败时保留原配置。

<details>
<summary>默认配置与改键规则</summary>

配置文件使用 UTF-8。`[General]` 下的 `Language` 可填 `zh-CN` 或 `en-US`。首次运行会尝试导入旧版配置。图标路径可相对配置文件，也可用绝对路径，留空关闭图标。

```ini
[General]
Language=zh-CN

[Radio]
Enabled=true
Name=Self Radio
Logo=logo.png
UnlockThrillbilly=false
AudioMode=native

[Music]
Folder=
Recursive=true
Shuffle=true
RadioClock=true
Volume=80

[Broadcast]
Online=false
Station=
ShowTitle=true
Reconnect=true

[Metadata]
UseFilename=false
ReplaceUnderscore=true
QualitySuffix=known

[Subtitles]
Enabled=true
Radio=true
Podcast=true
Music=true
SelfRadio=true
Police=true
AmbientDispatch=true
AmbientOpacity=50

[Diagnostics]
PoliceCapture=false

[Hotkeys]
OpenSettings=Ctrl+Alt+7
PreviousTrack=Ctrl+Alt+Left
NextTrack=Ctrl+Alt+Right
```

三个快捷键都要保留，每项至少使用一个修饰键（Ctrl、Alt、Shift）。主键可用字母、数字、F1 至 F24、Left、Right、Up、Down、PageUp、PageDown、Home、End 或 NumPad0 至 NumPad9。

不能设置重复组合，也不能使用 Insert、Esc、Alt+F4、Ctrl+Shift+F2、Ctrl+Shift+F4。恢复默认设置会保留语言、音乐目录和快捷键。

</details>

## 常见问题

| 现象                       | 检查方法                                                                                                   |
| -------------------------- | ---------------------------------------------------------------------------------------------------------- |
| 没有加载提示，设置也打不开 | 确认安装目录、ViceHook 版本和模组开关。检查 `mods/ViceHook.log` 是否有 `plugin radio-subtitles.asi loaded` |
| 轮盘里看不到自电台         | 确认已启用自电台，网络模式需有已启用频道，本地模式需扫描曲库。先切离 VCRR，再打开轮盘                                          |
| 听到原台声音或没有声音     | 先切到其他电台，选择「更多设置 → 音频输出 → 独立播放」，再切回自电台                                                  |
| 管理器可以试听，游戏里没有频道 | 确认使用当前启动器里的管理器，勾选频道后在游戏里选择「网络广播 → 重新载入频道配置」 |
| 个别歌曲或节目没有字幕     | 部分原版音轨缺少匹配数据。自电台请检查同名 LRC 文件，更新后重新扫描                                        |
| 图标空白                   | 检查 PNG 路径并完整重启。其他模组或已显示的藏金窟电台可能占用同一图标槽                                    |
| 迁移或备份                 | 保留 `mods/self-radio/` 目录。旧版曲库尚未重新扫描时也保留 `mods/self-radio.sqlite`                  |

## 许可与致谢

本项目原创代码采用 [MIT 许可](https://github.com/Rxdey/radio-subtitles-mod/blob/main/LICENSE)。第三方组件和字幕数据遵循各自的授权条款。

| 项目                                                                                                                                                                           | 用途                                                                                                                                          |
| ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ | --------------------------------------------------------------------------------------------------------------------------------------------- |
| [Vodka](https://github.com/skuza-oss/vodka) · [LarpCity](https://github.com/larpcity/larp) · [ViceHook SDK](https://github.com/0x000NULL/vicehook)                             | 运行环境、插件加载和游戏接口                                                                                                                  |
| [Veyra LocalizationPlus](https://github.com/liusihang/Veyra-LocalizationPlus/releases/tag/localizationplus-db-2026.12.7)                                                       | 原版 Radio 和 Music 字幕数据及节目元信息                                                                                                      |
| [LocalizationPlus 翻译社区](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations)                                                                                  | 警用回复中文译文经筛选、重排，贡献者享有权利的部分按 [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) 共享，第三方原始内容除外 |
| [SixNG](https://github.com/holdmysocks/SixNG)                                                                                                                                  | 游戏音频索引与资源核对                                                                                                                        |
| [Our Radio v0.2.0](https://github.com/Salutatorian/our-radio/tree/v0.2.0)                                                                                                      | 自电台轮盘布局参考                                                                                                                            |
| [GTA VI Spotify Radio](https://github.com/c4k3ss/GTA-VI-Spotify-Radio) · [VI-Patch](https://github.com/ZiZc3/VI-Patch)                                                         | 新增电台、图标纹理和原生混音方案参考                                                                                                          |
| [Radio Browser](https://www.radio-browser.info/) · [Radio Browser API](https://api.radio-browser.info/) | 网络电台目录与搜索 |
| [GTA-6-Custom-Radio-Station-VODKA](https://github.com/JaredWogan/GTA-6-Custom-Radio-Station-VODKA) · [GTA6-FM](https://github.com/mastersword64/GTA6-FM) | 网络广播交互与播放参考 |
| [libcurl](https://curl.se/libcurl/) · [nlohmann/json](https://github.com/nlohmann/json) | 网络请求与配置解析 |
| [stb_vorbis](https://github.com/nothings/stb/blob/033efa1bcb750136ac98e997d53833b758e0089b/stb_vorbis.c) · [MinHook 1.3.4](https://github.com/TsudaKageyu/minhook/tree/v1.3.4) | 构建使用的 Vorbis 解码和函数挂钩组件，随插件保留 `radio-subtitles-licenses.txt`                                                               |
