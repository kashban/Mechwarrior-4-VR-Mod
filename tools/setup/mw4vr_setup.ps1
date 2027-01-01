# MW4VR setup: a window that puts the mod into the game's folder, sets MW4Engine's settings, installs the trees
# and - for owners of MechWarrior 5: Mercenaries - exports and converts its cockpits.
# Started by MW4VR_Setup.cmd from the unpacked package (beside the folders game, cockpit_tools, trees).
#   -NoGui: only the functions (for tests):  . .\mw4vr_setup.ps1 -NoGui
param([switch]$NoGui)
$ErrorActionPreference = 'Stop'
$script:Pkg = $PSScriptRoot
$script:LogFile = Join-Path $env:TEMP 'mw4vr_setup.log'
$script:Say = { param($t) Write-Host $t }
# the builds of MW4Engine DX11 MW4VR is tested with, by the time stamp in mw4hook.dll's PE header
$KnownHooks = @{
    [uint32]0x6b06a117 = 'v1.0.8'                           # build 20261125_d0cbae4
    [uint32]0x6b25838f = 'the build of 18 December 2026'    # interface 1, extended (docs/mw4hook_api_20261218.md)
    [uint32]0x6b342e79 = 'v1.0.9'                           # build 20261230_6c8fbb3, the same interface: the one to have
}
$HookV108 = [uint32]0x6b06a117
$HookKeys = [ordered]@{ antihack = '0'; fov = '130'; vsync = '0'; taa = '0'; mode = 'windowed'; resolution = '1300x1300' }
# On the monitor, without a headset ([vr] enabled=2): a screen's field of view - at 100 degrees and 16:9 all of a
# cockpit's monitors are in the picture. The window, its size and vsync are the player's own.
$HookKeysMonitor = [ordered]@{ antihack = '0'; fov = '100'; taa = '0' }
$HookKeysOwn = @('vsync', 'mode', 'resolution')

function Say([string]$t) {
    Add-Content -Path $script:LogFile -Value ("{0}  {1}" -f (Get-Date -Format 'HH:mm:ss'), $t) -Encoding UTF8
    & $script:Say $t
}

# mw4hook.dll's build: the time stamp in its PE header; 0: not a DLL
function Get-HookStamp([string]$Game) {
    $p = Join-Path $Game 'mw4hook.dll'
    $fs = [IO.File]::Open($p, 'Open', 'Read', 'ReadWrite')
    try {
        $b = New-Object byte[] 4096
        [void]$fs.Read($b, 0, 4096)
    } finally { $fs.Close() }
    $pe = [BitConverter]::ToInt32($b, 0x3c)
    if ($pe -lt 0 -or $pe -gt 4000) { return [uint32]0 }
    return [BitConverter]::ToUInt32($b, $pe + 8)
}

# 'ok' / 'old' / 'api' / 'other' / 'none': is MW4Engine DX11 there, and is it a build MW4VR is tested with ($KnownHooks)?
# 'old': v1.0.8, whose interface lacks what came after it - MW4VR works with it, v1.0.9 is better;
# 'api': another build that has the interface MW4VR draws through (v1.0.8 brought it) - a later one, then;
# 'other': a build without it, older than v1.0.8.
function Get-HookState([string]$Game) {
    $p = Join-Path $Game 'mw4hook.dll'
    if (-not (Test-Path $p)) { return 'none' }
    $stamp = Get-HookStamp $Game
    if ($stamp -eq 0) { return 'other' }
    if ($stamp -eq $HookV108) { return 'old' }
    if ($KnownHooks.ContainsKey($stamp)) { return 'ok' }
    # the interface's entry, by its name among the file's exports
    try {
        if ([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($p)).Contains('MW4Hook_GetApi')) { return 'api' }
    } catch { [void]$_ }
    return 'other'
}

function Test-Game([string]$Game) { return ($Game -and (Test-Path (Join-Path $Game 'MW4Mercs.exe'))) }

# copies a file; one that is there and differs is kept beside it as <name>.before_mw4vr (once)
function Copy-Kept([string]$From, [string]$To) {
    if (Test-Path $To) {
        if ((Get-FileHash $From).Hash -eq (Get-FileHash $To).Hash) { Clear-WebMark $To; return }
        $keep = "$To.before_mw4vr"
        if (-not (Test-Path $keep)) { Copy-Item $To $keep }
    }
    Copy-Item $From $To -Force
    Clear-WebMark $To
}

# A package unpacked from a downloaded zip carries Windows' "from the internet" mark on every file, and a copy
# takes it along: the start script then asks "publisher could not be verified" at every start. The files the
# player has just had installed lose the mark.
function Clear-WebMark([string]$File) {
    try { Unblock-File -LiteralPath $File -ErrorAction Stop } catch { Write-Verbose "passed over: $($_.Exception.Message)" }
}

# 'v11.38' from a d3d11.dll of MW4VR's ('' = the file is not there or not MW4VR's)
function Get-ModVersion([string]$Dll) {
    if (-not (Test-Path $Dll)) { return '' }
    $fs = [IO.File]::Open($Dll, 'Open', 'Read', 'ReadWrite')
    try {
        $b = New-Object byte[] $fs.Length
        [void]$fs.Read($b, 0, $b.Length)
    } finally { $fs.Close() }
    $m = [regex]::Match([Text.Encoding]::GetEncoding(28591).GetString($b), 'MW4VR (v\d+\.\d+)')
    if ($m.Success) { return $m.Groups[1].Value }
    return ''
}

# What the setup put there, by file: <game>\mw4vr_setup_state.txt, lines "name=hash". A settings file that is still
# as the setup left it is not the player's work, so a later package's newer one may take its place.
function Read-State([string]$Game) {
    $s = @{}
    $p = Join-Path $Game 'mw4vr_setup_state.txt'
    if (Test-Path $p) { foreach ($l in Get-Content $p) { $i = $l.LastIndexOf('='); if ($i -gt 0) { $s[$l.Substring(0, $i)] = $l.Substring($i + 1) } } }
    return $s
}
function Write-State([string]$Game, $State) {
    $lines = @($State.Keys | Sort-Object | ForEach-Object { "$_=$($State[$_])" })
    Set-Content -Path (Join-Path $Game 'mw4vr_setup_state.txt') -Value $lines -Encoding Default
}
# a default settings file: 'new' (was not there), 'updated' (was as the setup left it, the package's is newer),
# 'same', or 'kept' (the player changed it)
function Update-Default([string]$From, [string]$To, [string]$Key, $State) {
    $h = (Get-FileHash $From).Hash
    if (-not (Test-Path $To)) { Copy-Item $From $To; $State[$Key] = $h; return 'new' }
    $have = (Get-FileHash $To).Hash
    if ($have -eq $h) { $State[$Key] = $h; return 'same' }
    if ($State[$Key] -and $State[$Key] -eq $have) { Copy-Item $From $To -Force; $State[$Key] = $h; return 'updated' }
    return 'kept'
}

# keys the package's mw4vr.ini has and the player's has not are added to the player's (with the comment lines
# above them), at the end of their section; nothing of the player's is changed. -> the keys added
function Merge-Ini([string]$From, [string]$To) {
    $enc = [Text.Encoding]::Default
    $new = [IO.File]::ReadAllLines($From, $enc)
    $old = New-Object Collections.Generic.List[string]
    $old.AddRange([IO.File]::ReadAllLines($To, $enc))
    $have = @{}; $sec = ''
    foreach ($l in $old) {
        if ($l -match '^\s*\[(.+?)\]') { $sec = $Matches[1].ToLower() }
        elseif ($l -match '^\s*([^;=\s][^=]*?)\s*=') { $have["$sec|$($Matches[1].ToLower())"] = 1 }
    }
    $added = @(); $sec = ''; $note = @()
    foreach ($l in $new) {
        if ($l -match '^\s*\[(.+?)\]') { $sec = $Matches[1].ToLower(); $note = @(); continue }
        if ($l -match '^\s*;') { $note += $l; continue }
        if ($l -match '^\s*([^;=\s][^=]*?)\s*=') {
            $k = $Matches[1]
            if (-not $have["$sec|$($k.ToLower())"]) {
                # where the section ends in the player's file (no such section: a new one at the end)
                $at = -1; $in = $false
                for ($i = 0; $i -lt $old.Count; $i++) {
                    if ($old[$i] -match '^\s*\[(.+?)\]') {
                        if ($in) { $at = $i; break }
                        $in = ($Matches[1].ToLower() -eq $sec)
                    }
                }
                if (-not $in) { $old.Add("[$sec]"); $at = $old.Count }
                elseif ($at -lt 0) { $at = $old.Count }
                while ($at -gt 0 -and $old[$at - 1].Trim() -eq '') { $at-- }
                $old.InsertRange($at, [string[]](@($note) + $l))
                $have["$sec|$($k.ToLower())"] = 1
                $added += $k
            }
        }
        $note = @()
    }
    if ($added.Count) { [IO.File]::WriteAllLines($To, $old, $enc) }
    return $added
}

