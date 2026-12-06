# Builds the release zip: build\ViceAndreas-<version>.zip
# Contains only our own files (ASI, ini, icon, pedstats override, generator scripts).
# Nothing derived from Rockstar files goes in: players generate those with gerar_extras.bat.
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
& (Join-Path $root 'build.ps1') -NoInstall
$ver = (Select-String -Path (Join-Path $root 'src\va.h') -Pattern 'VA_VERSION "([^"]+)"').Matches[0].Groups[1].Value
$name = "ViceAndreas-$ver"
$stage = Join-Path $root "build\release\$name"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
$mod = Join-Path $stage 'modloader\ViceAndreas'
$fer = Join-Path $mod 'ferramentas'
New-Item -ItemType Directory -Force (Join-Path $fer 'kit'), (Join-Path $fer 'anim') | Out-Null

Copy-Item (Join-Path $root 'build\ViceAndreas.asi') $mod
Copy-Item (Join-Path $root 'dist\ViceAndreas.ini') $mod
Copy-Item (Join-Path $root 'dist\data') $mod -Recurse
Copy-Item (Join-Path $root 'dist\icone.vatxd') $mod
Copy-Item (Join-Path $root 'tools\gerar_extras.py'), (Join-Path $root 'tools\gerar_extras.bat') $fer
foreach ($f in 'cars', 'fit', 'gen', 'geom', 'img', 'kit', 'preview', 'rw') { Copy-Item (Join-Path $root "tools\kit\$f.py") (Join-Path $fer 'kit') }
foreach ($f in 'ifp', 'sa_to_vc') { Copy-Item (Join-Path $root "tools\anim\$f.py") (Join-Path $fer 'anim') }
Copy-Item (Join-Path $root 'dist\LEIA-ME.txt') $stage
Copy-Item (Join-Path $root 'LICENSE') $stage

# guard: nothing derived from game files may be in the package
$bad = Get-ChildItem $stage -Recurse -File | Where-Object { $_.Extension -in '.vaifp', '.vadff', '.dff', '.txd', '.ifp', '.img', '.b', '.va', '.log' -or $_.Name -in 'encaixe.dat', 'va_anims_root.txt', 'pecas.vatxd' }
if ($bad) { throw "arquivo proibido no pacote: $($bad.FullName -join ', ')" }

$zip = Join-Path $root "build\$name.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip
Write-Host "pacote: $zip"
Get-ChildItem $stage -Recurse -File | ForEach-Object { '  ' + $_.FullName.Substring($stage.Length + 1) }
