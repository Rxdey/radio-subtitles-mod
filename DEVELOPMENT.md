# 构建与诊断

[返回安装说明](README.md)

## 主插件和字幕表

需要 Windows、PowerShell 7、Visual Studio 2022 Build Tools 的 x64 C++ 工具链、Windows SDK、CMake、.NET Framework 4.8 和 sqlite3.exe。首次构建会下载固定版本的 stb_vorbis、MinHook、libcurl 和 nlohmann/json 并校验 SHA-256，依赖缓存放在 `build/deps/`。开发版和发行版的编译文件分别写入 `build/dev/` 和 `build/release/`。

构建在输出目录生成 `RadioManager/`。打包后程序位于 `mods/self-radio/RadioManager/`，配置读写位置为上一级 `self-radio/`。旧版启动器根目录下的工具仍会查找 `mods/self-radio/`，独立构建则回退到程序目录下的 `self-radio/`。桌面工具用系统自带的 .NET Framework C# 编译器和 WPF，试听 DLL 与插件共用请求、解码和音频输出代码。运行 `-Check` 可验证频道、手柄按下沿、桌面配置读写与 UI 渲染。另可在 `build/dev` 运行 `node ../../tests/network-proxy.mjs` 验证本机 HTTP 代理、发现页代理回退、重连、播放列表与 ICY 元数据。`RadioManager.exe --probe` 在当前工作目录下使用临时配置，联网搜索、收藏并静音播放真实频道。测试打包可通过 `-Release -PackageDir <绝对路径>` 指定独立输出位置。

