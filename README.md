# GTA VI 自电台与无线电字幕

在电台轮盘里播放本地音乐，同步显示原版节目、歌词和警用无线电字幕。字幕在本地匹配，无需麦克风、联网识别或外部播放器。插件不修改游戏的 `audio.rpf`。

## 兼容范围

**目前只支持 Windows x64 上的 LarpCity + ViceHook（larp-support 分支）**。实测环境为 LarpCity v1.3.1、ViceHook 0.3.2 和 Xbox Series 1.0.2.1 游戏镜像。插件检查游戏构建号 `1794606036`，部分功能还依赖该版本的内存布局。其他加载器和镜像未验证，不能直接安装到 Xbox 主机。

| 功能 | 使用效果 | 当前限制 |
| --- | --- | --- |
| 自电台 | 新增可命名的轮盘电台，支持本地音乐、同名 LRC、滚动歌名和自定义图标，可与隐藏电台 Thrillbilly 共存 | 音乐目录需要手动扫描。游戏原生混音仍在测试 |
| 原版电台字幕 | 歌词上下滚动，显示上一句、当前句和下一句。播客、点播、广告、新闻和主持人对白只显示当前句 | 依赖音轨映射和字幕库，部分片段缺字幕。双语内容以数据源为准 |
| 警用无线电（实验，可单独关闭） | 蓝色调度、橙色警员、绿色空警，最多保留最近三条，逐条淡出 | 已集成到主插件。调度可能有字幕却听不到声音，警员回复仅为已识别事件的摘要 |

## 安装与升级

