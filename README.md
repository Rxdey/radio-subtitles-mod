# GTA VI 自电台与无线电字幕

用游戏电台轮盘播放本地音乐，在屏幕右侧查看歌词、节目对白和警用无线电字幕。字幕在本地匹配，无需麦克风、联网识别或额外播放器。插件只读游戏资源。

[下载最新版](https://github.com/Rxdey/radio-subtitles-mod/releases/latest) · [自电台](#自电台) · [字幕](#字幕) · [常见问题](#常见问题) · [开发文档](https://github.com/Rxdey/radio-subtitles-mod/blob/main/DEVELOPMENT.md)

## 安装

适用于 **Windows x64**，ViceHook。实测游戏镜像为 Xbox Series 1.0.2.1。

| 启动器（实测版本） | ViceHook | 加载器位置                           | 插件位置 |
| ------------------ | -------- | ------------------------------------ | -------- |
| LarpCity 1.3.1     | 0.3.2    | `bin/xinput1_4.dll`                  | `mods/`  |
| Vodka 0.7.1        | 0.3.5    | `xinput1_4.dll`，与 `vodka.exe` 同级 | `mods/`  |

先退出游戏，从 [Releases](https://github.com/Rxdey/radio-subtitles-mod/releases/latest) 下载以 `-larp.zip` 结尾的附件。**两个启动器共用其中的插件和字幕文件** 。

### LarpCity

1. 首次安装时将 ZIP 解压到包含 `bin` 和 `mods` 的启动器根目录，合并同名文件夹。包内已含 Larp 版 ViceHook。
2. 如果已有可用的 ViceHook，保留现有两份 DLL，只更新下方列出的插件文件。若其他加载器已占用 `bin/xinput1_4.dll`，请先确认兼容性。

### Vodka（伏特加）

1. 在启动器中打开 **Mods → Open folder**，确认打开的是 `vodka.exe` 旁的 `mods`。如果已经能运行 ViceHook 模组，直接跳到第 3 步。
2. 准备兼容的 [ViceHook](https://github.com/ACDevkit/vicehook/releases) 加载器和主库
3. **只复制下方列出的插件文件**，保持目录结构。不要把 Larp 整合包里的 `bin` 或 `mods/ViceHook.dll` 覆盖到 Vodka。
4. 返回启动器，确认原生模组已启用。避免在额外模组目录里再放一份相同的插件。

### 插件文件与升级

以下路径均相对于启动器根目录。升级时退出游戏，覆盖下列文件，保留原有配置和歌曲索引。

```text
mods/
├── radio-subtitles.asi
├── radio-subtitles.tsv
├── police-replies.tsv
├── radio-subtitles-licenses.txt
└── self-radio/
    └── default-logo.png
```

跨版本升级必须完整重启游戏，按 Insert 无法替换已驻留的旧模块。

**Ctrl+Alt+7** 打开设置。原版电台和警用字幕默认开启，自电台需要先扫描音乐。

## 常用操作

| 默认按键                | 操作                                         |
| ----------------------- | -------------------------------------------- |
| Ctrl+Alt+7（主键盘）    | 打开或关闭设置                               |
| 方向键、回车、Esc       | 选择、调整、确认、返回。手柄可用十字键、A、B |
| Ctrl+Alt+← / Ctrl+Alt+→ | 上一首 / 下一首                              |

## 自电台

1. 打开设置，在「音乐目录」选择文件夹，点「扫描」。默认包含子目录，关闭面板后扫描仍会继续。
2. 收到完成通知后，从轮盘选择 **Self Radio**。在「电台名称」中可用 Ctrl+V 粘贴中文，回车保存。
3. 插件启动时只读缓存。增删歌曲、修改标签或歌词、更换目录后手动「重新扫描」。需要完整复查时选「重建索引」。

支持 MP3、OGG（Vorbis）、FLAC、WAV、M4A、MP4、AAC 和 WMA。除 Vorbis 外，解码能力取决于 Windows Media Foundation。无法解码的歌曲会跳过。

### 歌名、歌手和歌词

文件名没有格式要求。默认读取音频标签，缺少标题时使用文件名，缺少歌手时留空。将 `夜曲.mp3` 和 `夜曲.lrc` 放在同一目录即可配对。同一时间戳的两行歌词支持双语显示。缺少或无法解析歌词时仍会播放歌曲并显示歌曲信息。

<details>
<summary>可选：按文件名解析规则</summary>
QQ 音乐等
下载时选择「包含歌词」及「歌名 - 歌手」命名格式后，可在「歌曲信息」开启「从文件名解析歌名和歌手」。此项默认关闭，开启后忽略音频标签。

```text
夜曲 - 周杰伦_H.ogg
夜曲 - 周杰伦_H.lrc
```

插件按最后一个 `-` 拆分，两侧均有空格。上例显示歌名 **夜曲**，歌手 **周杰伦**。没有分隔符时只显示歌名。

- 音质后缀可选。默认 `known` 去掉末尾的 `_H`、`_HQ`、`_SQ`。`keep` 全部保留，`last` 去掉最后一个下划线及其后的非空内容，可能误删名字。
- 「歌手下划线转空格」默认开启，可单独关闭。上述设置只影响显示，配对 LRC 时仍使用完整文件名。

</details>

### 播放与图标

- **播放顺序**　默认随机，关闭随机后按路径排序。「切台后继续计时」默认开启，切回时跟随电台进度。关闭后可接着听。暂停和加载会冻结计时，单纯失焦不会。
- **音频输出**　新安装默认使用游戏原生混音，可在游戏内调节电台音量。下车后如果车辆仍在播放，音乐继续，歌词收起。
- **切换模式**　升级会保留已有设置。若要启用原生混音，先切到普通电台（避开 VCRR），再选择「音频输出 → 游戏原生」。**保存后必须完整重启游戏**，无需重新扫描。
- **自定义图标**　将正方形 PNG 放到 `mods/self-radio/logo.png`，推荐 256 或 512 像素，最大 4096 像素。更换后重启游戏。保留 `default-logo.png` 作为默认图标。

## 字幕

在「字幕显示」中可分别切换原版歌词、电台节目、播客、自电台歌词和警用无线电。关闭「全部字幕」会同时隐藏各类字幕。

**原版电台**　音乐显示当前句及前后各一句，有双语数据时同步显示。节目和播客只显示当前对白。部分音轨没有匹配数据。菜单、地图和过场期间隐藏字幕。

### 警用无线电（实验中，可单独关闭）

默认开启。按 **Ctrl+Alt+7 → 字幕显示 → 警用无线电（实验）** 即可关闭，不影响音乐或其他字幕。

最多保留最近三条。非通缉时默认弱化显示最近一条调度，也可在「非通缉调度」中选择隐藏或正常显示。

警员和空警回复优先使用 `police-replies.tsv` 中的中文译文，部分包含警号。未找到对应译文或字幕表不可用时，方括号里的文字是事件摘要。旧版安装包若没有此表，仍按原版插件的方式显示摘要。

**目前仍有漏报、漏译及身份误判。** 插件无法可靠区分当前案件与其他警情，也无法确认每条播报最终是否可听。录音转写、警号和翻译可能有误。

## 常见问题

| 现象                   | 检查方法                                                                                                            |
| ---------------------- | ------------------------------------------------------------------------------------------------------------------- |
| 设置和预览都打不开     | 确认启动器目录、ViceHook 版本及模组开关。查看 `mods/ViceHook.log` 是否有 `plugin radio-subtitles.asi loaded`        |
| 看不到自电台           | 检查自电台是否开启、音乐目录是否与缓存一致、扫描是否完成。先切离 VCRR 再打开轮盘                                    |
| 听到原台声音或没有声音 | 先切到其他电台，选择「音频输出 → 独立播放」，再切回自电台。同版本 Insert 重载后可能重新选歌                                                    |
| 图标空白               | 检查 PNG 路径，完整重启。藏金窟电台已显示或其他模组占用同一图标槽时可能冲突                                         |
| 需要迁移或备份         | 保留 `mods/self-radio/config.ini`、`mods/self-radio/logo.png` 和 `mods/self-radio.sqlite`。两个启动器各用自己的目录 |

<details>
<summary>完整默认配置与改键规则</summary>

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
AmbientDispatch=dim

[Diagnostics]
PoliceCapture=false

[Hotkeys]
OpenSettings=Ctrl+Alt+7
PreviousTrack=Ctrl+Alt+Left
NextTrack=Ctrl+Alt+Right
```

面板的「组合快捷键」只展示按键。修改配置后用原快捷键打开菜单，选择「组合快捷键 → 重新载入全部配置」，也可重启游戏。恢复默认设置会保留音乐目录和快捷键。保留三个按键条目，每项至少用一个修饰键（Ctrl、Alt、Shift）。主键可以用字母、数字、F1 至 F24、Left、Right、Up、Down、PageUp、PageDown、Home、End 或 NumPad0 至 NumPad9。禁止重复组合、Insert、Esc、Alt+F4、Ctrl+Shift+F2、Ctrl+Shift+F4。重新载入失败时保持原配置。

</details>

## 参考项目与致谢

| 项目                                                                                                                                                                                          | 用途                                                                            |
| --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------- |
| [Vodka](https://github.com/skuza-oss/vodka) · [LarpCity](https://github.com/larpcity/larp) · [ViceHook SDK](https://github.com/ACDevkit/vicehook/blob/larp-support/README.md#writing-plugins) | 运行环境、插件加载和游戏接口                                                    |
| [Veyra LocalizationPlus](https://github.com/liusihang/Veyra-LocalizationPlus/releases/tag/localizationplus-db-2026.12.7)                                                                      | 原版 Radio 和 Music 字幕数据及节目元信息                                        |
| [LocalizationPlus 翻译社区](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations) | 警用回复中文译文经筛选、重排，贡献者享有权利的部分按 [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) 共享，第三方原始内容除外 |
| [SixNG](https://github.com/holdmysocks/SixNG)                                                                                                                                                 | 游戏音频索引与资源核对                                                          |
| [Our Radio v0.2.0](https://github.com/Salutatorian/our-radio/tree/v0.2.0)                                                                                                                     | 自电台轮盘布局参考                                                              |
| [GTA VI Spotify Radio](https://github.com/c4k3ss/GTA-VI-Spotify-Radio) · [VI-Patch](https://github.com/ZiZc3/VI-Patch)                                                                        | 新增电台、图标纹理和原生混音方案参考                                            |
| [stb_vorbis](https://github.com/nothings/stb/blob/033efa1bcb750136ac98e997d53833b758e0089b/stb_vorbis.c) · [MinHook 1.3.4](https://github.com/TsudaKageyu/minhook/tree/v1.3.4)                | 构建使用的 Vorbis 解码和函数挂钩组件，随插件保留 `radio-subtitles-licenses.txt` |
