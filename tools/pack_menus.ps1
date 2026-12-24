# The menus' depth maps as a release's attachment:
#   powershell -File tools\pack_menus.ps1 -Game <the game's folder> -Version v13.0
# packs what the mod reads of <game>\mw4vr_menu (mod\src\lab.cpp) into release\MW4VR-menus-<version>.zip: for each
# screen that has a depth map its look (<name>_sig.ppm, _siga.ppm, _sigm.pgm), its title (_sigt.pgm, tools\menu_titles.py), its depth maps (<name>_<stage>.pgm,
# _a.pgm, _k.pgm), the picture of its writing where there is one (_w.bmp), and the pointer's picture (pointer.bmp).
# Left out: the screens' dumps (<name>_s<stage>.bmp), the looks of screens without a map, and every folder.
# The files are made from the game's own art: they are not in the repository, the pipeline does not have them -
# the zip is uploaded by hand (gh release upload <tag> <zip>). The setup installs it when it lies beside the package.
param(
    [Parameter(Mandatory)][string]$Game,
    [Parameter(Mandatory)][string]$Version
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$src = Join-Path $Game 'mw4vr_menu'
$maps = @(Get-ChildItem $src -File -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '^([0-9a-f]{16})_([0-9]|a)\.pgm$' })
if (-not $maps.Count) { throw "no depth maps in $src" }
$names = @($maps | ForEach-Object { $_.Name.Substring(0, 16) } | Sort-Object -Unique)
$files = @(Get-ChildItem $src -File | Where-Object {
        ($_.Name -match '^([0-9a-f]{16})_(sig\.ppm|siga\.ppm|sigm\.pgm|sigt\.pgm|[0-9]\.pgm|a\.pgm|k\.pgm|w\.bmp)$' -and $names -contains $Matches[1]) -or
        $_.Name -eq 'pointer.bmp'
    })
$out = Join-Path $root 'release'
New-Item -ItemType Directory -Force $out | Out-Null
$zip = Join-Path $out "MW4VR-menus-$Version.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path $files.FullName -DestinationPath $zip -CompressionLevel Optimal
'{0} screens, {1} files, {2:N0} MB -> {3} ({4:N0} MB)' -f $names.Count, $files.Count, (($files | Measure-Object Length -Sum).Sum / 1MB), $zip, ((Get-Item $zip).Length / 1MB)