# mechs the package's mw4vr_mechs.ini knows by name (model=) and the player's does not are added to the player's
# as new profiles; the player's own profiles stay as they are. -> how many
function Merge-Mech([string]$From, [string]$To) {
    $enc = [Text.Encoding]::Default
    $read = {
        param($p)
        $secs = [ordered]@{}; $cur = $null
        foreach ($l in [IO.File]::ReadAllLines($p, $enc)) {
            if ($l -match '^\s*\[(.+?)\]') { $cur = $Matches[1].ToLower(); $secs[$cur] = New-Object Collections.Generic.List[string] }
            elseif ($cur -and $l.Trim()) { $secs[$cur].Add($l) }
        }
        return $secs
    }
    $model = { param($lines) foreach ($l in $lines) { if ($l -match '^\s*model\s*=\s*(\S+)') { return $Matches[1].ToLower() } }; return '' }
    $new = & $read $From
    $old = & $read $To
    $count = 0
    if ($old.Contains('mechs')) { foreach ($l in $old['mechs']) { if ($l -match '^\s*count\s*=\s*(\d+)') { $count = [int]$Matches[1] } } }
    $known = @{}
    for ($i = 1; $i -le $count; $i++) { if ($old.Contains("mech_$i")) { $m = & $model $old["mech_$i"]; if ($m) { $known[$m] = 1 } } }
    $add = New-Object Collections.Generic.List[string]
    $n = 0
    foreach ($k in $new.Keys) {
        if ($k -notmatch '^mech_\d+$') { continue }
        $m = & $model $new[$k]
        if (-not $m -or $known[$m]) { continue }
        $count++; $n++; $known[$m] = 1
        $add.Add("[mech_$count]")
        $add.AddRange($new[$k])
    }
    if (-not $n) { return 0 }
    $out = New-Object Collections.Generic.List[string]
    $sec = ''; $done = $false
    foreach ($l in [IO.File]::ReadAllLines($To, $enc)) {
        if ($l -match '^\s*\[(.+?)\]') { $sec = $Matches[1].ToLower() }
        if ($sec -eq 'mechs' -and $l -match '^\s*count\s*=') { $out.Add("count=$count"); $done = $true } else { $out.Add($l) }
    }
    if (-not $done) { $out.Insert(0, "count=$count"); $out.Insert(0, '[mechs]') }
    $out.AddRange($add)
    Copy-Item $To "$To.before_update" -Force
    [IO.File]::WriteAllLines($To, $out, $enc)
    return $n
}

# First time and every later one (an update): the program files are replaced, the player's settings never -
# they only get what is new (keys, mechs, cockpit settings the player has not touched).
function Install-Mod([string]$Game, [bool]$Dinput) {
    $src = Join-Path $script:Pkg 'game'
    $was = Get-ModVersion (Join-Path $Game 'd3d11.dll')
    $now = Get-ModVersion (Join-Path $src 'd3d11.dll')
    Copy-Kept (Join-Path $src 'd3d11.dll') (Join-Path $Game 'd3d11.dll')
    if ($Dinput) { Copy-Kept (Join-Path $src 'dinput.dll') (Join-Path $Game 'dinput.dll') }
    foreach ($f in 'mw4vr_cockpit_map.ini', 'mw4vr_start.cmd', 'mw4vr_start.ps1', 'mw4vr_readme.txt', 'mw4vr_settings.cmd', 'mw4vr_settings.ps1', 'mw4vr_benchmark.ps1') {
        Copy-Kept (Join-Path $src $f) (Join-Path $Game $f)
    }
    $state = Read-State $Game
    $ini = Join-Path $Game 'mw4vr.ini'
    if (Test-Path $ini) {
        $keys = @(Merge-Ini (Join-Path $src 'mw4vr.ini') $ini)
        if ($keys.Count) { Say "mw4vr.ini: your settings kept, new ones added: $($keys -join ', ')." }
        else { Say 'mw4vr.ini: your settings kept, nothing new to add.' }
    } else {
        Copy-Item (Join-Path $src 'mw4vr.ini') $ini
    }
    # the package's settings beside the player's: what the settings window's "Defaults" goes back to
    Copy-Item (Join-Path $src 'mw4vr.ini') "$ini.default" -Force
    $mechs = Join-Path $Game 'mw4vr_mechs.ini'
    if (-not (Test-Path $mechs)) { Copy-Item (Join-Path $src 'mw4vr_mechs.ini') $mechs }
    else {
        $m = Merge-Mech (Join-Path $src 'mw4vr_mechs.ini') $mechs
        if ($m) { Say "mw4vr_mechs.ini: $m mechs new (the file as it was: mw4vr_mechs.ini.before_update)." }
    }
    $cp = Join-Path $Game 'mw4vr_cockpits'
    New-Item -ItemType Directory $cp -Force | Out-Null
    $n = @{ new = 0; updated = 0; same = 0; kept = 0 }
    Get-ChildItem (Join-Path $src 'mw4vr_cockpits') -Filter *.ini -ErrorAction SilentlyContinue | ForEach-Object {
        $n[(Update-Default $_.FullName (Join-Path $cp $_.Name) "mw4vr_cockpits\$($_.Name)" $state)]++
    }
    Write-State $Game $state
    $what = if (-not $was) { "MW4VR $now is in the game's folder" } elseif ($was -eq $now) { "MW4VR $now is in the game's folder again" } else { "MW4VR updated: $was -> $now" }
    Say "$what (cockpit settings: $($n.new) new, $($n.updated) updated, $($n.kept) of your own kept)."
}

# What mw4hook.ini is to hold. For the headset: $HookKeys. For the monitor: $HookKeysMonitor, and the window, its
# size and vsync as they were before a setup for the headset changed them ($Before: the lines of
# mw4hook.ini.before_mw4vr; none: they stay as they are).
# $Mode as [vr] enabled has it: 1 the headset, 2 the monitor, 3 by itself - the headset where one is connected,
# else the monitor: the monitor's settings, but vsync=0 - with it the headset got no more pictures than the monitor
# shows - and a window (the headset was tried with a window of 16:9, not with the whole screen).
function Get-HookKey([int]$Mode, [string[]]$Before = @()) {
    if ($Mode -lt 2) { return $HookKeys }
    $keys = [ordered]@{}
    foreach ($k in $HookKeysMonitor.Keys) { $keys[$k] = $HookKeysMonitor[$k] }
    foreach ($k in $HookKeysOwn) {
        foreach ($l in $Before) { if ($l -match "^\s*$k\s*=\s*(\S.*?)\s*$") { $keys[$k] = $Matches[1]; break } }
    }
    if ($Mode -eq 3) { $keys['vsync'] = '0'; $keys['mode'] = 'windowed' }
    return $keys
}