1. 退出游戏，从 [GitHub Releases](https://github.com/Rxdey/radio-subtitles-mod/releases/latest) 下载 `radio-subtitles-v0.2.0-larp.zip`。选择发行附件，源码压缩包不含插件。
2. 解压到 **Larp 启动器根目录**，让包里的 `bin`、`mods` 和已有的同名文件夹合并。解压后应能看到 `bin/xinput1_4.dll`、`mods/ViceHook.dll` 和 `mods/radio-subtitles.asi`。
3. 正常启动游戏，原版电台和警用字幕默认开启。按 **Ctrl+Alt+7** 设置自电台，或在「字幕显示」中单独关闭「警用无线电（实验）」。

整合包已包含 ViceHook、字幕表和警用捕获功能，无需额外下载。已经安装兼容 ViceHook 的玩家可以保留现有两份 DLL。若其他加载器占用了 `bin/xinput1_4.dll`，先确认兼容性，避免覆盖。

**升级时直接合并目录，不要删除原有的 `mods`。** 发布包不含 `mods/self-radio/config.ini`、`mods/self-radio.sqlite` 和自定义 `mods/self-radio/logo.png`。如果使用过旧测试版，首次升级前请将 `mods/police-radio-probe.asi` 移出游戏目录，避免两套捕获模块同时加载。更新后必须完整重启游戏，按 Insert 不能替代重启。

| 默认按键 | 操作 |
| --- | --- |
| Ctrl+Alt+7（主键盘） | 打开或关闭设置 |
| 方向键、回车、Esc | 选择、调整、确认和返回。手柄使用十字键、A 和 B |
| Ctrl+Alt+← / Ctrl+Alt+→ | 自电台上一首 / 下一首 |
| Ctrl+Shift+F2 | 前台预览字幕 10 秒，警用预览使用正常样式 |

## 自电台

### 扫描歌曲、歌词和元数据

1. 按 **Ctrl+Alt+7**，在「音乐目录」选择本地歌曲文件夹，返回后点「扫描」。默认递归搜索子文件夹，关闭设置面板后扫描仍会继续。
2. 插件读取歌曲时长、标题和歌手等元数据，查找同目录的同名 LRC，建立本地索引。收到扫描完成通知后，从电台轮盘选择自电台。
3. 启动游戏时只读取缓存。增删歌曲、更换目录、修改标签或歌词后，手动点「重新扫描」。需要完整复查时选「重建索引」。

支持 MP3、OGG（Vorbis）、FLAC、WAV、M4A、MP4、AAC 和 WMA。除 Vorbis 外，实际解码能力取决于 Windows Media Foundation。无法解码的歌曲会跳过。

### 歌曲信息和歌词

**文件名没有格式要求。** `歌名.mp3` 或 `歌名.ogg` 可以直接播放。默认优先显示音频标签中的标题和歌手。没有标题就使用去掉扩展名的完整文件名，没有歌手则留空。

歌词只需与音频放在同一目录，并使用相同的文件名。例如 `夜曲.mp3` 搭配 `夜曲.lrc`。同一时间戳的两行歌词支持双语显示。缺少歌词或歌词格式无效时，仍可播放歌曲并显示歌曲信息。

### 从 QQ 音乐文件名提取歌名和歌手（可选）

使用 QQ 音乐下载时，如果选择了**包含歌词**，并将命名格式设为 **歌名 - 歌手**，可在「歌曲信息」中开启「从文件名解析歌名和歌手」。其他来源使用相同命名格式的歌曲也适用。**此选项默认关闭**，开启后改用文件名显示歌曲信息，忽略音频标签。

```text
All The Things She Said - Seraphine _ Jasmine Clarke _ Absofacto_H.ogg
All The Things She Said - Seraphine _ Jasmine Clarke _ Absofacto_H.lrc
```

按默认解析选项，歌名显示为 **All The Things She Said**，歌手显示为 **Seraphine Jasmine Clarke Absofacto**。显示规则不会改动文件，LRC 仍按原文件名匹配，包括 `_H` 等后缀。

| 「歌曲信息」中的选项 | 作用 |
| --- | --- |
| 从文件名解析歌名和歌手（`UseFilename`） | 去掉扩展名并处理可选音质后缀，再按最后一个 ` - ` 拆分，短横线两边各有空格。没有分隔符时整段作为歌名，歌手留空 |
| 音质后缀（`QualitySuffix`） | 音质标记不是必需的。`known` 只去掉末尾的 `_H`、`_HQ`、`_SQ`，忽略大小写。选择 `keep` 可关闭移除功能。`last` 会移除最后一个下划线及其后的非空内容，可能误删名字 |
| 歌手下划线转空格（`ReplaceUnderscore`） | 默认开启，只对歌手生效，连续空格会合并。要原样保留 `A_B_HQ`，请选择 `keep` 并关闭此项 |

后两项仅在开启文件名解析时生效。升级会保留已有的解析设置。

### 播放方式和原生混音

默认随机播放，关闭 `Shuffle` 后按路径顺序播放。`RadioClock` 开启时，切台或关闭电台后播放时间继续推进，再切回时听到当前进度。关闭后再切回可接着听。游戏暂停或加载时计时冻结，单纯失焦不暂停。

独立播放由 XAudio2 输出，默认启用。设备故障时保留曲目和进度，重试间隔逐步增加至 4 秒。损坏的音频文件会跳过。

**开启原生混音后必须完整重启游戏。** 先切到其他普通电台（首次创建时避开 VCRR），按 Ctrl+Alt+7 将「音频输出」改为「游戏原生（需重启）」。保存后退出游戏并重新启动，再从轮盘选择自电台。无需重新扫描歌曲。

进入游戏后按 Insert 重载同一版本，插件会重新连接轮盘和原生混音器。重载时可能重新选歌。更新插件版本仍需完整重启游戏。

原生混音仍在实验中。自电台沿用 VCRR 的播放结构，使用独立音源接入游戏混音。下车后，若车辆仍使用同一独占音源，音乐会继续播放，歌词收起。音源共享、编号失效或切台时停止写入。若没有声音或听到模板歌曲，先切到其他台，再改回独立播放。更换音频输出、关闭自电台或隐藏 Thrillbilly 前，请先离开对应电台。

### 自定义图标

将正方形 PNG 放在 `mods/self-radio/logo.png`。推荐边长 256 或 512 像素，最大 4096 像素。默认路径下没有自定义图片时使用随包的 `default-logo.png`，请勿直接编辑这个内置文件。`Logo` 支持相对配置文件的路径或绝对路径，留空可关闭图标。换图后完整重启游戏。

轮盘借用未显示的藏金窟图标槽，检测到藏金窟已在轮盘中时跳过。其他修改该纹理的模组可能冲突。

## 原版电台字幕

按游戏提供的音轨哈希和播放时间同步本地 `radio-subtitles.tsv`。歌曲直接匹配音轨哈希，节目通过 `data/spoken-track-map.tsv` 关联资源 ID 和节目类型。运行时不需要下载原始数据库或安装 Veyra。

切台、关电台、打开菜单或地图、进入过场时，字幕隐藏。游戏失焦时字幕仍跟随游戏窗口，最小化时只隐藏画面。对白在台词空档隐藏。ViceHook.log 记录加载、音轨和字幕匹配，便于远程核对。

插件在屏幕右侧用独立的透明层绘制字幕，游戏停止提交新帧时会自动隐藏。标题和介绍使用紧凑的灰色小字，正文与标题有各自的固定位置，文字统一右对齐。歌曲显示当前句及本音轨前后各一句，换句时从下向上滚动。上下句和当前句各自显示已有的双语内容，单语行会收紧间距。歌词间隙保留淡色上下文，歌词正文末尾显示 ♪。纯音乐单独标记，播客和普通电台只显示当前一句。布局集中在 `src/subtitle-overlay.cpp`。

## 警用无线电（实验中，可单独关闭）

**功能尚不完善，默认开启。** 按 **Ctrl+Alt+7 → 字幕显示 → 警用无线电（实验）** 即可关闭，或将 `[Subtitles]` 下的 `Police` 设为 `false`。关闭后停止警用字幕捕获、匹配和显示，不影响自电台、歌词或其他节目。

目前无法可靠判断一条消息是否属于玩家当前的案件。即使正在被通缉，也可能看到其他地点的警情。「非通缉调度」仅按玩家的通缉状态控制显示，无法按案件筛选。角色标签根据文本任务和录音指纹推断，部分警员回复可能标为调度，也存在漏报和未翻译的句子。

- **调度**跟随游戏分配的语音任务，最终混音可能听不到。默认在非通缉时仅显示最近一条，字号和背景同步缩小，文字与背景的不透明度分别约为 38% 和 15%。在「字幕显示 → 非通缉调度」可选弱化（`dim`）、隐藏（`hide`）或正常（`normal`）。通缉时恢复正常样式，解除后保留 2.5 秒过渡。
- **警员**在通缉期间按录音指纹匹配。方括号内是事件摘要，目前无法完整还原警号、逐字对白和所有回复。
- **空警**仅在录音名称明确标注空中警组时显示为绿色。调度提到直升机、水警或船只时不会据此改变发言人标签。
- **翻译**优先匹配简中地名、案情词库和句型，再按游戏调度语法匹配动态变量。部分地名为自行翻译，部分播报为简译。无法识别的片段保留原文。预览只显示正常样式，测试弱化需要在非通缉状态下收到实际调度。

## 设置和快捷键

按 `Ctrl + Alt + 7` 打开或关闭 ViceHook 菜单。上下选择，左右调整，回车确认，Esc 返回。Xbox 手柄可用十字键、A 和 B 操作。打开菜单时游戏继续运行，音量每次调整 5%，设置立即保存。选择「电台名称」后可以输入英文、用退格键删除，或用 Ctrl+V 粘贴中文，回车保存。只有「音乐目录」会弹出系统文件夹选择器。

统一配置为 `mods/self-radio/config.ini`，编码 UTF-8。首次使用会从旧版 `self-radio.cfg` 和 `self-radio-hotkeys.ini` 导入，保留原文件和已有的音乐索引。旧默认设置键将迁移至主键盘 `Ctrl+Alt+7`，手动指定的其他键保持不变。初次安装无旧配置时电台名为 Self Radio。

以下为默认配置。`true` 表示开启，`false` 表示关闭。

```ini
[Radio]
Enabled=true
Name=Self Radio
Logo=logo.png
UnlockThrillbilly=false
AudioMode=independent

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

| 配置分组 | 可调整内容 |
| --- | --- |
| Radio | `Enabled` 开关自电台，`Name` 改名，`Logo` 指定图片，`UnlockThrillbilly` 单独显示隐藏电台，`AudioMode` 选独立播放 `independent` 或实验性原生混音 `native` |
| Music | `Folder` 音乐目录，`Recursive` 包含子目录，`Shuffle` 随机播放，`RadioClock` 切台后继续计时，`Volume` 音量 0–100。更换目录或递归范围后需重新扫描 |
| Metadata | `UseFilename`、`ReplaceUnderscore` 和 `QualitySuffix` 见上文的 QQ 音乐文件名解析说明 |
| Subtitles | `Enabled` 是全部字幕的总开关。`Radio`、`Podcast`、`Music`、`SelfRadio`、`Police` 分别控制普通电台对白、播客、音乐、自电台歌词、警用无线电。`AmbientDispatch` 只控制非通缉调度 |
| Diagnostics | `PoliceCapture` 仅开发构建可用，发行版始终关闭采样。正常显示警用字幕无需开启 |
| Hotkeys | 打开设置、上一首、下一首。**只能编辑配置文件改键** |

面板的「组合快捷键」只展示按键。修改配置后用原快捷键打开菜单，选择「组合快捷键 → 重新载入全部配置」，也可重启游戏。恢复默认设置会保留音乐目录和快捷键。保留三个按键条目，每项至少用一个修饰键（Ctrl、Alt、Shift）。主键可以用字母、数字、F1 至 F24、Left、Right、Up、Down、PageUp、PageDown、Home、End 或 NumPad0 至 NumPad9。禁止重复组合、Insert、Esc、Alt+F4、Ctrl+Shift+F2、Ctrl+Shift+F4。重新载入失败时保持原配置。

## 从源码构建

### 主插件和字幕表

需要 Windows、PowerShell 7、Visual Studio 2022 Build Tools 的 x64 C++ 工具链、Windows SDK 和 sqlite3.exe。首次构建会下载固定版本的 stb_vorbis 和 MinHook 并校验 SHA-256，依赖缓存放在 `build` 目录。

从 [LocalizationPlus 发布页](https://github.com/liusihang/Veyra-LocalizationPlus/releases/tag/localizationplus-db-2026.12.7) 下载并解压 Radio 和 Music 数据包。默认在项目目录的同级目录查找这两个文件。

```text
LocalizationPlus-Database-Radio-2026.12.7/GameSub/radio/subtitles.zh-Hans.sqlite
LocalizationPlus-Database-Music-2026.12.7/GameSub/music/subtitles.zh-Hans.sqlite
```

数据包放在其他位置时，可用 `-SubtitleDb` 和 `-MusicDb` 指定对应的 SQLite 文件。构建只读查询这两个库和各自目录下可选的 `tracks.sqlite`，将字幕与可用的歌名、演唱者、节目名和集数合并到 `build/radio-subtitles.tsv`。仓库里的 `data/spoken-track-map.tsv` 只存音轨映射和节目类型。

### 编译和打包

首次编译还需 Node.js 和 [SixNG](https://github.com/holdmysocks/SixNG)（本地使用 v0.48.0）生成警用录音指纹。将 `sixng.exe` 加入 PATH，在项目根目录执行以下命令。用实际路径替换示例，`$game` 是包含 `audio.rpf` 的目录，`$work` 是索引工作目录。已有对应版本的 v3 音频索引时可跳过 SixNG 命令。

```powershell
$game = 'D:\Games\GTA6'
$work = 'D:\SixNG-work'
sixng.exe audio audio --game $game --work $work --limit 1
.\build.ps1 -Check -Game $game -AudioIndex (Join-Path $work 'index\audio_audio.json.gz') -ViceHookRoot 'D:\Games\Larp'
```

脚本只读访问游戏音频包。相同游戏版本可复用 `build/police-radio-diagnostics/` 内的指纹缓存，后续执行 `.\build.ps1 -Check -ViceHookRoot 'D:\Games\Larp'` 即可。修改音频来源或指纹生成规则后需重新传入 `-Game` 和 `-AudioIndex`。

`-Check` 运行测试。`-ViceHookRoot` 从已有的 Larp 安装中读取兼容的 `bin/xinput1_4.dll` 和 `mods/ViceHook.dll`，生成 `build/radio-subtitles-v0.2.0-larp.zip`。省略此参数只构建主插件及资源。脚本不会写入游戏目录。

### 开发诊断

**GitHub 发行包禁用警用采样和原生音源诊断。** 旧配置中的诊断开关不会生效，警用字幕仍可正常使用。

开发者可省略 `-ViceHookRoot` 单独构建开发版。开发版默认不录制警用诊断样本。临时排查时，在 `[Diagnostics]` 下设置 `PoliceCapture=true` 并重载配置，保持字幕总开关和警用字幕开启。通缉自动采样包含前约 10 秒和结束后约 12 秒的指纹，也可以按 Ctrl+Shift+F4 手动采样 120 秒。详细日志写入 `mods/ViceHook.log`，可能占用较多空间，排查后请关闭。

诊断期间未识别的调度文本按原文去重写入 `mods/dispatch-missing.tsv`，最多一万条。编辑此文件不会改变游戏译文。完成 `-Check` 构建后，可用 `.\build\check-police.exe 'D:\Games\Larp\mods\ViceHook.log'` 回放日志检查翻译。原生混音排查可在面板中手动开启「原生音源诊断」。

## 参考项目与致谢

| 项目 | 用途 |
| --- | --- |
| [LarpCity](https://github.com/larpcity/larp) · [ViceHook SDK](https://github.com/ACDevkit/vicehook/blob/larp-support/README.md#writing-plugins) | 运行环境、插件加载和游戏接口 |
| [Veyra LocalizationPlus](https://github.com/liusihang/Veyra-LocalizationPlus/releases/tag/localizationplus-db-2026.12.7) | 原版 Radio 和 Music 字幕数据及节目元信息 |
| [SixNG](https://github.com/holdmysocks/SixNG) | 游戏音频索引与资源核对 |
| [Our Radio v0.2.0](https://github.com/Salutatorian/our-radio/tree/v0.2.0) | 自电台轮盘布局参考 |
| [GTA VI Spotify Radio](https://github.com/c4k3ss/GTA-VI-Spotify-Radio) · [VI-Patch](https://github.com/ZiZc3/VI-Patch) | 新增电台、图标纹理和原生混音方案参考 |
| [stb_vorbis](https://github.com/nothings/stb/blob/033efa1bcb750136ac98e997d53833b758e0089b/stb_vorbis.c) · [MinHook 1.3.4](https://github.com/TsudaKageyu/minhook/tree/v1.3.4) | 构建使用的 Vorbis 解码和函数挂钩组件，随插件保留 `radio-subtitles-licenses.txt` |

## 许可证

本项目的原创代码采用 [MIT 许可证](https://github.com/Rxdey/radio-subtitles-mod/blob/main/LICENSE)。使用或分发时请保留版权声明和许可文本。

第三方组件、字幕、歌词和游戏资源的权利归各自权利人所有，不在本项目的 MIT 授权范围内。整合包中的许可与署名文件请一并保留。
