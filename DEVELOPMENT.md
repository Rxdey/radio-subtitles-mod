# 构建与诊断

[返回安装说明](README.md)

## 主插件和字幕表

需要 Windows、PowerShell 7、Visual Studio 2022 Build Tools 的 x64 C++ 工具链、Windows SDK 和 sqlite3.exe。首次构建会下载固定版本的 stb_vorbis 和 MinHook 并校验 SHA-256，依赖缓存放在 `build` 目录。

从 [LocalizationPlus 发布页](https://github.com/liusihang/Veyra-LocalizationPlus/releases/tag/localizationplus-db-2026.12.7) 下载并解压 Radio 和 Music 数据包。默认在项目目录的同级目录查找这两个文件。

```text
LocalizationPlus-Database-Radio-2026.12.7/GameSub/radio/subtitles.zh-Hans.sqlite
LocalizationPlus-Database-Music-2026.12.7/GameSub/music/subtitles.zh-Hans.sqlite
```

数据包放在其他位置时，可用 `-SubtitleDb` 和 `-MusicDb` 指定对应的 SQLite 文件。构建只读查询这两个库和各自目录下可选的 `tracks.sqlite`，将字幕与可用的歌名、演唱者、节目名和集数合并到 `build/radio-subtitles.tsv`。仓库里的 `data/spoken-track-map.tsv` 只存音轨映射和节目类型。

## 编译和打包

首次编译还需 Node.js 和 [SixNG](https://github.com/holdmysocks/SixNG)（本地使用 v0.48.0）生成警用录音指纹。将 `sixng.exe` 加入 PATH，在项目根目录执行以下命令。用实际路径替换示例，`$game` 是包含 `audio.rpf` 的目录，`$work` 是索引工作目录。已有对应版本的 v3 音频索引时可跳过 SixNG 命令。

```powershell
$game = 'D:\Games\GTA6'
$work = 'D:\SixNG-work'
sixng.exe audio audio --game $game --work $work --limit 1
.\build.ps1 -Check -Game $game -AudioIndex (Join-Path $work 'index\audio_audio.json.gz') -ViceHookRoot 'D:\Games\Larp'
```

脚本只读访问游戏音频包。相同游戏版本可复用 `build/police-radio-diagnostics/` 内的指纹缓存，后续执行 `.\build.ps1 -Check -ViceHookRoot 'D:\Games\Larp'` 即可。从 v0.2.0 的旧指纹缓存升级，或修改音频来源、空警词条前缀、指纹生成规则后需重新传入 `-Game` 和 `-AudioIndex`。

`-Check` 运行测试。`-ViceHookRoot` 从已有的 Larp 安装中读取兼容的 `bin/xinput1_4.dll` 和 `mods/ViceHook.dll`，生成 `build/radio-subtitles-v0.2.0-larp.zip`。省略此参数只构建开发版主插件及资源。Vodka 测试时只更新插件和资源，已有的 ViceHook 与加载器保持原样。脚本不会写入游戏目录。

## 开发诊断

**GitHub 发行包禁用警用采样和原生音源诊断。** 旧配置中的诊断开关不会生效，警用字幕仍可正常使用。

开发者可省略 `-ViceHookRoot` 单独构建开发版。开发版默认不录制警用诊断样本。临时排查时，在 `[Diagnostics]` 下设置 `PoliceCapture=true` 并重载配置，保持字幕总开关和警用字幕开启。通缉自动采样包含前约 10 秒和结束后约 12 秒的指纹，也可以按 Ctrl+Shift+F4 手动采样 120 秒。详细日志写入 `mods/ViceHook.log`，可能占用较多空间，排查后请关闭。

诊断期间未识别的调度文本按原文去重写入 `mods/dispatch-missing.tsv`，最多一万条。编辑此文件不会改变游戏译文。完成 `-Check` 构建后，可用 `.\build\check-police.exe 'D:\Games\Larp\mods\ViceHook.log'` 回放日志检查翻译。原生混音排查可在面板中手动开启「原生音源诊断」。

## 调度与录音回放

在仓库根目录运行以下命令。第二个参数为 SixNG 导出的语法文件，最后一个参数为新建的报告文件。只看概要时可省略后两个参数。

```powershell
node diagnostics/review-police-trace.mjs 'D:\Games\Vodka\mods\ViceHook.log' build/dispatch-grammar/dispatch/dispatch.json build/review.json
```

- 调度任务按会话、行号、任务标记和时间配对。`unstarted` 记录已经绑定但没有观察到启动的任务。`expired` 表示正文缓存到期，`reused` 表示同一对象收到新的初始化，旧日志或截断日志可能显示 `unobserved`。这些状态都无法证明最终是否出声。
- 解码指纹和调度文本各自计数。`nextDispatch` 只列出四秒内的下一条调度作为核对线索，不合并发言。`source=officer` 是录音通道，`role=air` 表示空警。
- 诊断样本只存包指纹及时间等元数据。已知指纹有独立额度，同一未知样本十秒内去重。`duplicates` 与 `rateLimited` 分别记录重复和限流次数，不代表丢失的字幕数。
- 新增空警观察报告时同时检查 `data/air-reports-zh-hans.inc` 的前缀与中文摘要。实时识别要求同一解码流内至少两个不同包命中，不能仅按语音库分组推断是无线电。