# [vr] enabled in mw4vr.ini: 1 = in the headset, 2 = on the monitor, 3 = by itself. Nothing else of the file is
# changed. -> 'set', 'same' or 'none' (no such file or line)
function Set-PlayMode([string]$Game, [int]$Mode) {
    $p = Join-Path $Game 'mw4vr.ini'
    if (-not (Test-Path $p)) { return 'none' }
    $enc = [Text.Encoding]::Default
    $lines = [IO.File]::ReadAllLines($p, $enc)
    $want = "enabled=$Mode"
    $sec = ''
    for ($i = 0; $i -lt $lines.Count; $i++) {
        if ($lines[$i] -match '^\s*\[(.+?)\]') { $sec = $Matches[1].ToLower(); continue }
        if ($sec -ne 'vr' -or $lines[$i] -notmatch '^\s*enabled\s*=') { continue }
        if ($lines[$i].Trim() -eq $want) { return 'same' }
        # (for the headset only what was set for the monitor goes back: enabled=0, the mod off, is the player's)
        if ($Mode -lt 2 -and $lines[$i] -notmatch '^\s*enabled\s*=\s*[23]\s*$') { return 'same' }
        $lines[$i] = $want
        [IO.File]::WriteAllLines($p, $lines, $enc)
        return 'set'
    }
    return 'none'
}

# the last line of an installation: how the game is started
function Show-Finish {
    if ($cAuto.Checked -and $cMonitor.Checked) { Say 'Finished. Start the game with the shortcut or mw4vr_start.cmd: in the headset if it is connected, else on the monitor.' }
    elseif ($cMonitor.Checked) { Say 'Finished. Start the game as ever (MW4Mercs.exe): no headset is needed.' }
    else { Say 'Finished. Start the game with the shortcut or mw4vr_start.cmd, the headset connected.' }
}

# sets the keys MW4VR needs in mw4hook.ini (the file as it was: mw4hook.ini.before_mw4vr)
function Set-HookIni([string]$Game, [int]$Mode = 1) {
    $p = Join-Path $Game 'mw4hook.ini'
    if (-not (Test-Path $p)) { Say 'mw4hook.ini not found - start the game once with MW4Engine DX11, then run the setup again.'; return $false }
    $lines = @(Get-Content $p)
    $before = if (Test-Path "$p.before_mw4vr") { @(Get-Content "$p.before_mw4vr") } else { @() }
    $keys = Get-HookKey $Mode $before
    $changed = @(); $missing = @()
    foreach ($k in $keys.Keys) {
        $want = "$k=$($keys[$k])"
        $hit = $false
        for ($i = 0; $i -lt $lines.Count; $i++) {
            if ($lines[$i] -match "^\s*$k\s*=") {
                $hit = $true
                if ($lines[$i].Trim() -ne $want) { $changed += "$($lines[$i].Trim()) -> $want"; $lines[$i] = $want }
            }
        }
        if (-not $hit) { $missing += $want }
    }
    if ($changed.Count) {
        if (-not (Test-Path "$p.before_mw4vr")) { Copy-Item $p "$p.before_mw4vr" }
        Set-Content -Path $p -Value $lines -Encoding Default
        Say "mw4hook.ini: $($changed -join '; ')"
    } else { Say 'mw4hook.ini: the settings are right already.' }
    if ($missing.Count) { Say "mw4hook.ini has no line for: $($missing -join ', ') - add them by hand." }
    return $true
}

function Install-Tree([string]$Game) {
    $src = Join-Path $script:Pkg 'trees'
    if (-not (Test-Path (Join-Path $src 'clutter_trees.txt'))) { Say 'This package has no trees.'; return }
    $clutter = Join-Path $Game 'Content\Clutter\clutter.txt'
    if (-not (Test-Path $clutter)) { Say 'Content\Clutter\clutter.txt not found (MW4Engine DX11 with terrain clutter is needed) - trees left out.'; return }
    Copy-Item (Join-Path $src 'Content') $Game -Recurse -Force
    $old = [IO.File]::ReadAllText($clutter, [Text.Encoding]::Default)
    $new = [IO.File]::ReadAllText((Join-Path $src 'clutter_trees.txt'), [Text.Encoding]::Default)
    if (-not (Test-Path "$clutter.before_mw4vr")) { Copy-Item $clutter "$clutter.before_mw4vr" }
    $at = $old.IndexOf('; MW4VR trees')
    if ($at -ge 0) { $old = $old.Substring(0, $at) }
    [IO.File]::WriteAllText($clutter, $old.TrimEnd() + "`r`n`r`n" + $new.Trim() + "`r`n", [Text.Encoding]::Default)
    Say 'The trees are installed (clutter.txt as it was: clutter.txt.before_mw4vr).'
}

# The mechs' own arms (mw4vr_arms\<mech>.mwa): files the mod otherwise makes itself, the first time a mech is seen
# from outside. They come apart from the package (MW4VR-arms.zip): unpacked into the package's folder as
# "arms", or the zip itself beside the package or in it.
function Find-Arm {
    $dir = Join-Path $script:Pkg 'arms'
    if (@(Get-ChildItem $dir -Filter *.mwa -ErrorAction SilentlyContinue).Count) { return $dir }
    foreach ($at in @($script:Pkg, (Split-Path -Parent $script:Pkg))) {
        $zip = Get-ChildItem $at -Filter 'MW4VR-arms*.zip' -ErrorAction SilentlyContinue | Sort-Object Name | Select-Object -Last 1
        if ($zip) { return $zip.FullName }
    }
    return ''
}

function Install-Arm([string]$Game) {
    $src = Find-Arm
    if (-not $src) { Say "No arms beside this package (MW4VR-arms.zip) - the mod reads each mech's the first time you look at it from outside."; return }
    $tmp = ''
    if ($src -like '*.zip') {
        $tmp = Join-Path ([IO.Path]::GetTempPath()) ('mw4vr_arms_' + [Guid]::NewGuid().ToString('N'))
        Expand-Archive $src $tmp
        $src = $tmp
    }
    $to = Join-Path $Game 'mw4vr_arms'
    New-Item -ItemType Directory -Force $to | Out-Null
    $new = 0; $kept = 0
    foreach ($f in Get-ChildItem $src -Filter *.mwa -Recurse) {
        # (a file that is there already is the player's own: read from their game, with their mechs)
        if (Test-Path (Join-Path $to $f.Name)) { $kept++ } else { Copy-Item $f.FullName $to; $new++ }
    }
    if ($tmp) { Remove-Item $tmp -Recurse -Force }
    Say "The mechs' arms: $new installed, $kept there already (left as they are)."
}

# The menus' depth maps (mw4vr_menu\<screen>_*.pgm and the screens' looks): with them the menus are drawn in depth,
# without them flat. They come apart from the package (MW4VR-menus.zip): unpacked into the package's folder
# as "menus", or the zip itself beside the package or in it.
function Find-Menu {
    $dir = Join-Path $script:Pkg 'menus'
    if (@(Get-ChildItem $dir -Filter *_sig.ppm -ErrorAction SilentlyContinue).Count) { return $dir }
    foreach ($at in @($script:Pkg, (Split-Path -Parent $script:Pkg))) {
        $zip = Get-ChildItem $at -Filter 'MW4VR-menus*.zip' -ErrorAction SilentlyContinue | Sort-Object Name | Select-Object -Last 1
        if ($zip) { return $zip.FullName }
    }
    return ''
}

function Install-Menu([string]$Game) {
    $src = Find-Menu
    if (-not $src) { Say 'No depth maps for the menus beside this package (MW4VR-menus.zip) - the menus are shown flat.'; return }
    $tmp = ''
    if ($src -like '*.zip') {
        $tmp = Join-Path ([IO.Path]::GetTempPath()) ('mw4vr_menus_' + [Guid]::NewGuid().ToString('N'))
        Expand-Archive $src $tmp
        $src = $tmp
    }
    $to = Join-Path $Game 'mw4vr_menu'
    New-Item -ItemType Directory -Force $to | Out-Null
    $new = 0; $kept = 0
    foreach ($f in Get-ChildItem $src -File -Recurse | Where-Object { $_.Extension -in '.pgm', '.ppm', '.bmp' }) {
        # (a file that is there already may be the player's own, made for their game)
        if (Test-Path (Join-Path $to $f.Name)) { $kept++ } else { Copy-Item $f.FullName $to; $new++ }
    }
    if ($tmp) { Remove-Item $tmp -Recurse -Force }
    Say "The menus' depth maps: $new files installed, $kept there already (left as they are)."
}

