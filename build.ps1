# Builds ViceAndreas.asi (32-bit) with zig (pip package "ziglang") and installs it.
param([switch]$NoInstall)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$out  = Join-Path $root 'build'
New-Item -ItemType Directory -Force $out | Out-Null
$src = Get-ChildItem (Join-Path $root 'src') -Filter *.cpp | ForEach-Object { $_.FullName }
$dll = Join-Path $out 'ViceAndreas.asi'
$zargs = @('-m','ziglang','c++','-target','x86-windows-gnu','-shared','-O2','-std=c++17',
          '-fno-exceptions','-fno-rtti','-Wall','-Wno-unused-function',
          '-o', $dll) + $src + @('-luser32','-lkernel32')
$ErrorActionPreference = 'Continue'
& python @zargs 2>&1 | ForEach-Object { "$_" }
$ErrorActionPreference = 'Stop'
if ($LASTEXITCODE -ne 0) { throw "build falhou" }
Write-Host "build OK: $dll ($((Get-Item $dll).Length) bytes)"
if (-not $NoInstall) {
    $dst = Join-Path $root '..\modloader\ViceAndreas'
    New-Item -ItemType Directory -Force $dst | Out-Null
    Copy-Item $dll $dst -Force
    $ini = Join-Path $dst 'ViceAndreas.ini'
    if (-not (Test-Path $ini)) { Copy-Item (Join-Path $root 'dist\ViceAndreas.ini') $ini }
    Copy-Item (Join-Path $root 'dist\data') $dst -Recurse -Force   # data overrides (pedstats.dat)
    Write-Host "instalado em $dst"
}
