param([Parameter(Mandatory)][string]$OutputDir, [switch]$Check)
$ErrorActionPreference = 'Stop'
$fx = "$env:windir\Microsoft.NET\Framework64\v4.0.30319"
$refs = @('PresentationCore','PresentationFramework','WindowsBase') | ForEach-Object { "/r:$fx\WPF\$_.dll" }
$exe = Join-Path $OutputDir 'RadioManager.exe'
$files = (Get-ChildItem $PSScriptRoot -Filter *.cs).FullName
& "$fx\csc.exe" /nologo /target:winexe /platform:x64 /optimize+ /codepage:65001 /warnaserror+ @refs /r:System.Xaml.dll /r:System.Web.Extensions.dll /r:System.Windows.Forms.dll "/resource:$PSScriptRoot\window.xaml,window.xaml" "/out:$exe" @files
if ($LASTEXITCODE) { throw 'RadioManager build failed' }
if ($Check) {
    $testDir = Join-Path (Split-Path $OutputDir) 'manager-test'
    New-Item -ItemType Directory -Force $testDir | Out-Null
    $proc = Start-Process -FilePath $exe -ArgumentList '--check' -WorkingDirectory $testDir -WindowStyle Hidden -PassThru -Wait
    if ($proc.ExitCode) { throw (Get-Content "$testDir/check.txt" -Raw) }
    Get-Content "$testDir/check.txt"
}
