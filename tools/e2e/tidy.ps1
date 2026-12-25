# Deletes the pictures of old end-to-end runs (a run leaves some 300 MB of .bmp behind). run.ps1 calls it after each run.
#   tidy.ps1 [-Keep 5] [-WhatIf]
# In every worktree of this repository the newest -Keep runs in mod\build\e2e stay whole; the older ones lose their .bmp
# files and keep verdict, logs and measurements. Folders not named like a run (yyyyMMdd_HHmmss) are left alone.
[CmdletBinding(SupportsShouldProcess)]
param(
    [ValidateRange(1, 1000)][int]$Keep = 5,
    [string[]]$Root
)
$ErrorActionPreference = 'Stop'
if (-not $Root) {
    $here = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
    $Root = @(& git -C $here worktree list --porcelain | Where-Object { $_ -like 'worktree *' } | ForEach-Object { $_.Substring(9) })
    if (-not $Root) { $Root = @($here) }
}
$count = 0
$bytes = 0
foreach ($r in $Root) {
    $runs = Join-Path $r 'mod\build\e2e'
    if (-not (Test-Path -LiteralPath $runs)) { continue }
    $old = Get-ChildItem -LiteralPath $runs -Directory | Where-Object { $_.Name -match '^\d{8}_\d{6}$' } |
        Sort-Object Name -Descending | Select-Object -Skip $Keep
    foreach ($run in $old) {
        foreach ($f in Get-ChildItem -LiteralPath $run.FullName -Recurse -File | Where-Object { $_.Extension -eq '.bmp' }) {
            if ($PSCmdlet.ShouldProcess($f.FullName, 'delete')) { Remove-Item -LiteralPath $f.FullName -Force }
            $count++
            $bytes += $f.Length
        }
    }
}
$what = if ($WhatIfPreference) { 'would go' } else { 'deleted' }
Write-Host ('old runs'' pictures: {0} {1}, {2:N1} GB' -f $count, $what, ($bytes / 1GB))
