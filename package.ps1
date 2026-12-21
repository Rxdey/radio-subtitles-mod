# 使用明确的文件清单，避免把玩家配置、歌曲缓存及其他模组带入发行包。
param([string]$OutputDir)
$ErrorActionPreference = 'Stop'
$build = Join-Path $PSScriptRoot 'build/release'
$dist = $OutputDir ? $OutputDir : (Join-Path $PSScriptRoot 'dist')
$files = [ordered]@{
    'mods/self-radio/RadioManager/RadioManager.exe' = Join-Path $build 'RadioManager/RadioManager.exe'
    'mods/self-radio/RadioManager/RadioPreview.dll' = Join-Path $build 'RadioManager/RadioPreview.dll'
    'mods/self-radio/radio-network.md' = Join-Path $PSScriptRoot 'docs/network-radio.md'
    'mods/radio-subtitles.asi' = Join-Path $build 'radio-subtitles.asi'
    'mods/self-radio/police-replies.tsv' = Join-Path $build 'police-replies.tsv'
    'mods/self-radio/radio-subtitles.tsv' = Join-Path $build 'radio-subtitles.tsv'
    'mods/self-radio/radio-subtitles-licenses.txt' = Join-Path $build 'radio-subtitles-licenses.txt'
    'mods/self-radio/default-logo.png' = Join-Path $build 'self-radio/logo.png'
    'mods/self-radio/radio-subtitles-LICENSE.txt' = Join-Path $PSScriptRoot 'LICENSE'
    'mods/self-radio/radio-subtitles-README.md' = Join-Path $PSScriptRoot 'README.md'
}
foreach ($source in $files.Values) {
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) { throw "Missing package file: $source" }
}
$binary = [System.Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($files['mods/radio-subtitles.asi']))
if (!$binary.Contains('radioSubtitlesCaptureDisabledV1') -or $binary.Contains('Probe station=') -or $binary.Contains('active subtitle %d')) {
    throw 'Refusing to package a development build. Run build.ps1 -Release.'
}
$version = (Get-Content -LiteralPath (Join-Path $PSScriptRoot 'VERSION') -Raw).Trim()
if ($version -notmatch '^\d+\.\d+\.\d+$' -or !$binary.Contains("Radio Subtitles v$version ")) {
    throw 'Version mismatch. Rebuild with build.ps1 -Release.'
}
New-Item -ItemType Directory -Path $dist -Force | Out-Null
$dest = Join-Path $dist "radio-subtitles-v$version.zip"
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
    $digest = (Get-FileHash -LiteralPath $dest -Algorithm SHA256).Hash.ToLowerInvariant()
    Set-Content -LiteralPath "$dest.sha256" -Value "$digest  $([IO.Path]::GetFileName($dest))" -Encoding ASCII
    Write-Output "Packaged $dest"
} finally {
    if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp -ErrorAction Stop }
}
