[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string]$Game,
    [Parameter(Mandatory)]
    [string]$AudioIndex
)

$ErrorActionPreference = 'Stop'
# 兼容旧的构建入口。捕获模块现已随主插件一起编译。
$repo = Split-Path -Parent $PSScriptRoot
& (Join-Path $repo 'build.ps1') -Game $Game -AudioIndex $AudioIndex -Check
Get-Item -LiteralPath (Join-Path $repo 'build/dev/radio-subtitles.asi')
