# GTA VI 自电台与无线电字幕

在游戏电台轮盘里播放自己的音乐，在屏幕右侧查看歌词、电台节目对白和警用无线电的中文字幕。字幕在本地匹配，无需麦克风、联网识别或额外播放器。

[下载最新版](https://github.com/Rxdey/radio-subtitles-mod/releases/latest) · [安装与升级](#安装与升级) · [自电台设置](#自电台设置) · [常见问题](#常见问题) · [开发文档](https://github.com/Rxdey/radio-subtitles-mod/blob/main/DEVELOPMENT.md)

## 功能介绍

- **自电台**　在车里或戴着耳机时，从电台轮盘选择自己的曲库。支持随机或顺序播放、同名 LRC 歌词、自定义电台名称和图标。
- **原版电台与播客**　歌曲显示曲名、歌手和滚动歌词，保留当前句及前后各一句。有双语数据时同时显示两种语言。电台节目和播客只显示当前对白。
- **警用无线电**　在歌词上方显示调度中心、现场警员和空警的中文通报。其他警情单独显示，可独立关闭。

![游戏实景，屏幕右侧上方为警员与调度通报，下方为歌曲信息和歌词](docs/screenshots/ep_compressed.png)

### 警用无线电的显示方式

警用字幕默认开启，日常追捕中已基本可用，仍属实验功能。

| 通报                     | 显示方式                                                                                                 |
| ------------------------ | -------------------------------------------------------------------------------------------------------- |
| 调度中心、现场警员、空警 | 分别用蓝色、橙色、绿色标识，共保留最近三条，随后淡出                                                     |
| 背景调度                 | 非玩家案件的事件播报，游戏中听不见。在上方单独显示最新一条，使用小号白字和黑色底板，不占用追捕通报的位置 |

按 **Ctrl+Alt+7 → 字幕显示**，可单独关闭「警用无线电（实验）」或「背景调度」。黑色底板默认不透明度为 50%，调至 0% 仍保留白字。

部分警员可能只匹配到了事件摘要。

## 安装与升级

适用于 Windows x64，实测游戏版本为 Xbox Series 1.0.2.1。需要支持原生模组的启动器和 **ViceHook 0.10.1 或更高版本**。

**发布包只提供本模组及配套资源**，包含字幕表和默认图标。启动器、ViceHook 和加载器需自行准备。已有符合要求的 ViceHook 可与其他模组共用。具体安装方式根据启动器说明进行。

- 插件依赖　[ViceHook 下载](https://github.com/0x000NULL/vicehook/releases) · [ViceHook 安装说明](https://github.com/0x000NULL/vicehook/blob/main/docs/INSTALL.md)

1. 完整退出游戏，确认已安装 ViceHook 并启用原生模组加载。
2. 从 [Releases](https://github.com/Rxdey/radio-subtitles-mod/releases/latest) 下载 `radio-subtitles-v版本号.zip`，解压到**启动器根目录**，合并已有的 `mods` 文件夹。
3. 启动游戏。进入可操作画面后，看到插件版本和设置快捷键就表示加载成功。原版电台和警用字幕可直接使用，自电台首次使用需要扫描音乐。

**升级**时同样退出游戏再覆盖安装。新版压缩包不含个人配置、曲库索引或自定义图标。跨版本更新后请完整重启游戏，按 Insert 无法替换已驻留的模块。

<details>
<summary>核对安装目录</summary>

以下路径相对于启动器根目录。若已有 `mods` 文件夹，注意避免解压成 `mods/mods/`。

```text
mods/
├── radio-subtitles.asi
├── radio-subtitles.tsv
├── police-replies.tsv
├── radio-subtitles-licenses.txt
└── self-radio/
    └── default-logo.png
```

旧版 `-larp.zip` 整合包可能附带依赖。已有 ViceHook 时，只复制上面列出的模组文件。

</details>

## 常用操作

| 默认按键                | 操作                  |
| ----------------------- | --------------------- |
| Ctrl+Alt+7（主键盘）    | 打开或关闭设置        |
| ↑ ↓ / ← →               | 选择项目 / 调整选项   |
| Enter / Esc             | 确认 / 返回           |
| Ctrl+Alt+← / Ctrl+Alt+→ | 自电台上一首 / 下一首 |

打开面板后也可用手柄十字键和 A、B 操作。选中设置项时，面板底部会显示说明。设置自动保存。

在「字幕显示」中可分别开关原版歌词、电台节目、播客、自电台歌词和警用无线电。「全部字幕」只控制本模组的字幕。

![自电台设置面板，底部显示当前选项的说明与操作提示](docs/screenshots/menu_compressed.png)

_截图来自开发版。「原生音源诊断」仅供开发调试，发布版没有此项。_

## 自电台设置

### 第一次播放

1. 按 **Ctrl+Alt+7**，在「音乐目录」选择存放歌曲的文件夹。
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
歌曲扫描会递归文件夹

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
- **音频输出**　新安装默认使用游戏原生混音，可在游戏内调节电台音量。下车后如果车辆仍在播放，音乐继续，歌词收起。
- **切换模式**　升级会保留已有设置。若要启用原生混音，先切到普通电台（避开 VCRR），再选择「音频输出 → 游戏原生」。**保存后必须完整重启游戏**，无需重新扫描。
- **电台名称**　在「电台名称」中输入新名称，可用 Ctrl+V 粘贴中文，按回车保存。
- **自定义图标**　将正方形 PNG 放到 `mods/self-radio/logo.png`，推荐 256 或 512 像素，最大 4096 像素。更换后重启游戏。保留 `default-logo.png` 作为默认图标。

## 配置与改键

快捷键在 `mods/self-radio/config.ini` 的 `[Hotkeys]` 下修改。保存后用原快捷键打开「组合快捷键 → 重新载入全部配置」，或重启游戏。载入失败时保留原配置。

<details>
<summary>默认配置与改键规则</summary>

配置文件使用 UTF-8。首次运行会尝试导入旧版配置。图标路径可相对配置文件，也可用绝对路径，留空关闭图标。

```ini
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

不能设置重复组合，也不能使用 Insert、Esc、Alt+F4、Ctrl+Shift+F2、Ctrl+Shift+F4。恢复默认设置会保留音乐目录和快捷键。

</details>

## 常见问题

| 现象                       | 检查方法                                                                                                   |
| -------------------------- | ---------------------------------------------------------------------------------------------------------- |
| 没有加载提示，设置也打不开 | 确认安装目录、ViceHook 版本和模组开关。检查 `mods/ViceHook.log` 是否有 `plugin radio-subtitles.asi loaded` |
| 轮盘里看不到自电台         | 确认已启用自电台、选对音乐目录并完成扫描。先切离 VCRR，再打开轮盘                                          |
| 听到原台声音或没有声音     | 先切到其他电台，选择「音频输出 → 独立播放」，再切回自电台                                                  |
| 个别歌曲或节目没有字幕     | 部分原版音轨缺少匹配数据。自电台请检查同名 LRC 文件，更新后重新扫描                                        |
| 图标空白                   | 检查 PNG 路径并完整重启。其他模组或已显示的藏金窟电台可能占用同一图标槽                                    |
| 迁移或备份                 | 保留 `mods/self-radio/config.ini`、`mods/self-radio/logo.png` 和 `mods/self-radio.sqlite`                  |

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
| [stb_vorbis](https://github.com/nothings/stb/blob/033efa1bcb750136ac98e997d53833b758e0089b/stb_vorbis.c) · [MinHook 1.3.4](https://github.com/TsudaKageyu/minhook/tree/v1.3.4) | 构建使用的 Vorbis 解码和函数挂钩组件，随插件保留 `radio-subtitles-licenses.txt`                                                               |
