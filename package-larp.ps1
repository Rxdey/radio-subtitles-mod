# 使用明确的文件清单，避免把玩家配置、歌曲缓存及其他模组带入发行包。
param([Parameter(Mandatory)][string]$ViceHookRoot)
$ErrorActionPreference = 'Stop'
$build = Join-Path $PSScriptRoot 'build'
$files = [ordered]@{
    'bin/xinput1_4.dll' = Join-Path $ViceHookRoot 'bin/xinput1_4.dll'
    'mods/ViceHook.dll' = Join-Path $ViceHookRoot 'mods/ViceHook.dll'
    'mods/radio-subtitles.asi' = Join-Path $build 'radio-subtitles.asi'
    'mods/police-replies.tsv' = Join-Path $build 'police-replies.tsv'
    'mods/radio-subtitles.tsv' = Join-Path $build 'radio-subtitles.tsv'
    'mods/radio-subtitles-licenses.txt' = Join-Path $build 'radio-subtitles-licenses.txt'
    'mods/self-radio/default-logo.png' = Join-Path $build 'self-radio/logo.png'
    'ViceHook-LICENSE.txt' = Join-Path $PSScriptRoot 'third-party/vicehook/LICENSE'
    'ViceHook-NOTICE.md' = Join-Path $PSScriptRoot 'third-party/vicehook/NOTICE.md'
    'radio-subtitles-LICENSE.txt' = Join-Path $PSScriptRoot 'LICENSE'
    'radio-subtitles-README.md' = Join-Path $PSScriptRoot 'README.md'
}
foreach ($source in $files.Values) {
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) { throw "Missing package file: $source" }
}
$binary = [System.Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($files['mods/radio-subtitles.asi']))
if (!$binary.Contains('radioSubtitlesCaptureDisabledV1') -or $binary.Contains('Probe station=') -or $binary.Contains('active subtitle %d')) {
    throw 'Refusing to package a development build. Run build.ps1 -ViceHookRoot with the Larp directory.'
}
$dest = Join-Path $build 'radio-subtitles-v0.2.0-larp.zip'
$temp = "$dest.$([guid]::NewGuid()).tmp"
try {
    $zip = [System.IO.Compression.ZipFile]::Open($temp, 'Create')
    try {
        foreach ($entry in $files.GetEnumerator()) {
            $null = [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $entry.Value, $entry.Key)
        }
    } finally {
        $zip.Dispose()
    }
    [System.IO.File]::Move($temp, $dest, $true)
    Write-Output "Packaged $dest"
} finally {
    if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp -ErrorAction Stop }
}
