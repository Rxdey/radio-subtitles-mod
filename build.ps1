[CmdletBinding()]
param(
    [string]$SubtitleDb = (Join-Path $PSScriptRoot '..\LocalizationPlus-Database-Radio-2026.12.7\GameSub\radio\subtitles.zh-Hans.sqlite'),
    [string]$MusicDb = (Join-Path $PSScriptRoot '..\LocalizationPlus-Database-Music-2026.12.7\GameSub\music\subtitles.zh-Hans.sqlite'),
    [string]$PoliceKit = (Join-Path $PSScriptRoot 'build/veyra-sample/translation-kit.police_unified.zip'),
    [string]$Game,
    [string]$AudioIndex,
    [string]$PackageDir,
    [switch]$Release,
    [switch]$Check
)

$ErrorActionPreference = 'Stop'
$buildRoot = Join-Path $PSScriptRoot 'build'
# 开发版与发行版各用独立目录，避免测试覆盖待发布的插件。
$buildDir = Join-Path $buildRoot ($Release ? 'release' : 'dev')
$depsDir = Join-Path $buildRoot 'deps'
New-Item -ItemType Directory -Path $buildDir, $depsDir -Force | Out-Null
$sourceDir = Join-Path $PSScriptRoot 'src'
$policeDir = Join-Path $PSScriptRoot 'diagnostics'
$refDir = Join-Path $buildRoot 'police-radio-diagnostics'
$reference = Join-Path $refDir 'police-radio-reference.inc'
if ($Game -or $AudioIndex) {
    if (!$Game -or !$AudioIndex) { throw 'Specify both -Game and -AudioIndex.' }
    New-Item -ItemType Directory -Force -Path $refDir | Out-Null
    & node "$policeDir/make-police-radio-reference.mjs" $AudioIndex (Join-Path $Game 'audio.rpf') $reference
    if ($LASTEXITCODE) { throw 'Could not build police radio references.' }
}
if (!(Test-Path -LiteralPath $reference -PathType Leaf)) {
    throw 'First build needs -Game and -AudioIndex to generate police radio fingerprints. See DEVELOPMENT.md.'
}
if ((Get-Content -LiteralPath $reference -TotalCount 1) -notlike '// Police reference v2.*') {
    throw 'Outdated police fingerprints. Rebuild once with -Game and -AudioIndex. See DEVELOPMENT.md.'
}
if (!(Test-Path -LiteralPath $PoliceKit -PathType Leaf)) {
    throw 'Missing police translation worksheet. Download the ZIP or specify -PoliceKit. See DEVELOPMENT.md.'
}
& node "$policeDir/make-police-replies.mjs" $reference $PoliceKit (Join-Path $buildDir 'police-replies.tsv')
if ($LASTEXITCODE) { throw 'Police reply generation failed.' }
$policeSources = @('police-radio-probe','police-audio','police-capture','dispatch-text-probe','dispatch-playback','dispatch-voice') |
    ForEach-Object { Join-Path $policeDir "$_.cpp" }
$vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere -PathType Leaf)) {
    throw 'Visual Studio Build Tools and the x64 C++ tools are required.'
}
$visualStudio = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $visualStudio) {
    throw 'Visual Studio x64 C++ tools were not found.'
}
$vcvars = Join-Path $visualStudio 'VC\Auxiliary\Build\vcvars64.bat'
$loadEnvironment = 'call "{0}" >nul && set' -f $vcvars
$compilerEnvironment = & "$env:SystemRoot\System32\cmd.exe" /d /c $loadEnvironment
if ($LASTEXITCODE -ne 0) {
    throw 'Could not load the MSVC x64 environment.'
}
foreach ($line in $compilerEnvironment) {
    if ($line -match '^(Path|INCLUDE|LIB|LIBPATH)=(.*)$') {
        [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
    }
}

function Export-SubtitleRows {
    param([string]$Database, [string]$SourceQuery)

    if (-not (Test-Path -LiteralPath $Database -PathType Leaf)) {
        throw "Subtitle database not found: $Database"
    }

    $query = @"
WITH selected(track_hash, a, b, zh, src, is_lyric, kind) AS (
    $SourceQuery
), normalized AS (
    SELECT track_hash,
           CAST(ROUND(a * 1000) AS INTEGER) AS start_ms,
           CAST(ROUND(b * 1000) AS INTEGER) AS end_ms,
           is_lyric, kind,
           trim(replace(replace(replace(zh, char(9), ' '), char(10), ' '), char(13), ' ')) AS text,
           trim(replace(replace(replace(src, char(9), ' '), char(10), ' '), char(13), ' ')) AS original
    FROM selected
)
SELECT track_hash, start_ms, end_ms,
       (CASE WHEN is_lyric AND substr(text, -1) <> char(9834) THEN text || ' ' || char(9834) ELSE text END)
       || CASE WHEN length(original) > 0 AND original <> text
                       AND NOT (substr(original, 1, 1) = '[' AND substr(original, -1) = ']')
                       AND NOT (substr(text, 1, 1) = '[' AND substr(text, -1) = ']')
               THEN char(9) || '@source' || char(9) || original
               WHEN length(original)>0 THEN char(9) || '@raw' || char(9) || original ELSE '' END
       || CASE WHEN kind <> '' THEN char(9) || kind ELSE '' END
FROM normalized
WHERE length(text) > 0
ORDER BY track_hash, start_ms, end_ms, text;
"@
    # 通过标准输入传入节目映射，避免大批量哈希超出 Windows 命令行长度限制。
    $rows = @($query | & $sqlite -readonly -batch -bail -noheader -tabs $Database)
    if ($LASTEXITCODE -ne 0 -or $rows.Count -eq 0) {
        throw "Could not extract subtitle rows from: $Database"
    }
    $rows
}

function Export-TrackMetadata {
    param([string]$SubtitleDatabase, [string]$SourceQuery)

    $subtitleDirectory = Split-Path -Parent (Resolve-Path -LiteralPath $SubtitleDatabase).Path
    $database = Join-Path $subtitleDirectory 'tracks.sqlite'
    if (-not (Test-Path -LiteralPath $database -PathType Leaf)) {
        Write-Warning "Track names unavailable without $database"
        return
    }

    $query = @"
WITH selected(track_hash, title, description, is_instrumental) AS (
    $SourceQuery
)
SELECT '@track', track_hash,
       trim(replace(replace(replace(title, char(9), ' '), char(10), ' '), char(13), ' ')),
       trim(replace(replace(replace(coalesce(description, ''), char(9), ' '), char(10), ' '), char(13), ' '))
       || CASE WHEN is_instrumental THEN char(9) || '@instrumental' ELSE '' END
FROM selected
WHERE length(trim(title)) > 0
ORDER BY track_hash;
"@
    $rows = @($query | & $sqlite -readonly -batch -bail -noheader -tabs $database)
    if ($LASTEXITCODE -ne 0) {
        throw "Could not export track names from: $database"
    }
    $rows
}

$sqlite = (Get-Command sqlite3.exe).Source
$spokenMapPath = Join-Path $PSScriptRoot 'data\spoken-track-map.tsv'
if (-not (Test-Path -LiteralPath $spokenMapPath -PathType Leaf)) {
    throw "Spoken track map not found: $spokenMapPath"
}
$spokenMap = @(Import-Csv -LiteralPath $spokenMapPath -Delimiter "`t" -Encoding utf8)
if ($spokenMap.Count -eq 0) {
    throw "Spoken track map is empty: $spokenMapPath"
}
$spokenHashes = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
$spokenValues = foreach ($entry in $spokenMap) {
    if ($entry.track_hash -cnotmatch '^0x(?!00000000)[0-9A-F]{8}$' -or
        $entry.audio_id -cnotmatch '^audio_[0-9a-f]+_[0-9a-f]{8}_[0-9a-f]{8}$') {
        throw "Invalid spoken track mapping in $spokenMapPath"
    }
    if (-not $spokenHashes.Add($entry.track_hash)) {
        throw "Duplicate spoken track hash: $($entry.track_hash)"
    }
    if ($entry.kind -and $entry.kind -cnotmatch '^(radio|podcast)$') {
        throw "Invalid spoken track kind: $($entry.kind)"
    }
    $kind = if ($entry.kind -eq 'podcast') { '@podcast' } else { '' }
    "('$($entry.track_hash)', '$($entry.audio_id)', '$kind')"
}
$spokenSource = @"
WITH mapping(track_hash, audio_id, kind) AS (VALUES $($spokenValues -join ', '))
SELECT mapping.track_hash, cue.a, cue.b, cue.zh, cue.src, 0, mapping.kind
FROM mapping
JOIN subtitle_cue AS cue ON cue.audio_id = mapping.audio_id
"@

# 歌曲的 audio_id 本身就是游戏音轨哈希，保留前导零和纯数字的十六进制值。
$musicSource = @'
SELECT '0x' || upper(audio_id), a, b, zh, src,
       length(trim(src)) > 0 AND NOT (substr(trim(src), 1, 1) = '[' AND substr(trim(src), -1) = ']'),
       '@music'
FROM subtitle_cue
WHERE length(audio_id) = 8 AND audio_id NOT GLOB '*[^0-9A-Fa-f]*' AND audio_id <> '00000000'
'@

$spokenMetadataSource = @"
WITH mapping(track_hash, audio_id, kind) AS (VALUES $($spokenValues -join ', ')), programs AS (
    SELECT mapping.track_hash,
           coalesce(nullif(json_extract(info, '$.official_program_names.zh-Hans'), ''),
                    json_extract(info, '$.refs[0].program')) AS name,
           coalesce(nullif(json_extract(info, '$.official_titles.zh-Hans'), ''),
                    json_extract(info, '$.display_title')) AS episode_title,
           json_extract(info, '$.episode_number') AS episode_number,
           json_extract(info, '$.part_number') AS part_number
    FROM mapping
    JOIN tracks ON tracks.id = mapping.audio_id
)
SELECT track_hash, name,
       CASE
           WHEN episode_title <> name THEN episode_title
           WHEN episode_number IS NOT NULL THEN char(31532) || ' ' || episode_number || ' ' || char(38598)
               || CASE WHEN part_number IS NOT NULL
                       THEN ' ' || char(183) || ' ' || char(31532) || ' ' || part_number || ' ' || char(27573)
                       ELSE '' END
       END, 0
FROM programs
"@
# 英文界面使用节目原名，集数缺少标题时直接显示编号。
$originalPrograms = @"
WITH mapping(track_hash, audio_id, kind) AS (VALUES $($spokenValues -join ', '))
SELECT mapping.track_hash,
       coalesce(nullif(json_extract(info,'$.official_program_names.en'),''),json_extract(info,'$.refs[0].program'),'Radio'),
       coalesce(nullif(json_extract(info,'$.official_titles.en'),''),nullif(json_extract(info,'$.display_title'),''),
                'Episode ' || json_extract(info,'$.episode_number')), 0
FROM mapping JOIN tracks ON tracks.id=mapping.audio_id
"@
$musicMetadataSource = @'
SELECT '0x' || upper(id),
       coalesce(nullif(json_extract(info, '$.display_title'), ''), json_extract(info, '$.title')),
       json_extract(info, '$.artist'),
       json_extract(info, '$.instrumental') = 1
FROM tracks
WHERE length(id) = 8 AND id NOT GLOB '*[^0-9A-Fa-f]*' AND id <> '00000000'
'@

$previousEncoding = [Console]::OutputEncoding
try {
    # SQLite 输出按 UTF-8 读取，避免简中文本经过 Windows 默认代码页。
    [Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
    $spokenRows = @(Export-SubtitleRows -Database $SubtitleDb -SourceQuery $spokenSource)
    # 仅处理原版歌词原文列里已知的中文音效标注，保留非英语歌词和中文主行。
    $annotations = @{
        '（喘' = '[Breathing]'; '声）' = '[Breathing]'
        '(女声持续吟唱)' = '[Female vocals]'; '(女声吟唱延续)' = '[Female vocals continue]'
        "(男声主歌段，发音含'bona'等)" = '[Male verse]'; "(主歌段，含'bona'类发音)" = '[Verse]'
        '(主歌延续)' = '[Verse continues]'; '(主歌后半)' = '[Second half of verse]'
        '(女声呼应与男声钩句)' = '[Female response and male hook]'; '(钩句与呼应)' = '[Hook and response]'
        '(尾声吟唱段)' = '[Outro vocals]'; '(尾声延续)' = '[Outro continues]'
        '[非语言人声采样]' = '[Vocal sample]'; '[非语言人声采样重复]' = '[Repeated vocal sample]'
        'La啦 la啦啦。' = 'La la la la la.'
    }
    $musicRows = @(foreach ($row in (Export-SubtitleRows -Database $MusicDb -SourceQuery $musicSource)) {
        if ($row -match '@(source|raw)\t[^\t]*[一-龥]') {
            $cols = $row.Split("`t")
            $source = $cols[5]
            if ($annotations.ContainsKey($source)) { $source = $annotations[$source] }
            $cols[5] = $source.Replace('[消音]', '[bleep]').Replace('(女声呼应段)', '[Female response]')
            $row = $cols -join "`t"
        }
        $row
    })
    $originalRows = @(Export-TrackMetadata -SubtitleDatabase $SubtitleDb -SourceQuery $originalPrograms |
        ForEach-Object { $_ -replace '^@track', '@title' })
    $metadata = @(Export-TrackMetadata -SubtitleDatabase $SubtitleDb -SourceQuery $spokenMetadataSource) +
                @(Export-TrackMetadata -SubtitleDatabase $MusicDb -SourceQuery $musicMetadataSource)
} finally {
    [Console]::OutputEncoding = $previousEncoding
}

$missingSpokenHashes = [System.Collections.Generic.HashSet[string]]::new($spokenHashes, $spokenHashes.Comparer)
foreach ($row in $spokenRows) {
    [void]$missingSpokenHashes.Remove($row.Substring(0, 10))
}
if ($missingSpokenHashes.Count -gt 0) {
    throw "No subtitle rows for mapped spoken tracks: $($missingSpokenHashes -join ', ')"
}
foreach ($row in $musicRows) {
    if ($spokenHashes.Contains($row.Substring(0, 10))) {
        throw "Music and spoken subtitles share a track hash: $($row.Substring(0, 10))"
    }
}

$logoDir = Join-Path $buildDir 'self-radio'
New-Item -ItemType Directory -Path $logoDir -Force | Out-Null
& (Join-Path $PSScriptRoot 'build-logo.ps1') -OutputPath (Join-Path $logoDir 'logo.png')
$trackPath = Join-Path $buildDir 'radio-subtitles.tsv'
$subtitleRows = $spokenRows + $musicRows
$catalogHashes = [System.Collections.Generic.HashSet[string]]::new($spokenHashes, $spokenHashes.Comparer)
foreach ($row in $musicRows) {
    [void]$catalogHashes.Add($row.Substring(0, 10))
}
# 纯音乐只显示标签，允许单独导出没有正文的音轨元数据。
$metadataRows = @($metadata | Where-Object {
    $catalogHashes.Contains($_.Substring(7, 10)) -or $_.EndsWith("`t@instrumental")
})
Set-Content -LiteralPath $trackPath -Encoding utf8NoBOM -Value ($metadataRows + $originalRows + $subtitleRows)

# 将第三方源码固定到已核对的版本，首次构建下载，之后直接复用本地副本。
function Get-BuildSource([string]$Name, [string]$Uri, [string]$Digest) {
    $target = Join-Path $depsDir $Name
    if (!(Test-Path -LiteralPath $target) -or (Get-FileHash -LiteralPath $target).Hash -ne $Digest) {
        Invoke-WebRequest -Uri $Uri -OutFile "$target.partial" -TimeoutSec 90
        if ((Get-FileHash -LiteralPath "$target.partial").Hash -ne $Digest) {
            throw "Dependency checksum mismatch: $Name"
        }
        Move-Item -LiteralPath "$target.partial" -Destination $target -Force
    }
}

Get-BuildSource 'curl-8.20.0.tar.xz' 'https://curl.se/download/curl-8.20.0.tar.xz' '63FE2DC148BA0CEAE89922EF838F7E5C946272C2E78B7C59FAB4B79D3CE2B896'
Get-BuildSource 'json.hpp' 'https://raw.githubusercontent.com/nlohmann/json/v3.12.0/single_include/nlohmann/json.hpp' 'AAF127C04CB31C406E5B04A63F1AE89369FCCDE6D8FA7CDDA1ED4F32DFC5DE63'
Get-BuildSource 'json-license.txt' 'https://raw.githubusercontent.com/nlohmann/json/v3.12.0/LICENSE.MIT' '46A65CFFD1EA955132D95A8DD921640714A8D6B537D2E4E482D31145AE95B603'
$curlDir = Join-Path $depsDir 'curl-8.20.0'
$curlBuild = "$curlDir/out"
$curlLib = "$curlBuild/lib/libcurl.lib"
if (!(Test-Path $curlLib)) {
    & tar.exe -xf "$depsDir/curl-8.20.0.tar.xz" -C $depsDir
    if ($LASTEXITCODE) { throw 'Cannot unpack curl' }
    $cmake = Join-Path $visualStudio 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
    if (!(Test-Path $cmake)) { $cmake = (Get-Command cmake.exe).Source }
    & $cmake -S $curlDir -B $curlBuild -G 'NMake Makefiles' -DCMAKE_BUILD_TYPE=Release -DCURL_STATIC_CRT=ON -DBUILD_SHARED_LIBS=OFF -DBUILD_CURL_EXE=OFF -DBUILD_TESTING=OFF -DBUILD_EXAMPLES=OFF -DHTTP_ONLY=ON -DCURL_USE_SCHANNEL=ON -DCURL_USE_LIBPSL=OFF -DCURL_ZLIB=OFF -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF -DUSE_NGHTTP2=OFF -DCURL_DISABLE_LDAP=ON -DCURL_DISABLE_LDAPS=ON
    if ($LASTEXITCODE) { throw 'Cannot configure curl' }
    & $cmake --build $curlBuild --target libcurl_static
    if ($LASTEXITCODE -or !(Test-Path $curlLib)) { throw 'Cannot build curl' }
}
Get-BuildSource 'stb_vorbis.c' 'https://raw.githubusercontent.com/nothings/stb/033efa1bcb750136ac98e997d53833b758e0089b/stb_vorbis.c' '97A8FEBC738E6A29FAFC8D8BC557C7F17AD3DB7BA6544485F59395CC6008B764'
# dr_flac 0.13.4
Get-BuildSource 'dr_flac.h' 'https://raw.githubusercontent.com/mackron/dr_libs/806ee9ada8ca9827b22f76827f739c290f37ba48/dr_flac.h' 'B8078EEB5D523502EB7964508CD7EC8450BC79D383BEC90AA17FD9E2FEFD9C24'
# dr_mp3 0.7.4
Get-BuildSource 'dr_mp3.h' 'https://raw.githubusercontent.com/mackron/dr_libs/aec2dd20667f54acfdb66031217df6d240f56c52/dr_mp3.h' 'F5C8020EEEBB79877184432EFDD2651F24869F5BB8F379D45450FD0AED1EE915'
Get-BuildSource 'minhook-v1.3.4.zip' 'https://codeload.github.com/TsudaKageyu/minhook/zip/refs/tags/v1.3.4' '172708123DAA0C98D20D3A980B16A50BE14AF243DC95DEE6F79C24193AD010E4'
$hookDir = Join-Path $buildDir 'minhook-1.3.4'
Expand-Archive -LiteralPath (Join-Path $depsDir 'minhook-v1.3.4.zip') -DestinationPath $buildDir -Force
Copy-Item -LiteralPath "$hookDir/LICENSE.txt" -Destination "$buildDir/radio-subtitles-licenses.txt" -Force
$localSources = @('station-volumes','network-catalog','network-decoder','network-http','network-title','network-hls','network-stream','broadcast-player','radio-controls','self-radio', 'radio-settings', 'local-audio', 'mixer-stream', 'native-frame', 'native-mixer', 'local-lyrics', 'music-library', 'local-runtime', 'settings-panel', 'menu-input', 'menu-actions', 'hotkeys', 'settings-hud', 'music-folder', 'radio-probe', 'station-wheel', 'station-labels', 'radio-logo', 'wheel-logo') |
    ForEach-Object { Join-Path $sourceDir "$_.cpp" }
$localLibs = @('user32.lib','gdi32.lib','comctl32.lib','shell32.lib','ole32.lib','propsys.lib','uuid.lib',
    'winsqlite3.lib','mfplat.lib','mfreadwrite.lib','mfuuid.lib','mf.lib','xaudio2.lib','psapi.lib','windowscodecs.lib','d2d1.lib','dwrite.lib')

foreach ($license in "$curlDir/COPYING", "$depsDir/json-license.txt") {
    Add-Content "$buildDir/radio-subtitles-licenses.txt" ("`n" + (Get-Content $license -Raw)) -Encoding utf8
}
$localLibs += @($curlLib,'ws2_32.lib','crypt32.lib','wldap32.lib','normaliz.lib','secur32.lib','bcrypt.lib','advapi32.lib','winhttp.lib','iphlpapi.lib','xinput.lib')
$version = (Get-Content -LiteralPath (Join-Path $PSScriptRoot 'VERSION') -Raw).Trim()
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw "Invalid VERSION: $version" }
Set-Content -LiteralPath (Join-Path $buildDir 'radio-version.h') -Encoding ASCII -Value ('#define RADIO_VERSION "' + $version + '"')
$common = @("/I$curlDir/include", '/DCURL_STATICLIB', "/I$buildDir", "/I$depsDir", "/I$hookDir/include", '/MP', '/nologo', '/std:c++20', '/utf-8', '/EHsc', '/W4', '/WX', '/O2', '/MT', '/DWIN32_LEAN_AND_MEAN', '/DNOMINMAX')
# 打包时固定关闭采样，旧配置中的诊断开关不能启用发行版采样。
if ($Release) {
    $common += '/DRADIO_PUBLIC_BUILD'
    $localSources = $localSources | Where-Object { (Split-Path $_ -Leaf) -ne 'radio-probe.cpp' }
}
Push-Location -LiteralPath $buildDir
try {
    & lib.exe /nologo /machine:x64 "/def:$sourceDir\vicehook.def" /out:ViceHook.lib
    if ($LASTEXITCODE -ne 0) { throw 'Could not generate ViceHook.lib.' }

    & cl.exe /nologo /c /O2 /MT /W0 /D_CRT_SECURE_NO_WARNINGS "$depsDir/stb_vorbis.c" "$hookDir/src/buffer.c" "$hookDir/src/hook.c" "$hookDir/src/trampoline.c" "$hookDir/src/hde/hde64.c"
    if ($LASTEXITCODE) { throw 'Cannot compile the Vorbis decoder or station dependencies.' }
    & cl.exe @common /LD "/I$sourceDir" "/I$refDir" @policeSources @localSources stb_vorbis.obj buffer.obj hook.obj trampoline.obj hde64.obj @localLibs "$sourceDir\plugin.cpp" "$sourceDir\subtitle-overlay.cpp" "$sourceDir\subtitle-window.cpp" "$sourceDir\radio-state.cpp" "$sourceDir\subtitle-track.cpp" "$sourceDir\police-subtitles.cpp" "$sourceDir\police-replies.cpp" "$sourceDir\dispatch-grammar.cpp" "$sourceDir\dispatch-localization.cpp" "$sourceDir\dispatch-missing.cpp" ViceHook.lib /link /out:radio-subtitles.asi /incremental:no
    if ($LASTEXITCODE -ne 0) { throw 'Mod build failed.' }

    $streamObjects = @('station-volumes.obj','network-catalog.obj','network-stream.obj','network-http.obj','network-title.obj','network-hls.obj','network-decoder.obj','local-audio.obj','standalone-radio.obj','stb_vorbis.obj')
    & cl.exe @common /DRADIO_STANDALONE /c "$sourceDir/self-radio.cpp" /Fostandalone-radio.obj
    if ($LASTEXITCODE) { throw 'Standalone radio compilation failed' }
    $manager = Join-Path $buildDir 'RadioManager'
    New-Item -ItemType Directory -Force $manager | Out-Null
    & cl.exe @common /LD "/I$sourceDir" "$PSScriptRoot/tools/radio-manager/preview.cpp" @streamObjects @localLibs /link "/out:$manager/RadioPreview.dll" /implib:RadioPreview.lib
    if ($LASTEXITCODE) { throw 'Preview compilation failed' }
    Copy-Item 'radio-subtitles-licenses.txt' $manager -Force
    & "$PSScriptRoot/tools/radio-manager/build.ps1" -OutputDir $manager -Check:$Check
    if ($Check) {
        & cl.exe @common "/I$sourceDir" "$PSScriptRoot\tests\check-network.cpp" @streamObjects @localLibs /Fe:check-network.exe
        if ($LASTEXITCODE) { throw 'Network test build failed.' }
        & .\check-network.exe
        if ($LASTEXITCODE) { throw 'Network verification failed.' }
        & cl.exe @common "/I$sourceDir" "$PSScriptRoot\tests\check-subtitles.cpp" "$sourceDir\subtitle-track.cpp" /Fe:check-subtitles.exe
        if ($LASTEXITCODE -ne 0) { throw 'Subtitle verification build failed.' }
        & .\check-subtitles.exe $trackPath
        if ($LASTEXITCODE -ne 0) { throw 'Subtitle verification failed.' }
        & cl.exe @common "/I$sourceDir" "$PSScriptRoot\tests\check-hotkeys.cpp" hotkeys.obj /Fe:check-hotkeys.exe
        if ($LASTEXITCODE) { throw 'Hotkey verification build failed.' }
        & .\check-hotkeys.exe
        if ($LASTEXITCODE) { throw 'Hotkey verification failed.' }
        & cl.exe @common "/I$sourceDir" "$PSScriptRoot\tests\check-menu-input.cpp" menu-input.obj user32.lib comctl32.lib psapi.lib /Fe:check-menu-input.exe
        if ($LASTEXITCODE) { throw 'Menu input verification build failed.' }
        & .\check-menu-input.exe
        if ($LASTEXITCODE) { throw 'Menu input verification failed.' }
        & cl.exe @common "/I$sourceDir" "$PSScriptRoot\tests\check-layout.cpp" subtitle-overlay.obj dwrite.lib user32.lib /Fe:check-layout.exe
        if ($LASTEXITCODE) { throw 'Subtitle layout verification build failed.' }
        & .\check-layout.exe
        if ($LASTEXITCODE) { throw 'Subtitle layout verification failed.' }
        & cl.exe @common "/I$sourceDir" "$PSScriptRoot\tests\check-mixer.cpp" mixer-stream.obj local-audio.obj self-radio.obj stb_vorbis.obj @localLibs /Fe:check-mixer.exe
        if ($LASTEXITCODE) { throw 'Mixer verification build failed.' }
        & .\check-mixer.exe
        if ($LASTEXITCODE) { throw 'Mixer verification failed.' }
        & cl.exe @common "/I$sourceDir" "/I$policeDir" "$PSScriptRoot/tests/check-police-audio.cpp" "$policeDir/police-audio.cpp" "$policeDir/dispatch-voice.cpp" /Fe:check-police-audio.exe
        if ($LASTEXITCODE) { throw 'Police audio diagnostic test build failed.' }
        & .\check-police-audio.exe
        if ($LASTEXITCODE) { throw 'Police audio diagnostic verification failed.' }
        & .\check-police-audio.exe --unsupported
        if ($LASTEXITCODE) { throw 'Police audio fallback verification failed.' }
        & node "$policeDir/review-police-trace.mjs"
        if ($LASTEXITCODE) { throw 'Police trace analysis verification failed.' }
        & cl.exe @common "/I$sourceDir" "$PSScriptRoot\tests\check-native.cpp" station-wheel.obj radio-logo.obj radio-settings.obj hotkeys.obj native-frame.obj mixer-stream.obj local-audio.obj self-radio.obj stb_vorbis.obj @localLibs /Fe:check-native.exe
        if ($LASTEXITCODE) { throw 'Native audio verification build failed.' }
        & .\check-native.exe
        if ($LASTEXITCODE) { throw 'Native audio verification failed.' }
        & cl.exe @common "/I$sourceDir" "/I$PSScriptRoot/diagnostics" "$PSScriptRoot/tests/check-police.cpp" "$PSScriptRoot/diagnostics/police-capture.cpp" dispatch-localization.obj dispatch-grammar.obj dispatch-missing.obj police-subtitles.obj police-replies.obj /Fe:check-police.exe
        if ($LASTEXITCODE) { throw 'Police subtitle verification build failed.' }
        & .\check-police.exe
        if ($LASTEXITCODE) { throw 'Police subtitle verification failed.' }
        & .\check-police.exe --reference $reference
        if ($LASTEXITCODE) { throw 'Police clip caption verification failed.' }
        $exports = & dumpbin.exe /exports .\radio-subtitles.asi
        if ($LASTEXITCODE) { throw 'Cannot inspect exports.' }
        foreach ($name in 'configurePoliceRadioV1','readPoliceRadioEventsV2','readPoliceDispatchEventsV2','reportPoliceRadioWanted') {
            if (!($exports -match "\b$name\b")) { throw "Missing integrated police radio export: $name" }
        }
        & dumpbin.exe /headers /dependents .\radio-subtitles.asi |
            Select-String -Pattern 'machine \(x64\)|ViceHook\.dll|KERNEL32\.dll'
        if ($LASTEXITCODE -ne 0) { throw 'Could not inspect the plugin imports.' }
    }
} finally {
    Pop-Location
}

if ($Release) {
    & (Join-Path $PSScriptRoot 'package.ps1') -OutputDir $PackageDir
}

Write-Output "Built $(Join-Path $buildDir 'radio-subtitles.asi') with $($musicRows.Count) music cues and $($spokenRows.Count) spoken cues across $($spokenHashes.Count) spoken tracks."