从 [LocalizationPlus 发布页](https://github.com/liusihang/Veyra-LocalizationPlus/releases/tag/localizationplus-db-2026.12.7) 下载并解压 Radio 和 Music 数据包。默认在项目目录的同级目录查找这两个文件。

```text
LocalizationPlus-Database-Radio-2026.12.7/GameSub/radio/subtitles.zh-Hans.sqlite
LocalizationPlus-Database-Music-2026.12.7/GameSub/music/subtitles.zh-Hans.sqlite
```

数据包放在其他位置时，可用 `-SubtitleDb` 和 `-MusicDb` 指定对应的 SQLite 文件。构建只读查询这两个库和各自目录下可选的 `tracks.sqlite`，将字幕与可用的歌名、演唱者、节目名和集数合并到 当前构建目录下的 `radio-subtitles.tsv`。仓库里的 `data/spoken-track-map.tsv` 只存音轨映射和节目类型。`@title` 保存节目原文标题，`@source` 保存双语行原文，`@raw` 保存中文模式无需重复展示的原文。更新插件时应同时更新两份 TSV。

## 警员与空警回复

下载 [LocalizationPlus 警用无线电工作表](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/raw/refs/heads/main/worksheets/translation-kit.police_unified.zip)，将 ZIP 原样放到 `build/veyra-sample/translation-kit.police_unified.zip`，或通过 `-PoliceKit` 指定 ZIP 路径。构建使用 Node.js 和 Windows 自带的 `tar.exe` 流式读取工作表，将匹配的中文译文与 `source_text` 原文输出到当前构建目录下的 `police-replies.tsv`。

生成器用 `audio_<bank>_<stream>` 关联录音，要求唯一匹配、字幕从零开始，且结束时间与采样时长相差不超过 1 毫秒。重复、缺失、时长异常或标为 `Central/heli dispatch` 的条目保留摘要。运行时按相同编号和时长查表，角色仍由原有规则判定。更换旧版插件后需完整重启游戏，让驻留的音频模块加载新版事件接口。

译文来自 [LocalizationPlus 社区](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/main/LICENSE-TRANSLATIONS.md)。分发时请保留表头的署名和 CC BY-SA 4.0 声明，第三方原始内容不在该许可范围内。

## 编译和打包

首次编译还需 Node.js 和 [SixNG](https://github.com/holdmysocks/SixNG)（本地使用 v0.48.0）生成警用录音指纹。将 `sixng.exe` 加入 PATH，在项目根目录执行以下命令。用实际路径替换示例，`$game` 是包含 `audio.rpf` 的目录，`$work` 是索引工作目录。已有对应版本的 v3 音频索引时可跳过 SixNG 命令。

```powershell
$game = 'D:\Games\GTA6'
$work = 'D:\SixNG-work'
sixng.exe audio audio --game $game --work $work --limit 1
.\build.ps1 -Check -Game $game -AudioIndex (Join-Path $work 'index\audio_audio.json.gz') -Release
```

脚本只读访问游戏音频包。相同游戏版本可复用 `build/police-radio-diagnostics/` 内的指纹缓存，后续执行 `.\build.ps1 -Check -Release` 即可。从 v0.2.0 的旧指纹缓存升级，或修改音频来源、空警词条前缀、指纹生成规则后需重新传入 `-Game` 和 `-AudioIndex`。

`-Check` 运行测试。`-Release` 关闭开发诊断并调用 `package.ps1`，生成 `dist/radio-subtitles-v<版本号>.zip` 及 `.sha256` 文件。版本号以仓库根目录的 `VERSION` 为准，加载提示和安装包共用该版本。发行包仅含插件、资源、说明和许可文件。构建不读取启动器目录，也不会修改游戏安装。

## 开发诊断

**GitHub 发行包禁用警用采样和原生音源诊断。** 旧配置中的诊断开关不会生效，警用字幕仍可正常使用。

开发者可省略 `-Release` 单独构建开发版。开发版默认不录制警用诊断样本。临时排查时，在 `[Diagnostics]` 下设置 `PoliceCapture=true` 并重载配置，保持字幕总开关和警用字幕开启。通缉自动采样包含前约 10 秒和结束后约 12 秒的指纹，也可以按 Ctrl+Shift+F4 手动采样 120 秒。详细日志写入 `mods/ViceHook.log`，可能占用较多空间，排查后请关闭。

### 解码与混音观察

仅开发版开启 `PoliceCapture` 后自动运行。升级时完整重启游戏。无需按采样键。插件对照游戏的 XApu 指令与返回结果，导入不兼容时跳过增强采样。混音观察复用自电台原生混音回调，需要已启用自电台并使用游戏原生输出。无需切到自电台。

- 开发版在普通调度任务的更新回调里读取语音实例。`[PoliceVoice]` 用 `line + task + bound` 在本次会话中关联任务。`outer` 为任务返回值，`state` 为实例内部状态，`owner` 和 `extra` 是关联对象的匿名标记。只记录变化，未回调的中间状态可能缺失。
- `[PoliceRoute]` 记录调度案件和命令参数。仅当 `linked=1` 且案件 ID 非负时进行比较。`[PolicePlayer]` 记录玩家默认案件槽的活跃 ID 和包含非活跃案件的查询结果。-1 表示无案件，-2 表示未知。报告取任务开始前 1500 毫秒内最近的同会话玩家记录。案件不同或缺少记录都不能证明静音。
- `transition5` 记录观察到实例转入状态 5 的时间，附带原始 `flags` 和 `clockValue`。`subtitleMinusStage5Ms` 为字幕进入显示队列的时间减去该转换时间，负值代表字幕更早。状态 5 是否对应出声仍待验证。双声道同时尝试平面和交错布局，不以最终音量过滤字幕。
- `ending` 记录结束请求参数 `reason`，仅在 `finished` 时将 `result` 当作实测结束结果。未确认、对象复用、超时或采样丢失不能推断静音。状态和结果的含义仍待实测，字幕触发逻辑保持不变。
- 日志中 `[PoliceAudio]` 的 `source=officer` 跟踪已命中录音的确认包，包含地面警员和空警。`source=candidate` 在任务开始后的 0、250、650、1250、2000 毫秒分段采集，至 2600 毫秒结束，每段最多 4 条流。最多同时观察 4 条调度。`nearbySeq` 和 `ageMs` 表示参考任务与相对时间，`windows` 大于 1 表示多任务重叠。候选可能属于音乐、路人或其他声音。
- `queued`、`decoded`、`slotMatch` 分别记录提交后、游戏取回结果、混音槽匹配时的毫秒计数。后两项为 0 表示未观察到。只比较左声道短片段的精确波形指纹，不保存 PCM。重采样、增益变化、采样窗口和槽位复用都会影响结果，不能据此断定是否可听。
- `signature=1` 且 `scans=0` 表示没有观察到有效混音槽。用 `node diagnostics/review-police-trace.mjs "路径/ViceHook.log"` 分开统计警员与调度候选，排查前请保留本轮日志。

### 翻译回放

诊断期间未识别的调度文本按原文去重写入 `mods/dispatch-missing.tsv`，最多一万条。编辑此文件不会改变游戏译文。完成 `-Check` 构建后，可用 `.\build\dev\check-police.exe 'D:\Games\Larp\mods\ViceHook.log'` 回放日志检查翻译。原生混音排查可在面板中手动开启「原生音源诊断」。

## 调度与录音回放

在仓库根目录运行以下命令。第二个参数为 SixNG 导出的语法文件，最后一个参数为新建的报告文件。只看概要时可省略后两个参数。

```powershell
node diagnostics/review-police-trace.mjs 'D:\Games\Vodka\mods\ViceHook.log' build/dispatch-grammar/dispatch/dispatch.json build/review.json
```

- 调度任务按会话、行号、任务标记和时间配对。`unstarted` 记录已经绑定但没有观察到启动的任务。`expired` 表示正文缓存到期，`reused` 表示同一对象收到新的初始化，旧日志或截断日志可能显示 `unobserved`。这些状态都无法证明最终是否出声。
- 解码指纹和调度文本各自计数。`nextDispatch` 只列出四秒内的下一条调度作为核对线索，不合并发言。`source=officer` 是录音通道，`role=air` 表示空警。
- 诊断样本只存包指纹及时间等元数据。已知指纹有独立额度，同一未知样本十秒内去重。`duplicates` 与 `rateLimited` 分别记录重复和限流次数，不代表丢失的字幕数。
- 新增空警观察报告时同时检查 `data/air-reports-zh-hans.inc` 的前缀与中文摘要。实时识别要求同一解码流内至少两个不同包命中，不能仅按语音库分组推断是无线电。