function New-StartShortcut([string]$Game) {
    $sh = New-Object -ComObject WScript.Shell
    $lnk = $sh.CreateShortcut((Join-Path ([Environment]::GetFolderPath('Desktop')) 'MechWarrior 4 VR.lnk'))
    $lnk.TargetPath = Join-Path $Game 'mw4vr_start.cmd'
    $lnk.WorkingDirectory = $Game
    $lnk.IconLocation = (Join-Path $Game 'MW4Mercs.exe') + ',0'
    $lnk.WindowStyle = 7
    $lnk.Save()
    Say 'Shortcut "MechWarrior 4 VR" is on the desktop.'
}

# where MechWarrior 5: Mercenaries keeps its paks ('' = not found): Epic's manifests, Steam's libraries
function Find-Mw5Pak {
    $cand = @()
    $man = Join-Path $env:ProgramData 'Epic\EpicGamesLauncher\Data\Manifests'
    if (Test-Path $man) {
        Get-ChildItem $man -Filter *.item | ForEach-Object {
            try {
                $j = Get-Content $_.FullName -Raw | ConvertFrom-Json
                if ("$($j.DisplayName)" -match 'MechWarrior 5' -and "$($j.DisplayName)" -notmatch 'Clans') { $cand += $j.InstallLocation }
            } catch { Write-Verbose "passed over: $($_.Exception.Message)" }
        }
    }
    try {
        $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -ErrorAction Stop).SteamPath
        $vdf = Join-Path $steam 'steamapps\libraryfolders.vdf'
        $libs = @($steam)
        if (Test-Path $vdf) { $libs += [regex]::Matches((Get-Content $vdf -Raw), '"path"\s+"([^"]+)"') | ForEach-Object { $_.Groups[1].Value -replace '\\\\', '\' } }
        foreach ($l in $libs) { $cand += Join-Path $l 'steamapps\common\MechWarrior 5 Mercenaries' }
    } catch { Write-Verbose "passed over: $($_.Exception.Message)" }
    foreach ($c in $cand) {
        if (-not $c) { continue }
        $p = Join-Path $c 'MW5Mercs\Content\Paks'
        if (Test-Path $p) { return $p }
    }
    return ''
}

# the Python to use: @{Exe; Arg} or $null; $Modules: are numpy and Pillow there?
function Find-Python([ref]$Modules) {
    $Modules.Value = $false
    # (not 'Stop' in here: with it, what a program writes to its error output - Python saying a module is missing -
    # ends the try, and a Python without numpy counted as no Python at all)
    $ErrorActionPreference = 'Continue'
    foreach ($c in @(@('python', ''), @('py', '-3'), @('python3', ''))) {
        # every one of that name on the PATH: the first may be Windows' placeholder that only points to the Store
        # (it answers nothing), a real Python from the Store lies in the same WindowsApps folder and does answer
        foreach ($cmd in @(Get-Command $c[0] -All -CommandType Application -ErrorAction SilentlyContinue)) {
            $a = @(); if ($c[1]) { $a += $c[1] }
            try {
                $v = & $cmd.Source @a -c 'import sys; print(sys.version_info[0])' 2>$null
                if ("$v".Trim() -ne '3') { continue }
                & $cmd.Source @a -c 'import numpy, PIL' 2>$null | Out-Null
                $Modules.Value = ($LASTEXITCODE -eq 0)
                return @{ Exe = $cmd.Source; Arg = $c[1] }
            } catch { Write-Verbose "passed over: $($_.Exception.Message)" }
        }
    }
    return $null
}

# The newest Python 3 the cockpit tools can use: the highest 3.x that numpy AND Pillow have ready-made Windows
# packages for (asked of pypi.org) and that winget offers. The very newest Python is not always it: for a while
# after its release the packages are missing and pip would try - and fail - to build them. -> '3.14', or the
# tried and tested '3.12' when nothing can be asked.
function Get-PythonToInstall {
    $best = '3.12'
    try {
        [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
        $sets = @()
        foreach ($pkg in 'numpy', 'pillow') {
            $j = Invoke-RestMethod -Uri "https://pypi.org/pypi/$pkg/json" -TimeoutSec 15
            $sets += , @($j.urls | ForEach-Object { if ($_.filename -match '-cp3(\d+)-cp3\1-win_amd64\.whl$') { [int]$Matches[1] } } | Sort-Object -Unique)
        }
        $both = @($sets[0] | Where-Object { $sets[1] -contains $_ } | Sort-Object -Descending)
        foreach ($minor in $both) {
            if ($minor -le 12) { break }
            & winget show -e --id "Python.Python.3.$minor" --source winget --accept-source-agreements 2>$null | Out-Null
            if ($LASTEXITCODE -eq 0) { $best = "3.$minor"; break }
        }
    } catch { Write-Verbose "passed over: $($_.Exception.Message)" }
    return $best
}

# The folders chosen in the window, kept for the next start of the setup (also of a later package's):
# %APPDATA%\MW4VR\setup.txt, lines "name=path"
function Get-PathsFile { return (Join-Path $env:APPDATA 'MW4VR\setup.txt') }
function Read-PathList {
    $s = @{}
    $p = Get-PathsFile
    if (Test-Path $p) { foreach ($l in Get-Content $p -Encoding UTF8) { $i = $l.IndexOf('='); if ($i -gt 0) { $s[$l.Substring(0, $i)] = $l.Substring($i + 1) } } }
    return $s
}
function Write-PathList($Paths) {
    try {
        $p = Get-PathsFile
        New-Item -ItemType Directory (Split-Path -Parent $p) -Force | Out-Null
        $lines = @($Paths.Keys | Sort-Object | Where-Object { $Paths[$_] } | ForEach-Object { "$_=$($Paths[$_])" })
        [IO.File]::WriteAllLines($p, [string[]]$lines, (New-Object Text.UTF8Encoding($false)))
    } catch { Write-Verbose "passed over: $($_.Exception.Message)" }
}

if ($NoGui) { return }

# ---- the window ---------------------------------------------------------------------------------
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
# Windows' dark title bar, and the window reckons the screen's scale itself: its text would be drawn at 100 per
# cent and stretched - blurred - on a screen set to 125 or 150. (Without these - no compiler at hand, an older
# Windows - the window works all the same.)
$look = $false
try {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Mw4vrSetupLook {
    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr h, int attr, ref int v, int size);
    public static void DarkTitle(IntPtr h) { try { int on = 1; DwmSetWindowAttribute(h, 20, ref on, 4); } catch { } }
    [DllImport("user32.dll")] static extern bool SetProcessDPIAware();
    public static void Sharp() { try { SetProcessDPIAware(); } catch { } }
}
'@
    [Mw4vrSetupLook]::Sharp() # (before anything of Windows' own drawing is asked for: later it does not take)
    $look = $true
} catch { $look = $false }
$g = [Drawing.Graphics]::FromHwnd([IntPtr]::Zero)
$dpi = $g.DpiX / 96.0 # (1 where Windows goes on stretching the window)
$g.Dispose()
[Windows.Forms.Application]::EnableVisualStyles()
# The window's look: the colours and the type of the mod's site (site/style.css) and its logo, as the settings
# window has them - dark steel, the HUD's green, Bahnschrift where Windows has it.
function Get-Hue([string]$Hex) { return [Drawing.ColorTranslator]::FromHtml($Hex) }
$hue = @{
    Bg = Get-Hue '#0c1013'; Panel = Get-Hue '#141a1e'; Line = Get-Hue '#2a3238'; Steel = Get-Hue '#8d98a1'
    Text = Get-Hue '#d9dfe3'; Dim = Get-Hue '#98a3ab'; Hud = Get-Hue '#3dff55'; Amber = Get-Hue '#ffb43d'
    Bad = Get-Hue '#ff7062'; Ink = Get-Hue '#060b08'; White = Get-Hue '#e6eaed'
}
$face = 'Segoe UI'
$try = New-Object Drawing.Font('Bahnschrift', 9.5)
if ($try.Name -eq 'Bahnschrift') { $face = 'Bahnschrift' }
$try.Dispose()
$facePt = if ($face -eq 'Bahnschrift') { 9.5 } else { 9 }
$f = New-Object Windows.Forms.Form
$f.Text = 'MW4VR Setup'
$f.AutoScaleMode = 'None' # (the places below are for 96 dots an inch; the whole is scaled once, at the end)
$f.ClientSize = New-Object Drawing.Size(720, 836)
$f.StartPosition = 'CenterScreen'
$f.FormBorderStyle = 'FixedDialog'
$f.MaximizeBox = $false
$f.Font = New-Object Drawing.Font($face, $facePt)
$f.BackColor = $hue.Bg; $f.ForeColor = $hue.Text
# the name as the logo writes it, "SETUP" in the banner's spaced capitals, the green rule below
$big = New-Object Drawing.Font($face, 20, [Drawing.FontStyle]::Bold)
$mark = New-Object Windows.Forms.Panel
$mark.SetBounds(14, 8, 692, 36)
$mark.Add_Paint({
    param($s, $ev)
    $g = $ev.Graphics
    $g.TextRenderingHint = 'AntiAliasGridFit'
    $fmt = [Drawing.StringFormat]::GenericTypographic
    $b1 = New-Object Drawing.SolidBrush($hue.White); $b2 = New-Object Drawing.SolidBrush($hue.Hud); $b3 = New-Object Drawing.SolidBrush($hue.Steel)
    $w = $g.MeasureString('MW4', $big, 1000, $fmt).Width
    $w2 = $g.MeasureString('VR', $big, 1000, $fmt).Width
    $g.DrawString('MW4', $big, $b1, 0, 0, $fmt)
    $g.DrawString('VR', $big, $b2, $w, 0, $fmt)
    $x = $w + $w2 + 14 * $dpi
    foreach ($ch in 'SETUP'.ToCharArray()) {
        $g.DrawString("$ch", $f.Font, $b3, $x, $s.Height - $f.Font.Height - 6 * $dpi, $fmt)
        $x += $g.MeasureString("$ch", $f.Font, 100, $fmt).Width + 4 * $dpi
    }
    $b1.Dispose(); $b2.Dispose(); $b3.Dispose()
})
$rule = New-Object Windows.Forms.Panel
$rule.BackColor = $hue.Hud; $rule.SetBounds(14, 48, 692, 2)
$f.Controls.AddRange(@($mark, $rule))
$script:y = 60
function Add-Label([string]$t, [int]$x = 14, [int]$w = 690, [bool]$bold = $false) {
    $l = New-Object Windows.Forms.Label
    $l.Text = $t; $l.Location = New-Object Drawing.Point($x, $script:y); $l.Size = New-Object Drawing.Size($w, 18)
    if ($bold) { $l.Font = New-Object Drawing.Font($face, $facePt, [Drawing.FontStyle]::Bold); $l.ForeColor = $hue.Hud }
    $f.Controls.Add($l); $script:y += 20; return $l
}
function Add-PathRow([string]$text) {
    $t = New-Object Windows.Forms.TextBox
    $t.Location = New-Object Drawing.Point(14, $script:y); $t.Size = New-Object Drawing.Size(600, 23); $t.Text = $text
    $b = New-Object Windows.Forms.Button
    $b.Text = 'Browse...'; $b.Location = New-Object Drawing.Point(620, ($script:y - 1)); $b.Size = New-Object Drawing.Size(86, 25)
    $f.Controls.AddRange(@($t, $b)); $script:y += 28
    return @($t, $b)
}
function Add-Check([string]$t, [bool]$on, [int]$x = 14) {
    $c = New-Object Windows.Forms.CheckBox
    $c.Text = $t; $c.Checked = $on; $c.Location = New-Object Drawing.Point($x, $script:y); $c.Size = New-Object Drawing.Size(690, 20)
    $f.Controls.Add($c); $script:y += 22; return $c
}
function Select-Folder([Windows.Forms.TextBox]$t, [string]$what) {
    $d = New-Object Windows.Forms.FolderBrowserDialog
    $d.Description = $what
    if ($t.Text -and (Test-Path $t.Text)) { $d.SelectedPath = $t.Text }
    if ($d.ShowDialog($f) -eq 'OK') { $t.Text = $d.SelectedPath }
}

[void](Add-Label '1. The game' 14 690 $true)
[void](Add-Label "The folder of MechWarrior 4: Mercenaries (with MW4Mercs.exe and MW4Engine DX11's mw4hook.dll):")
$guess = ''
$saved = Read-PathList
foreach ($g in @((Split-Path -Parent $script:Pkg), (Split-Path -Parent (Split-Path -Parent $script:Pkg)), $saved['game'])) { if ($g -and (Test-Game $g)) { $guess = $g } }
$tGame, $bGame = Add-PathRow $guess
$lGame = Add-Label ''
$script:y += 6
[void](Add-Label '2. What to install' 14 690 $true)
$cMod = Add-Check 'MW4VR (the mod, its settings, the start script, the readme)' $true
$cDinput = Add-Check 'Start-up fix dinput.dll (the game dying or hanging at start-up on some PCs)' $true
$HookText = @{
    1 = "Set MW4Engine's settings for VR in mw4hook.ini (antihack=0, fov=130, vsync=0, taa=0, windowed 1300x1300)"
    2 = "Set MW4Engine's settings for the monitor in mw4hook.ini (antihack=0, fov=100, taa=0; your own window and size)"
    3 = "Set MW4Engine's settings for both in mw4hook.ini (antihack=0, fov=100, taa=0, vsync=0, windowed; your own size)"
}
# 1 the headset, 2 the monitor, 3 by itself (as [vr] enabled has it)
function Get-PlayMode { if (-not $cMonitor.Checked) { 1 } elseif ($cAuto.Checked) { 3 } else { 2 } }
$cMonitor = Add-Check 'Play on the monitor, without a headset (a trial: MechWarrior 5 cockpits in the game''s normal picture)' $false
$cAuto = Add-Check '... and in the headset whenever one is connected: MW4VR chooses at each start' $false 32
$cAuto.Enabled = $false
$cHook = Add-Check $HookText[1] $true
$cMonitor.Add_CheckedChanged({ $cAuto.Enabled = $cMonitor.Checked; $cHook.Text = $HookText[(Get-PlayMode)] })
$cAuto.Add_CheckedChanged({ $cHook.Text = $HookText[(Get-PlayMode)] })
$cTrees = Add-Check 'More trees and shrubs for the terrain (needs MW4Engine''s terrain clutter)' (Test-Path (Join-Path $script:Pkg 'trees\clutter_trees.txt'))
$cTrees.Enabled = $cTrees.Checked
$cArms = Add-Check 'The mechs'' own arms beside the cockpit (from MW4VR-arms.zip, if it is here)' ([bool](Find-Arm))
$cArms.Enabled = $cArms.Checked
$cMenus = Add-Check 'The menus in depth (from MW4VR-menus.zip, if it is here)' ([bool](Find-Menu))
$cMenus.Enabled = $cMenus.Checked
$cLink = Add-Check 'Shortcut "MechWarrior 4 VR" on the desktop' $true
$script:y += 6
[void](Add-Label '3. MechWarrior 5 cockpits (optional - only if you own MechWarrior 5: Mercenaries)' 14 690 $true)
$cMw5 = Add-Check 'Export my MechWarrior 5 cockpits and convert them for MW4VR (about 20 minutes, 6 GB while it runs)' $false
$cMods = Add-Check 'Also the cockpits of the MechWarrior 5 mods installed there (some more minutes)' $false 32
$cAgain = Add-Check 'Convert again the cockpits that are there already (after installing MechWarriorVR or other mods there)' $false 32
[void](Add-Label '...\MW5Mercs\Content\Paks of MechWarrior 5: Mercenaries:')
$tPaks, $bPaks = Add-PathRow $(if ($saved['paks'] -and (Test-Path $saved['paks'])) { $saved['paks'] } else { Find-Mw5Pak })
$lMw5 = Add-Label ''
$bEpic = New-Object Windows.Forms.Button
$bEpic.Text = 'MechWarrior 5 in the Epic Games Store'; $bEpic.Location = New-Object Drawing.Point(14, $script:y); $bEpic.Size = New-Object Drawing.Size(250, 25)
$bSteam = New-Object Windows.Forms.Button
$bSteam.Text = 'MechWarrior 5 on Steam'; $bSteam.Location = New-Object Drawing.Point(272, $script:y); $bSteam.Size = New-Object Drawing.Size(180, 25)
$f.Controls.AddRange(@($bEpic, $bSteam)); $script:y += 32
[void](Add-Label 'UE Viewer (umodel_64.exe) - a free tool by Gildor; download and unpack it, then choose the exe:')
$um = Join-Path $script:Pkg 'cockpit_tools\umodel\umodel_64.exe'
$tUm, $bUm = Add-PathRow $(if (Test-Path $um) { $um } elseif ($saved['umodel'] -and (Test-Path $saved['umodel'])) { $saved['umodel'] } else { '' })
$bGet = New-Object Windows.Forms.Button
$bGet.Text = 'Open the UE Viewer download page'; $bGet.Location = New-Object Drawing.Point(14, $script:y); $bGet.Size = New-Object Drawing.Size(230, 25)
$f.Controls.Add($bGet); $script:y += 30
$lPy = Add-Label ''
# only while Python is missing: get it (winget, or its page), then look again
$bPyGet = New-Object Windows.Forms.Button
$bPyGet.Text = 'Install Python 3 now'; $bPyGet.Location = New-Object Drawing.Point(14, $script:y); $bPyGet.Size = New-Object Drawing.Size(170, 25)
$bPySite = New-Object Windows.Forms.Button
$bPySite.Text = 'Open python.org'; $bPySite.Location = New-Object Drawing.Point(192, $script:y); $bPySite.Size = New-Object Drawing.Size(130, 25)
$bPyAgain = New-Object Windows.Forms.Button
$bPyAgain.Text = 'Look again'; $bPyAgain.Location = New-Object Drawing.Point(330, $script:y); $bPyAgain.Size = New-Object Drawing.Size(110, 25)
$f.Controls.AddRange(@($bPyGet, $bPySite, $bPyAgain)); $script:y += 30
$cKeep = Add-Check 'Delete the exported files (2 GB) when the cockpits are converted' $true
$script:y += 6
$bGo = New-Object Windows.Forms.Button
$bGo.Text = 'Install'; $bGo.Location = New-Object Drawing.Point(14, $script:y); $bGo.Size = New-Object Drawing.Size(120, 30)
$bClose = New-Object Windows.Forms.Button
$bClose.Text = 'Close'; $bClose.Location = New-Object Drawing.Point(586, $script:y); $bClose.Size = New-Object Drawing.Size(120, 30)
$bSet = New-Object Windows.Forms.Button
$bSet.Text = 'Settings...'; $bSet.Location = New-Object Drawing.Point(142, $script:y); $bSet.Size = New-Object Drawing.Size(120, 30)
$bBench = New-Object Windows.Forms.Button
$bBench.Text = 'Benchmark...'; $bBench.Location = New-Object Drawing.Point(398, $script:y); $bBench.Size = New-Object Drawing.Size(120, 30)
$bQuest = New-Object Windows.Forms.Button
$bQuest.Text = 'Quest...'; $bQuest.Location = New-Object Drawing.Point(270, $script:y); $bQuest.Size = New-Object Drawing.Size(120, 30)
$f.Controls.AddRange(@($bGo, $bSet, $bQuest, $bBench, $bClose)); $script:y += 38
$log = New-Object Windows.Forms.TextBox
$log.Multiline = $true; $log.ReadOnly = $true; $log.ScrollBars = 'Vertical'
$log.Location = New-Object Drawing.Point(14, $script:y); $log.Size = New-Object Drawing.Size(692, (836 - $script:y - 12))
$log.Font = New-Object Drawing.Font('Consolas', 8.5)
$f.Controls.Add($log)
# every part in the window's colours: flat buttons ("Install" in green), dark fields, the log dimmer
foreach ($c in $f.Controls) {
    if ($c -is [Windows.Forms.Button]) {
        $c.FlatStyle = 'Flat'; $c.UseVisualStyleBackColor = $false
        $c.BackColor = $hue.Panel; $c.ForeColor = $hue.Text
        $c.FlatAppearance.BorderColor = $hue.Line; $c.FlatAppearance.MouseOverBackColor = $hue.Line
    } elseif ($c -is [Windows.Forms.TextBox]) {
        $c.BorderStyle = 'FixedSingle'; $c.BackColor = $hue.Panel; $c.ForeColor = $hue.Text
    } elseif ($c -is [Windows.Forms.CheckBox]) {
        $c.FlatStyle = 'Flat'
        # (a box that cannot be chosen: Windows writes its text nearly as dark as the window - written anew, in grey)
        $c.Add_Paint({
            param($s, $ev)
            if ($s.Enabled) { return }
            $ev.Graphics.Clear($hue.Bg)
            $n = [int](12 * $dpi)
            $pen = New-Object Drawing.Pen($hue.Line)
            $ev.Graphics.DrawRectangle($pen, 0, [int](($s.Height - $n) / 2), $n, $n)
            $pen.Dispose()
            $r = New-Object Drawing.Rectangle([int](16 * $dpi), 0, ($s.Width - [int](16 * $dpi)), $s.Height)
            [Windows.Forms.TextRenderer]::DrawText($ev.Graphics, $s.Text, $s.Font, $r, $hue.Steel, $hue.Bg, [Windows.Forms.TextFormatFlags]'Left, VerticalCenter, NoPadding')
        })
    }
}
$log.ForeColor = $hue.Dim
$bGo.BackColor = $hue.Hud; $bGo.ForeColor = $hue.Ink; $bGo.Font = New-Object Drawing.Font($face, $facePt, [Drawing.FontStyle]::Bold)
$bGo.FlatAppearance.BorderColor = $hue.Hud; $bGo.FlatAppearance.MouseOverBackColor = Get-Hue '#8dff9a'
if ($dpi -ne 1) { $f.Scale((New-Object Drawing.SizeF($dpi, $dpi))) }
if ($look) { [Mw4vrSetupLook]::DarkTitle($f.Handle) }
$script:Say = { param($t) $log.AppendText($t + "`r`n") }

$script:Py = $null
$script:PyMods = $false
$script:ModsDir = ''
function Show-Game {
    $g = $tGame.Text.Trim()
    if (-not (Test-Game $g)) { $lGame.Text = 'MW4Mercs.exe is not in this folder.'; $lGame.ForeColor = $hue.Bad; $bSet.Enabled = $false; $bBench.Enabled = $false; return }
    # an update? the button and the line say so
    $was = Get-ModVersion (Join-Path $g 'd3d11.dll')
    $now = Get-ModVersion (Join-Path $script:Pkg 'game\d3d11.dll')
    $bGo.Text = if ($was) { 'Update' } else { 'Install' }
    $bSet.Enabled = (Test-Path (Join-Path $g 'mw4vr.ini')) # (settings: once the mod's file is there)
    $bBench.Enabled = (Test-Path (Join-Path $g 'mw4vr_benchmark.ps1')) # (once this version is installed)
    # (an installation that plays on the monitor stays one at an update)
    if ($bSet.Enabled -and (Select-String -Path (Join-Path $g 'mw4vr.ini') -Pattern '^\s*enabled\s*=\s*[23]\s*$' -Quiet)) { $cMonitor.Checked = $true }
    if ($bSet.Enabled -and (Select-String -Path (Join-Path $g 'mw4vr.ini') -Pattern '^\s*enabled\s*=\s*3\s*$' -Quiet)) { $cAuto.Checked = $true }
    $ver = if (-not $was) { '' } elseif ($was -eq $now) { " MW4VR $was is installed (the same as this package)." } else { " MW4VR $was is installed - this package: $now. Your settings are kept." }
    switch (Get-HookState $g) {
        'ok' { $lGame.Text = "Found: the game and MW4Engine DX11, $($KnownHooks[(Get-HookStamp $g)]), which MW4VR is tested with.$ver"; $lGame.ForeColor = $hue.Hud }
        'old' { $lGame.Text = 'Found: the game and MW4Engine DX11 v1.0.8. MW4VR works with it, but v1.0.9 is recommended: smoother mission starts, the game goes on behind other windows.' + $ver; $lGame.ForeColor = $hue.Amber }
        'api' { $lGame.Text = 'Found the game. This build of MW4Engine DX11 is not one MW4VR is tested with (v1.0.9 is): it should work.' + $ver; $lGame.ForeColor = $hue.Amber }
        'other' { $lGame.Text = 'Found the game. MW4Engine DX11 is older than v1.0.8: update it to v1.0.9, or MW4VR draws the old way and parts of it stay off.' + $ver; $lGame.ForeColor = $hue.Amber }
        default { $lGame.Text = 'Found the game, but no mw4hook.dll: install MW4Engine DX11 v1.0.9 first.'; $lGame.ForeColor = $hue.Bad }
    }
}
function Show-Python {
    $m = $false
    $script:Py = Find-Python ([ref]$m)
    $script:PyMods = $m
    # red: something for the player to do; green: nothing (missing packages are the setup's work)
    if (-not $script:Py) { $lPy.Text = 'Python 3 is MISSING - needed for the cockpits only. Install it (with "Add to PATH"), then "Look again":'; $lPy.ForeColor = $hue.Bad }
    elseif (-not $m) { $lPy.Text = 'Python 3 found. The setup will add its packages numpy and Pillow by itself when it converts.'; $lPy.ForeColor = $hue.Hud }
    else { $lPy.Text = 'Python 3 with numpy and Pillow found.'; $lPy.ForeColor = $hue.Hud }
    $bPyGet.Visible = $bPySite.Visible = $bPyAgain.Visible = (-not $script:Py)
    $bPyGet.Enabled = [bool](Get-Command winget -ErrorAction SilentlyContinue)
}
# a program installed while the setup runs is on the PATH of new processes only: read the PATH anew
function Update-Path {
    $env:PATH = ([Environment]::GetEnvironmentVariable('Path', 'Machine'), [Environment]::GetEnvironmentVariable('Path', 'User') | Where-Object { $_ }) -join ';'
}
# without MechWarrior 5: Mercenaries on this PC the cockpits cannot be chosen - the stores' pages are a click away
function Show-Mw5 {
    $p = $tPaks.Text.Trim()
    $have = [bool]($p -and (Test-Path $p) -and @(Get-ChildItem $p -Filter *.pak -ErrorAction SilentlyContinue).Count)
    $cMw5.Enabled = $have
    if (-not $have) { $cMw5.Checked = $false }
    if ($have) { $lMw5.Text = 'MechWarrior 5: Mercenaries found.'; $lMw5.ForeColor = $hue.Hud }
    else { $lMw5.Text = 'MechWarrior 5: Mercenaries was not found on this PC. Buy or install it, then choose its Paks folder or start the setup again:'; $lMw5.ForeColor = $hue.Amber }
    $bEpic.Visible = $bSteam.Visible = (-not $have) # the stores only for who has not got it
    # mods: the folder Mods beside Content, with something in it
    $script:ModsDir = ''
    if ($have) {
        $m = Join-Path (Split-Path -Parent (Split-Path -Parent $p.TrimEnd(''))) 'Mods'
        if ((Test-Path $m) -and @(Get-ChildItem $m -Directory -ErrorAction SilentlyContinue).Count) { $script:ModsDir = $m }
    }
    $cMods.Enabled = [bool]$script:ModsDir -and $cMw5.Checked
    if (-not $cMods.Enabled) { $cMods.Checked = $false }
    $cAgain.Enabled = $cMw5.Checked
    if (-not $cAgain.Enabled) { $cAgain.Checked = $false }
}
$bPySite.Add_Click({ Start-Process 'https://www.python.org/downloads/windows/' })
$bPyAgain.Add_Click({ Update-Path; Show-Python; if ($script:Py) { Say "Python found: $($script:Py.Exe)" } else { Say 'Python 3 is still not found.' } })
$bPyGet.Add_Click({
    # Windows' own package manager, in a console of its own so that its questions and progress can be seen
    $bPyGet.Enabled = $false
    Say 'Looking for the newest Python 3 that numpy and Pillow are ready for ...'
    [Windows.Forms.Application]::DoEvents()
    $ErrorActionPreference = 'Continue' # (winget's and the network's complaints are not the end of this)
    $ver = Get-PythonToInstall
    Say "Installing Python $ver with winget - follow its window; when it has closed, the setup looks again."
    try {
        $p = Start-Process winget -ArgumentList 'install', '-e', '--id', "Python.Python.$ver", '--scope', 'user', '--accept-package-agreements', '--accept-source-agreements' -PassThru
        while (-not $p.HasExited) { [Windows.Forms.Application]::DoEvents(); Start-Sleep -Milliseconds 150 }
        Say "winget has finished (code $($p.ExitCode))."
    } catch { Say "winget could not be started: $($_.Exception.Message) - use python.org instead." }
    Update-Path
    Show-Python
    if ($script:Py) { Say "Python found: $($script:Py.Exe)" } else { Say 'Python 3 is still not found - install it from python.org ("Add to PATH"), then "Look again".' }
})
$tPaks.Add_TextChanged({ Show-Mw5 })
$cMw5.Add_CheckedChanged({ Show-Mw5 })
$bEpic.Add_Click({ Start-Process 'https://store.epicgames.com/p/mechwarrior-5' })
$bSteam.Add_Click({ Start-Process 'https://store.steampowered.com/app/784080' })
$tGame.Add_TextChanged({ Show-Game })
$bGame.Add_Click({ Select-Folder $tGame 'The folder of MechWarrior 4: Mercenaries' })
$bPaks.Add_Click({ Select-Folder $tPaks 'MW5Mercs\Content\Paks of MechWarrior 5: Mercenaries' })
$bUm.Add_Click({
    $d = New-Object Windows.Forms.OpenFileDialog
    $d.Filter = 'UE Viewer (umodel*.exe)|umodel*.exe'
    if ($d.ShowDialog($f) -eq 'OK') { $tUm.Text = $d.FileName }
})
$bGet.Add_Click({ Start-Process 'https://www.gildor.org/en/projects/umodel' })
$bClose.Add_Click({ $f.Close() })
# the settings window, for the game's mw4vr.ini (a window of its own: the setup stays as it is)
$bSet.Add_Click({
    $ps = Join-Path $script:Pkg 'game\mw4vr_settings.ps1'
    $ini = Join-Path $tGame.Text.Trim() 'mw4vr.ini'
    if (-not (Test-Path $ps) -or -not (Test-Path $ini)) { return }
    Start-Process (Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe') -WindowStyle Hidden -ArgumentList @(
        '-NoProfile', '-ExecutionPolicy', 'Bypass', '-WindowStyle', 'Hidden', '-File', ('"' + $ps + '"'), '-Ini',
        ('"' + $ini + '"'))
    # (Hidden twice: started hidden so that no console window flashes up, and PowerShell told to hide its console
    # itself. Without the second the settings window never showed - Windows hands a process started hidden that
    # wish for the first window it shows, and that was the settings window; PowerShell's own hiding of the console
    # takes it instead.)
})
# the benchmark: finds the best quality this computer is fast enough for
$bBench.Add_Click({
    $g = $tGame.Text.Trim().TrimEnd('\')
    $ps = Join-Path $g 'mw4vr_benchmark.ps1'
    if (-not (Test-Path $ps)) { return }
    Start-Process (Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe') -WindowStyle Hidden -ArgumentList @(
        '-NoProfile', '-ExecutionPolicy', 'Bypass', '-WindowStyle', 'Hidden', '-File', ('"' + $ps + '"'), '-Game', ('"' + $g + '"'))
})
# the window that copies the game to a Quest, to play there without a PC
$bQuest.Add_Click({
    $a = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-WindowStyle', 'Hidden', '-File', ('"' + (Join-Path $script:Pkg 'mw4vr_quest.ps1') + '"'))
    $g = $tGame.Text.Trim().TrimEnd('\')
    if (Test-Game $g) { $a += @('-Game', ('"' + $g + '"')) }
    Start-Process (Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe') -WindowStyle Hidden -ArgumentList $a
})
# what stands in the three fields is kept when the installation starts and when the window closes
function Save-Field {
    if ($env:MW4VR_SETUP_TEST -and -not $env:MW4VR_SETUP_TEST_SAVE) { return } # (a test leaves the player's file alone)
    $p = Read-PathList
    $g = $tGame.Text.Trim(); if (Test-Game $g) { $p['game'] = $g }
    $k = $tPaks.Text.Trim(); if ($k -and (Test-Path $k)) { $p['paks'] = $k }
    $u = $tUm.Text.Trim(); if ($u -and (Test-Path $u)) { $p['umodel'] = $u }
    Write-PathList $p
}
$f.Add_FormClosing({ Save-Field })

$script:Job = $null
$script:JobOut = ''
$script:JobPos = 0
$timer = New-Object Windows.Forms.Timer
$timer.Interval = 700
$timer.Add_Tick({
    if (-not $script:Job) { return }
    try {
        $fs = [IO.File]::Open($script:JobOut, 'Open', 'Read', 'ReadWrite')
        try {
            [void]$fs.Seek($script:JobPos, 'Begin')
            $r = New-Object IO.StreamReader($fs)
            $new = $r.ReadToEnd()
            $script:JobPos = $fs.Position
        } finally { $fs.Close() }
        if ($new) { $log.AppendText(($new -replace "(?<!`r)`n", "`r`n")) }
    } catch { Write-Verbose "passed over: $($_.Exception.Message)" }
    if ($script:Job.HasExited) {
        $code = $script:Job.ExitCode
        $script:Job = $null
        $timer.Stop()
        if ($code -eq 0) { Say 'The cockpits are ready. In a battle: Ctrl+F11 switches them, Ctrl+Alt+F11 chooses another one.' }
        else { Say "The cockpits were NOT finished (step $code failed) - see the lines above. The rest of the installation is done." }
        Show-Finish
        $bGo.Enabled = $true
    }
})

$bGo.Add_Click({
    $g = $tGame.Text.Trim()
    if (-not (Test-Game $g)) { [void][Windows.Forms.MessageBox]::Show($f, "Choose the game's folder first.", 'MW4VR Setup'); return }
    if (Get-Process MW4Mercs -ErrorAction SilentlyContinue) { [void][Windows.Forms.MessageBox]::Show($f, 'The game is running - close it first.', 'MW4VR Setup'); return }
    if ($cMw5.Checked) {
        Show-Python
        $why = ''
        if (-not (Test-Path (Join-Path $tPaks.Text.Trim() '.'))) { $why = 'The Paks folder of MechWarrior 5 was not found.' }
        elseif (-not ($tUm.Text.Trim() -and (Test-Path $tUm.Text.Trim()))) { $why = 'Choose umodel_64.exe (UE Viewer) first.' }
        elseif (-not $script:Py) { $why = 'Python 3 is needed for the cockpits.' }
        elseif ((Get-PSDrive ([IO.Path]::GetPathRoot($g).Substring(0, 1))).Free -lt 7GB) { $why = "The game's drive needs 7 GB of free space for the cockpits." }
        if ($why) { [void][Windows.Forms.MessageBox]::Show($f, $why, 'MW4VR Setup'); return }
    }
    $bGo.Enabled = $false
    Save-Field
    try {
        Say "Installing into $g"
        if ($cMod.Checked) { Install-Mod $g $cDinput.Checked }
        elseif ($cDinput.Checked) { Copy-Kept (Join-Path $script:Pkg 'game\dinput.dll') (Join-Path $g 'dinput.dll'); Say 'dinput.dll installed.' }
        $mode = Get-PlayMode
        switch (Set-PlayMode $g $mode) {
            'set' { Say ("mw4vr.ini: [vr] enabled=$mode - the game is played " + @{ 1 = 'in the headset.'; 2 = 'on the monitor.'; 3 = 'in the headset where one is connected, else on the monitor.' }[$mode]) }
            'none' { if ($mode -ge 2) { Say 'mw4vr.ini is not there yet - install MW4VR too, or the game stays as it is.' } }
        }
        if ($cHook.Checked) { [void](Set-HookIni $g $mode) }
        if ($cTrees.Checked) { Install-Tree $g }
        if ($cArms.Checked) { Install-Arm $g }
        if ($cMenus.Checked) { Install-Menu $g }
        if ($cLink.Checked) { New-StartShortcut $g }
    } catch {
        Say "FAILED: $($_.Exception.Message)"
        $bGo.Enabled = $true
        return
    }
    if (-not $cMw5.Checked) {
        Show-Finish
        Say 'Settings: the button beside "Update", or mw4vr_settings.cmd in the game''s folder.'
        if ($cMod.Checked) { Say 'Benchmark: finds the best quality your computer is fast enough for (connect the headset first).' }
        $bGo.Enabled = $true
        Show-Game
        return
    }
    Say 'Exporting and converting the MechWarrior 5 cockpits - this takes a while ...'
    $script:JobOut = Join-Path $env:TEMP 'mw4vr_setup_cockpits.txt'
    Set-Content $script:JobOut '' -Encoding UTF8
    $script:JobPos = 0
    # Each path between quotes. One typed with a \ at its end ("...\Paks\") would end in \" - which the program
    # started reads as a quote inside the argument, so that the arguments ran together: its last backslashes doubled.
    function Format-Argument([string]$s) { '"' + ($s -replace '(\\+)$', '$1$1') + '"' }
    $a = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', (Format-Argument (Join-Path $script:Pkg 'mw4vr_setup_cockpits.ps1')),
        '-Tools', (Format-Argument (Join-Path $script:Pkg 'cockpit_tools')), '-Paks', (Format-Argument $tPaks.Text.Trim()), '-Umodel', (Format-Argument $tUm.Text.Trim()),
        '-Game', (Format-Argument $g), '-Python', (Format-Argument $script:Py.Exe), '-Log', (Format-Argument $script:JobOut))
    if ($script:Py.Arg) { $a += @('-PythonArg', $script:Py.Arg) }
    if (-not $script:PyMods) { $a += '-Pip' }
    if ($cKeep.Checked) { $a += '-DeleteExport' }
    if ($cMods.Checked -and $script:ModsDir) { $a += @('-Mods', (Format-Argument $script:ModsDir)) }
    if ($cAgain.Checked) { $a += '-Again' }
    # (Windows' own PowerShell by its full path, not whatever is called powershell in the folder the setup runs in)
    $script:Job = Start-Process (Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe') -ArgumentList $a -WindowStyle Hidden -PassThru
    $timer.Start()
})

Show-Game
Show-Mw5
Show-Python
Say "MW4VR setup. Its log: $script:LogFile"
if ($env:MW4VR_SETUP_TEST) { # (a test: the window is built and shown, then closed again)
    $f.Add_Shown({
        if ($env:MW4VR_SETUP_TEST_NOMW5) { $tPaks.Text = '' } # (as on a PC without MechWarrior 5)
        Write-Host "window ok: $($lGame.Text) | $($lPy.Text) | paks '$($tPaks.Text)' | $($lMw5.Text) | cockpits can be chosen: $($cMw5.Enabled)"
        if ($env:MW4VR_SETUP_TEST -like '*.png') { # its picture, to look the layout over
            $bmp = New-Object Drawing.Bitmap($f.Width, $f.Height)
            $f.DrawToBitmap($bmp, (New-Object Drawing.Rectangle(0, 0, $f.Width, $f.Height)))
            $bmp.Save($env:MW4VR_SETUP_TEST)
        }
        $f.Close()
    })
}
[void]$f.ShowDialog()
