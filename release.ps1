# Builds the release zip: build\ViceAndreas-<version>.zip
# Everything in it is ours: the ASI, the ini, the icon, the pedstats override, and the
# animations and parts library generated right here by our own scripts
# (tools\anim\autor.py, tools\kit\biblioteca.py). MANIFESTO.txt lists every file with
# its SHA-256 and where it comes from. No file of any game goes in.
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$py = if ($env:VA_PYTHON) { $env:VA_PYTHON } else { 'python' }
& (Join-Path $root 'build.ps1') -NoInstall
$ver = (Select-String -Path (Join-Path $root 'src\va.h') -Pattern 'VA_VERSION "([^"]+)"').Matches[0].Groups[1].Value
$name = "ViceAndreas-$ver"
$stage = Join-Path $root "build\release\$name"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
$mod = Join-Path $stage 'modloader\ViceAndreas'
New-Item -ItemType Directory -Force (Join-Path $mod 'pecas') | Out-Null

Copy-Item (Join-Path $root 'build\ViceAndreas.asi') $mod
Copy-Item (Join-Path $root 'dist\ViceAndreas.ini') $mod
Copy-Item (Join-Path $root 'dist\data') $mod -Recurse
Copy-Item (Join-Path $root 'dist\icone.vatxd') $mod
Copy-Item (Join-Path $root 'dist\LEIA-ME.txt') $stage
Copy-Item (Join-Path $root 'LICENSE') $stage

# generated now, straight into the package
$env:VA_MOD = $mod
try {
    & $py -B (Join-Path $root 'tools\anim\autor.py')
    if ($LASTEXITCODE -ne 0) { throw 'autor.py falhou' }
    & $py -B (Join-Path $root 'tools\kit\biblioteca.py') --out (Join-Path $mod 'pecas\pecas.vadff')
    if ($LASTEXITCODE -ne 0) { throw 'biblioteca.py falhou' }
} finally { Remove-Item Env:VA_MOD }

# origin of every file allowed in the package; anything else stops the release
$origin = [ordered]@{
    'LEIA-ME.txt'                                   = 'dist\LEIA-ME.txt'
    'LICENSE'                                       = 'LICENSE'
    'modloader\ViceAndreas\ViceAndreas.asi'         = 'compilado de src\*.cpp (build.ps1)'
    'modloader\ViceAndreas\ViceAndreas.ini'         = 'dist\ViceAndreas.ini'
    'modloader\ViceAndreas\icone.vatxd'             = 'dist\icone.vatxd (tools\icone.py)'
    'modloader\ViceAndreas\data\pedstats.dat'       = 'dist\data\pedstats.dat'
    'modloader\ViceAndreas\va_anims.vaifp'          = 'gerado por tools\anim\autor.py (poses-chave escritas no script; do player.dff do jogo instalado le so o tamanho e a orientacao de repouso dos ossos)'
    'modloader\ViceAndreas\va_anims_root.txt'       = 'gerado por tools\anim\autor.py'
    'modloader\ViceAndreas\pecas\pecas.vadff'       = 'gerado por tools\kit\biblioteca.py (geometria modelada no script)'
}
$files = Get-ChildItem $stage -Recurse -File
$bad = $files | Where-Object { -not $origin.Contains($_.FullName.Substring($stage.Length + 1)) }
if ($bad) { throw "arquivo sem origem conhecida no pacote: $($bad.FullName -join ', ')" }
$missing = $origin.Keys | Where-Object { -not (Test-Path (Join-Path $stage $_)) }
if ($missing) { throw "faltou no pacote: $($missing -join ', ')" }

$lines = @("Vice Andreas $ver - manifesto do pacote", '',
           'Todos os arquivos abaixo sao do proprio projeto (codigo e scripts em',
           'https://github.com/e-fiuza/GTA_ViceAndreas). Nenhum arquivo de jogo esta incluido.', '')
foreach ($k in $origin.Keys) {
    $h = (Get-FileHash (Join-Path $stage $k) -Algorithm SHA256).Hash.ToLower()
    $lines += "$k"
    $lines += "    sha256 $h"
    $lines += "    origem: $($origin[$k])"
}
Set-Content (Join-Path $stage 'MANIFESTO.txt') $lines -Encoding ascii

$zip = Join-Path $root "build\$name.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip
Write-Host "pacote: $zip"
Get-ChildItem $stage -Recurse -File | ForEach-Object { '  ' + $_.FullName.Substring($stage.Length + 1) }
