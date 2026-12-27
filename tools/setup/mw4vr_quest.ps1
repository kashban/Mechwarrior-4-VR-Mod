# MW4VR on a Quest 3 of its own: a window that copies the player's game with MW4VR to the headset, where it runs in
# WinlatorXR without a PC. Opened by MW4VR_Setup's button "Quest..."; needs adb (Android's platform tools) and the headset
# in developer mode.
#   -NoGui: only the functions (for tests):  . .\mw4vr_quest.ps1 -NoGui
#   -Copy:  the copying itself, without a window (the window starts it so):
#           mw4vr_quest.ps1 -Copy -Game <folder> -Adb <adb.exe> -Serial <headset> [-Fresh] [-Log <file>]
param([switch]$NoGui, [switch]$Copy, [string]$Game = '', [string]$Adb = '', [string]$Serial = '', [switch]$Fresh, [string]$Log = '')
$functionsOnly = [bool]$NoGui # (the next line sets $NoGui itself: both scripts share one scope)
. (Join-Path $PSScriptRoot 'mw4vr_setup.ps1') -NoGui
$script:QuestApp = 'com.winlator.cmod'
$script:QuestTried = 'dawn-42' # the WinlatorXR this was made with
$script:QuestTo = '/sdcard/Download/MW4' # (a container has the headset's Download folder as its drive D:)
$script:QuestList = 'mw4vr_quest_files.txt'

# ---- adb ----------------------------------------------------------------------------------------
# Each argument between quotes, a backslash before a quote or at the end doubled: as Windows programs read them.
function Format-QuestArgument([string]$Text) { return '"' + ($Text -replace '(\\*)"', '$1$1\"' -replace '(\\+)$', '$1$1') + '"' }
# -> Code, Out, Err. (Not "& adb": PowerShell 5.1 takes a word on the error stream for an error.)
function Invoke-Adb([string[]]$Arguments) {
    $i = New-Object Diagnostics.ProcessStartInfo
    $i.FileName = $script:AdbExe
    $all = @(); if ($script:AdbSerial) { $all += '-s', $script:AdbSerial }
    $i.Arguments = (@($all + $Arguments) | ForEach-Object { Format-QuestArgument $_ }) -join ' '
    $i.UseShellExecute = $false; $i.CreateNoWindow = $true
    $i.RedirectStandardOutput = $true; $i.RedirectStandardError = $true
    $i.StandardOutputEncoding = [Text.Encoding]::UTF8
    $p = [Diagnostics.Process]::Start($i)
    $err = $p.StandardError.ReadToEndAsync()
    $out = $p.StandardOutput.ReadToEnd()
    $p.WaitForExit()
    return [pscustomobject]@{ Code = $p.ExitCode; Out = $out.Replace("`r", ''); Err = $err.Result.Replace("`r", '') }
}
# a command of the headset's own; it must succeed
function Invoke-Quest([string]$Command) {
    $r = Invoke-Adb @('shell', $Command)
    if ($r.Code) { throw "the headset answers: $("$($r.Out)$($r.Err)".Trim())" }
    return $r.Out
}
function Format-QuestPath([string]$Path) { return "'" + $Path.Replace("'", "'\''") + "'" }
function Send-QuestFile([string[]]$From, [string]$To) {
    $r = Invoke-Adb (@('push') + $From + $To)
    if ($r.Code) { throw "copying failed: $(("$($r.Out)$($r.Err)".Trim() -split "`n")[-1])" }
}

# adb.exe where its usual owners keep it ('' = none found)
function Find-Adb([string]$Saved = '') {
    $at = @($Saved, (Join-Path $PSScriptRoot 'platform-tools\adb.exe'))
    $c = Get-Command adb.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($c) { $at += $c.Source }
    foreach ($d in $env:ANDROID_HOME, $env:ANDROID_SDK_ROOT) { if ($d) { $at += Join-Path $d 'platform-tools\adb.exe' } }
    $at += (Join-Path $env:LOCALAPPDATA 'Android\Sdk\platform-tools\adb.exe'),
        (Join-Path $env:ProgramFiles 'Meta Quest Developer Hub\resources\bin\adb.exe'),
        (Join-Path $env:APPDATA 'SideQuest\platform-tools\adb.exe')
    foreach ($a in $at) { if ($a -and (Test-Path -LiteralPath $a -PathType Leaf)) { return $a } }
    return ''
}

# what "adb devices -l" lists: Serial, State, Model
function Read-DeviceList([string]$Text) {
    foreach ($l in $Text -split "`n") {
        if ($l -match '^(\S+)\s+(device|unauthorized|offline|no permissions)\b(.*)$') {
            $d = [pscustomobject]@{ Serial = $Matches[1]; State = $Matches[2]; Model = '' }
            if ($Matches[3] -match 'model:(\S+)') { $d.Model = $Matches[1].Replace('_', ' ') }
            $d
        }
    }
}

# ---- what is copied -----------------------------------------------------------------------------
# $Path: below the game's folder, with /. What the game and the mods read is copied, not what they and their player have
# written or collected. TexturesHD: with it the headset works four minutes at every battle's start.
function Test-QuestFile([string]$Path) {
    if ($Path -match '^(mw4vr_videos|mw4vr_shots|mw4vr_cache|screenshots|EditorDocs|eBooks|Content/TexturesHD|mw4vr_menu/[^/]+)/') { return $false }
    if ($Path -match '^mw4vr_menu/[0-9a-f]{16}_s\d\.bmp$') { return $false } # (a screen's dump)
    if ($Path -match '\.(log|dmp|mp4|bak|new|old|orig|default)$' -and $Path -notmatch '^(Content|RESOURCE)/') { return $false }
    if ($Path -match '\.(before_\w+|bak\d*)$') { return $false }
    if ($Path -match '^(mw4vr_(e2e|perf)\w*\.(csv|txt)|mw4vr_(plan\.ini|setup_state\.txt|start\.\w+|settings\.\w+)|mw4hook_(stats|world|gpu|crumbs)\.\w+|mw4hook_\w+\.dll|playerLog\.txt)$') { return $false }
    return $true
}
# what the player changes on the headset itself: copied once, then theirs (-Fresh: set anew, the pilots still not)
function Test-QuestOwn([string]$Path, [bool]$Anew = $false) {
    if ($Path -match '^RESOURCE/Pilots/') { return $true }
    return (-not $Anew -and $Path -match '^(options\.ini|mw4vr_mechs\.ini|mw4vr_cockpits/[^/]+\.ini)$')
}

# The game's files for the headset: path -> FullName, Length, Stamp. The mod's own files come from this package, whatever
# the PC's folder holds.
function Get-QuestSource([string]$Folder) {
    $root = (Get-Item -LiteralPath $Folder).FullName.TrimEnd('\') + '\'
    $all = New-Object 'Collections.Generic.SortedDictionary[string,object]'([StringComparer]::OrdinalIgnoreCase)
    $add = { param($path, $f) $all[$path] = [pscustomobject]@{ FullName = $f.FullName; Length = $f.Length; Stamp = $f.LastWriteTimeUtc.Ticks } }
    foreach ($f in Get-ChildItem -LiteralPath $root -Recurse -File -Force) {
        $path = $f.FullName.Substring($root.Length).Replace('\', '/')
        if (Test-QuestFile $path) { & $add $path $f }
    }
    foreach ($n in 'mw4vr.ini', 'mw4hook.ini') { [void]$all.Remove($n) } # (made for the headset: New-QuestIni)
    foreach ($n in 'game\d3d11.dll', 'game\dinput.dll', 'quest\mw4vr_quest.exe') {
        & $add (Split-Path -Leaf $n) (Get-Item -LiteralPath (Join-Path $script:Pkg $n))
    }
    foreach ($n in 'game\mw4vr_cockpit_map.ini', 'game\mw4vr_mechs.ini') {
        $path = Split-Path -Leaf $n
        if (-not $all.ContainsKey($path)) { & $add $path (Get-Item -LiteralPath (Join-Path $script:Pkg $n)) }
    }
    foreach ($f in Get-ChildItem (Join-Path $script:Pkg 'game\mw4vr_cockpits') -Filter *.ini -ErrorAction SilentlyContinue) {
        if (-not $all.ContainsKey("mw4vr_cockpits/$($f.Name)")) { & $add "mw4vr_cockpits/$($f.Name)" $f }
    }
    return , $all
}

# "size path" lines (the headset's files) and "path|size|stamp" lines (what was copied last) -> path -> value
function Read-QuestSize([string]$Text) {
    $have = New-Object 'Collections.Generic.Dictionary[string,long]'([StringComparer]::OrdinalIgnoreCase)
    foreach ($l in $Text -split "`n") { if ($l -match '^(\d+) (?:\./)?(.+)$') { $have[$Matches[2]] = [long]$Matches[1] } }
    return , $have
}
function Read-QuestList([string]$Text) {
    $was = New-Object 'Collections.Generic.Dictionary[string,string]'([StringComparer]::OrdinalIgnoreCase)
    foreach ($l in $Text -split "`n") { $i = $l.IndexOf('|'); if ($i -gt 0) { $was[$l.Substring(0, $i)] = $l.Substring($i + 1) } }
    return , $was
}
function Get-QuestStamp($File) { return "$($File.Length)|$($File.Stamp)" }

# The files to copy: those not there, of another size, or changed on the PC since they were copied. One that is there in
# the right size and in no list (copied by hand, or the list is gone) counts as the same - but for programs.
function Get-QuestWork($Source, $Have, $Was, [bool]$Anew = $false) {
    foreach ($path in $Source.Keys) {
        $f = $Source[$path]
        if ($Have.ContainsKey($path)) {
            if (Test-QuestOwn $path $Anew) { continue }
            # (set anew: what the player may have changed there is copied whatever its size)
            if ($Have[$path] -eq $f.Length -and -not ($Anew -and (Test-QuestOwn $path))) {
                if ($Was.ContainsKey($path)) { if ($Was[$path] -eq (Get-QuestStamp $f)) { continue } }
                elseif ($path -notmatch '\.(dll|exe)$') { continue }
            }
        }
        $path
    }
}
# ... in parts adb can be given at once: files of one folder, so many that the command line holds them
function Split-QuestWork($Source, [string[]]$Paths) {
    $part = $null
    foreach ($path in $Paths) {
        $cut = $path.LastIndexOf('/')
        $dir = if ($cut -ge 0) { $path.Substring(0, $cut) } else { '' }
        # (adb keeps the file's name: one that has another name on the PC would need a part of its own)
        $long = $Source[$path].FullName.Length + 3
        if (-not $part -or $part.Dir -ne $dir -or $part.Chars + $long -gt 24000 -or $part.Bytes -gt 300MB) {
            if ($part) { $part }
            $part = [pscustomobject]@{ Dir = $dir; Paths = New-Object Collections.Generic.List[string]; Chars = 0; Bytes = [long]0 }
        }
        $part.Paths.Add($path); $part.Chars += $long; $part.Bytes += $Source[$path].Length
    }
    if ($part) { $part }
}

# ---- settings -----------------------------------------------------------------------------------
# sets the lines of an overlay (defaults\quest) in an .ini's text; comments and all other lines stay
function Set-QuestIni([string[]]$Lines, [string[]]$Overlay) {
    $want = [ordered]@{}; $sec = ''
    foreach ($l in $Overlay) {
        if ($l -match '^\s*\[(.+?)\]') { $sec = $Matches[1].ToLower(); if (-not $want.Contains($sec)) { $want[$sec] = [ordered]@{} } }
        elseif ($l -match '^\s*([^;=\s][^=]*?)\s*=(.*)$') { $want[$sec][$Matches[1].ToLower()] = "$($Matches[1])=$($Matches[2].Trim())" }
    }
    $out = New-Object Collections.Generic.List[string]
    $sec = ''; $seen = @{}; $done = @{}
    # at a section's end what it did not have is added - before the empty lines there
    $close = {
        if (-not $want.Contains($sec) -or $done[$sec]) { return }
        $done[$sec] = 1
        $at = $out.Count
        while ($at -gt 0 -and -not $out[$at - 1].Trim()) { $at-- }
        foreach ($k in $want[$sec].Keys) { if (-not $seen["$sec|$k"]) { $out.Insert($at, $want[$sec][$k]); $at++ } }
    }
    # (a section that is there twice: Windows reads the first)
    foreach ($l in $Lines) {
        if ($l -match '^\s*\[(.+?)\]') { . $close; $sec = $Matches[1].ToLower() }
        elseif ($l -match '^\s*([^;=\s][^=]*?)\s*=' -and $want.Contains($sec) -and $want[$sec].Contains($Matches[1].ToLower())) {
            $k = $Matches[1].ToLower()
            $seen["$sec|$k"] = 1
            $l = $want[$sec][$k]
        }
        $out.Add($l)
    }
    . $close
    foreach ($s in $want.Keys) {
        if ($done[$s]) { continue }
        $out.Add(''); $out.Add("[$s]")
        foreach ($k in $want[$s].Keys) { $out.Add($want[$s][$k]) }
    }
    return $out.ToArray()
}
function New-QuestIni([string]$Base, [string]$Overlay, [string]$To) {
    $enc = [Text.Encoding]::Default
    [IO.File]::WriteAllLines($To, [string[]](Set-QuestIni ([IO.File]::ReadAllLines($Base, $enc)) ([IO.File]::ReadAllLines($Overlay, $enc))), $enc)
}

# ---- the headset --------------------------------------------------------------------------------
# What stands in the way ('' = nothing)
function Test-Quest {
    $r = Invoke-Adb @('shell', "dumpsys package $script:QuestApp | grep -m1 versionName; getprop ro.product.model; ps -A | grep -c '[M]W4Mercs'")
    if ($r.Out -notmatch 'versionName=(\S+)') { return 'WinlatorXR is not installed on the headset.' }
    $v = $Matches[1]
    Say "Headset: $((($r.Out -split "`n") | Where-Object { $_ -match '^Quest' }) -join ' '), WinlatorXR $v."
    if ($v -ne $script:QuestTried) { Say "  (MW4VR was tried with WinlatorXR $script:QuestTried - another version should work, but is not tested.)" }
    if ($r.Out.Trim() -notmatch '(^|\n)0$') { return 'The game is running on the headset - end it there first.' }
    return ''
}
# WinlatorXR's own 32-bit OpenXR runtime, taken out of the app as it is installed on the headset
function Install-QuestRuntime {
    $apk = (Invoke-Quest "pm path $script:QuestApp | grep -m1 base.apk").Trim() -replace '^package:', ''
    $to = Format-QuestPath "$script:QuestTo/openxr_wxr32.dll"
    $r = Invoke-Adb @('shell', "unzip -p $(Format-QuestPath $apk) assets/pcvr/oxrwxr/openxr_wxr32.dll > $to.new && [ `$(stat -c %s $to.new) -gt 50000 ] && mv -f $to.new $to")
    if ($r.Code) {
        [void](Invoke-Adb @('shell', "rm -f $to.new"))
        throw "this WinlatorXR has no 32-bit OpenXR runtime where it is looked for - MW4VR was tried with $script:QuestTried"
    }
    Say 'The OpenXR runtime of WinlatorXR is beside the game.'
}

function Copy-QuestGame([string]$Folder, [bool]$Anew = $false) {
    if (-not (Test-Game $Folder)) { throw 'MW4Mercs.exe is not in this folder.' }
    foreach ($f in 'mw4hook.dll', 'version.dll', 'mw4hook.ini') {
        if (-not (Test-Path (Join-Path $Folder $f))) { throw "$f is not in the game's folder: install MW4Engine DX11 and start the game once on the PC." }
    }
    $why = Test-Quest
    if ($why) { throw $why }
    $to = Format-QuestPath $script:QuestTo
    Say 'Comparing the files ...'
    $source = Get-QuestSource $Folder
    [void](Invoke-Quest "mkdir -p $to")
    $have = Read-QuestSize (Invoke-Quest "cd $to && find . -type f -exec stat -c '%s %n' {} +")
    $was = Read-QuestList (Invoke-Quest "cat $to/$script:QuestList 2>/dev/null; true")
    $work = @(Get-QuestWork $source $have $was $Anew)
    $bytes = [long]0; foreach ($p in $work) { $bytes += $source[$p].Length }
    $free = [long]((Invoke-Quest "df -k $to | tail -n 1") -split '\s+')[3] * 1024
    Say ("{0} files, {1} to copy ({2:N1} GB); free on the headset: {3:N0} GB." -f $source.Count, $work.Count, ($bytes / 1GB), ($free / 1GB))
    if ($free -lt $bytes + 2GB) { throw 'there is not enough room on the headset.' }

    $dirs = @($work | ForEach-Object { $i = $_.LastIndexOf('/'); if ($i -gt 0) { $_.Substring(0, $i) } } | Sort-Object -Unique)
    for ($i = 0; $i -lt $dirs.Count; $i += 50) {
        [void](Invoke-Quest ("cd $to && mkdir -p " + (($dirs[$i..([Math]::Min($i + 49, $dirs.Count - 1))] | ForEach-Object { Format-QuestPath $_ }) -join ' ')))
    }
    $tmp = Join-Path ([IO.Path]::GetTempPath()) ('mw4vr_quest_' + [Guid]::NewGuid().ToString('N'))
    [void](New-Item -ItemType Directory $tmp)
    try {
        # The list goes along after every part: a copy that was cut off goes on where it was.
        $list = Join-Path $tmp $script:QuestList
        $save = {
            [IO.File]::WriteAllText($list, (($was.Keys | Sort-Object | ForEach-Object { "$_|$($was[$_])" }) -join "`n") + "`n", (New-Object Text.UTF8Encoding($false)))
            Send-QuestFile $list "$script:QuestTo/$script:QuestList"
        }
        foreach ($p in $source.Keys) { if ($have.ContainsKey($p) -and $have[$p] -eq $source[$p].Length -and -not $was.ContainsKey($p) -and $p -notmatch '\.(dll|exe)$') { $was[$p] = Get-QuestStamp $source[$p] } }
        $sent = [long]0; $n = 0; $told = [Diagnostics.Stopwatch]::StartNew()
        foreach ($part in @(Split-QuestWork $source $work)) {
            foreach ($p in $part.Paths) { [void]$was.Remove($p) } # (cut off within this part: its files are copied again)
            Send-QuestFile @($part.Paths | ForEach-Object { $source[$_].FullName }) ("$script:QuestTo/$($part.Dir)".TrimEnd('/') + '/')
            foreach ($p in $part.Paths) { $was[$p] = Get-QuestStamp $source[$p] }
            $sent += $part.Bytes; $n += $part.Paths.Count
            if ($told.ElapsedMilliseconds -gt 4000 -or $n -eq $work.Count) {
                Say ("  {0} of {1} files, {2:N1} of {3:N1} GB" -f $n, $work.Count, ($sent / 1GB), ($bytes / 1GB))
                & $save
                $told.Restart()
            }
        }
        & $save

        # the settings: made for the headset once; later the player's there, with what is new added
        foreach ($s in @(@('mw4vr.ini', (Join-Path $script:Pkg 'game\mw4vr.ini')), @('mw4hook.ini', (Join-Path $Folder 'mw4hook.ini')))) {
            $name = $s[0]; $made = Join-Path $tmp $name
            New-QuestIni $s[1] (Join-Path $script:Pkg "quest\$name") $made
            if (-not $Anew -and $have.ContainsKey($name)) {
                $theirs = Join-Path $tmp "there_$name"
                $r = Invoke-Adb @('pull', "$script:QuestTo/$name", $theirs)
                if ($r.Code) { throw "$name on the headset cannot be read: $("$($r.Out)$($r.Err)".Trim())" }
                $new = @(Merge-Ini $made $theirs)
                if (-not $new.Count) { Say "$($name): your settings on the headset are kept."; continue }
                Say "$($name): your settings on the headset are kept, new ones added: $($new -join ', ')."
                $made = $theirs
            } else { Say "$($name): set for the headset." }
            Send-QuestFile $made "$script:QuestTo/$name.new"
            [void](Invoke-Quest "cd $to && mv -f $name.new $name")
        }
    } finally { Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue }
    Install-QuestRuntime

    # (adb's own word for it was good; the sizes are looked at all the same)
    $have = Read-QuestSize (Invoke-Quest "cd $to && find . -type f -exec stat -c '%s %n' {} +")
    $bad = @($work | Where-Object { -not $have.ContainsKey($_) -or $have[$_] -ne $source[$_].Length })
    if ($bad.Count) { throw "$($bad.Count) files did not arrive whole ($($bad[0]), ...) - copy once more" }
    Say 'The game is on the headset.'
}

if ($Copy) {
    if ($Log) { $script:LogTo = $Log; $script:Say = { param($t) [IO.File]::AppendAllText($script:LogTo, "$t`r`n", (New-Object Text.UTF8Encoding($false))) } }
    $script:AdbExe = $Adb; $script:AdbSerial = $Serial
    try { Copy-QuestGame $Game ([bool]$Fresh) } catch { Say "FAILED: $($_.Exception.Message)"; exit 1 }
    exit 0
}
if ($functionsOnly) { return }

# ---- the window ---------------------------------------------------------------------------------
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$look = $false
try {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Mw4vrQuestLook {
    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr h, int attr, ref int v, int size);
    public static void DarkTitle(IntPtr h) { try { int on = 1; DwmSetWindowAttribute(h, 20, ref on, 4); } catch { } }
    [DllImport("user32.dll")] static extern bool SetProcessDPIAware();
    public static void Sharp() { try { SetProcessDPIAware(); } catch { } }
}
'@
    [Mw4vrQuestLook]::Sharp()
    $look = $true
} catch { $look = $false }
$gr = [Drawing.Graphics]::FromHwnd([IntPtr]::Zero)
$dpi = $gr.DpiX / 96.0
$gr.Dispose()
[Windows.Forms.Application]::EnableVisualStyles()
# (the colours of the setup's window)
function Get-Hue([string]$Hex) { return [Drawing.ColorTranslator]::FromHtml($Hex) }
$hue = @{
    Bg = Get-Hue '#0c1013'; Panel = Get-Hue '#141a1e'; Line = Get-Hue '#2a3238'; Text = Get-Hue '#d9dfe3'; Dim = Get-Hue '#98a3ab'
    Hud = Get-Hue '#3dff55'; Amber = Get-Hue '#ffb43d'; Bad = Get-Hue '#ff7062'; Ink = Get-Hue '#060b08'
}
$face = 'Segoe UI'; $facePt = 9
$try = New-Object Drawing.Font('Bahnschrift', 9.5)
if ($try.Name -eq 'Bahnschrift') { $face = 'Bahnschrift'; $facePt = 9.5 }
$try.Dispose()
$f = New-Object Windows.Forms.Form
$f.Text = 'MW4VR on the Quest'
$f.AutoScaleMode = 'None'
$f.ClientSize = New-Object Drawing.Size(720, 640)
$f.StartPosition = 'CenterScreen'; $f.FormBorderStyle = 'FixedDialog'; $f.MaximizeBox = $false
$f.Font = New-Object Drawing.Font($face, $facePt)
$f.BackColor = $hue.Bg; $f.ForeColor = $hue.Text
function Add-Part($c, [int]$x, [int]$y, [int]$w, [int]$h, [string]$text) {
    $c.SetBounds($x, $y, $w, $h); $c.Text = $text
    $f.Controls.Add($c)
    return $c
}
function Add-Text([int]$y, [string]$text, [int]$h = 18, [bool]$bold = $false) {
    $l = Add-Part (New-Object Windows.Forms.Label) 14 $y 692 $h $text
    if ($bold) { $l.Font = New-Object Drawing.Font($face, $facePt, [Drawing.FontStyle]::Bold); $l.ForeColor = $hue.Hud }
    return $l
}
[void](Add-Text 12 'MechWarrior 4 on a Quest 3 without a PC: the game is copied to the headset and runs there in WinlatorXR, a free app.' 18)
[void](Add-Text 40 '1. The game, as it is on this PC (with MW4Engine DX11, started once)' 18 $true)
$tGame = Add-Part (New-Object Windows.Forms.TextBox) 14 60 600 23 ''
$bGame = Add-Part (New-Object Windows.Forms.Button) 620 59 86 25 'Browse...'
$lGame = Add-Text 86 ''
[void](Add-Text 112 '2. The headset: developer mode on, connected by cable, and this PC allowed in the headset' 18 $true)
[void](Add-Text 132 'adb.exe of Android''s "SDK Platform-Tools" (SideQuest and the Meta Quest Developer Hub bring one along):')
$tAdb = Add-Part (New-Object Windows.Forms.TextBox) 14 152 600 23 ''
$bAdb = Add-Part (New-Object Windows.Forms.Button) 620 151 86 25 'Browse...'
$lAdb = Add-Text 178 '' 34
$bLook = Add-Part (New-Object Windows.Forms.Button) 14 214 110 25 'Look again'
$bGetAdb = Add-Part (New-Object Windows.Forms.Button) 132 214 190 25 'Download page of adb'
$bGetApp = Add-Part (New-Object Windows.Forms.Button) 330 214 210 25 'Download page of WinlatorXR'
[void](Add-Text 252 '3. Copy' 18 $true)
$cFresh = Add-Part (New-Object Windows.Forms.CheckBox) 14 272 690 20 'Set the settings on the headset anew (else yours there are kept; your pilots stay in any case)'
$bGo = Add-Part (New-Object Windows.Forms.Button) 14 300 190 30 'Copy to the headset'
$bHow = Add-Part (New-Object Windows.Forms.Button) 212 300 190 30 'What to do in the headset'
$bClose = Add-Part (New-Object Windows.Forms.Button) 586 300 120 30 'Close'
$box = Add-Part (New-Object Windows.Forms.TextBox) 14 342 692 286 ''
$box.Multiline = $true; $box.ReadOnly = $true; $box.ScrollBars = 'Vertical'
foreach ($c in $f.Controls) {
    if ($c -is [Windows.Forms.Button]) {
        $c.FlatStyle = 'Flat'; $c.UseVisualStyleBackColor = $false; $c.BackColor = $hue.Panel; $c.ForeColor = $hue.Text
        $c.FlatAppearance.BorderColor = $hue.Line; $c.FlatAppearance.MouseOverBackColor = $hue.Line
    } elseif ($c -is [Windows.Forms.TextBox]) { $c.BorderStyle = 'FixedSingle'; $c.BackColor = $hue.Panel; $c.ForeColor = $hue.Text }
    elseif ($c -is [Windows.Forms.CheckBox]) { $c.FlatStyle = 'Flat' }
}
$box.Font = New-Object Drawing.Font('Consolas', 8.5); $box.ForeColor = $hue.Dim
$bGo.BackColor = $hue.Hud; $bGo.ForeColor = $hue.Ink
$bGo.Font = New-Object Drawing.Font($face, $facePt, [Drawing.FontStyle]::Bold)
if ($dpi -ne 1) { $f.Scale((New-Object Drawing.SizeF($dpi, $dpi))) }
if ($look) { [Mw4vrQuestLook]::DarkTitle($f.Handle) }
$script:Say = { param($t) $box.AppendText($t + "`r`n") }

$script:Job = $null; $script:JobOut = ''; $script:JobPos = [long]0; $script:Ready = $false
function Update-Go { $bGo.Enabled = $script:Ready -and (Test-Game $tGame.Text.Trim()) -and -not $script:Job }
function Show-QuestGame {
    $g = $tGame.Text.Trim()
    if (-not (Test-Game $g)) { $lGame.Text = 'MW4Mercs.exe is not in this folder.'; $lGame.ForeColor = $hue.Bad }
    elseif ((Get-HookState $g) -eq 'none') { $lGame.Text = 'Found the game, but no mw4hook.dll: install MW4Engine DX11 first.'; $lGame.ForeColor = $hue.Bad }
    else { $lGame.Text = 'Found the game and MW4Engine DX11.'; $lGame.ForeColor = $hue.Hud }
    Update-Go
}
function Show-QuestHeadset {
    $script:Ready = $false
    $script:AdbSerial = ''
    $script:AdbExe = $tAdb.Text.Trim()
    $lAdb.ForeColor = $hue.Bad
    if (-not ($script:AdbExe -and (Test-Path -LiteralPath $script:AdbExe -PathType Leaf))) {
        $lAdb.Text = 'adb.exe was not found. Download the platform tools, unpack them and choose adb.exe.'
        Update-Go; return
    }
    $lAdb.Text = 'Looking for the headset ...'; $lAdb.ForeColor = $hue.Dim; $f.Refresh()
    try { $all = @(Read-DeviceList (Invoke-Adb @('devices', '-l')).Out) } catch { $all = @(); Say "adb: $($_.Exception.Message)" }
    $quest = @($all | Where-Object { $_.State -eq 'device' -and $_.Model -like 'Quest*' })
    $lAdb.ForeColor = $hue.Bad
    if ($quest.Count -gt 1 -and @($quest | Where-Object { $_.Serial -notmatch ':' }).Count -eq 1) { $quest = @($quest | Where-Object { $_.Serial -notmatch ':' }) } # (one headset by cable and by air)
    if ($quest.Count -eq 1) {
        $script:AdbSerial = $quest[0].Serial
        $r = Invoke-Adb @('shell', "dumpsys package $script:QuestApp | grep -m1 versionName")
        if ($r.Out -match 'versionName=(\S+)') {
            $lAdb.Text = "$($quest[0].Model) found, WinlatorXR $($Matches[1]) is installed."; $lAdb.ForeColor = $hue.Hud
            if ($Matches[1] -ne $script:QuestTried) { $lAdb.Text += " (Tried with $script:QuestTried - this one is not tested.)"; $lAdb.ForeColor = $hue.Amber }
            $script:Ready = $true
        } else { $lAdb.Text = "$($quest[0].Model) found, but WinlatorXR is not installed on it. Get its .apk from the page below and install it (SideQuest, or: adb install <file>)." }
    } elseif ($quest.Count) { $lAdb.Text = 'More than one headset is connected - leave one.' }
    elseif (@($all | Where-Object { $_.State -eq 'unauthorized' }).Count) { $lAdb.Text = 'The headset waits for you: put it on and allow USB debugging for this PC, then "Look again".' }
    else { $lAdb.Text = 'No headset found. Developer mode on (Meta Horizon app on the phone: the headset''s settings)? Cable in, headset awake?' }
    Update-Go
}
$QuestSteps = @'
In the headset, once:
  1. Open WinlatorXR, Containers, "+". Set the Wine version to Proton-11.0-2-arm64ec (wxr-vr) and leave the rest as it is.
  2. Start the container. In its file manager open drive D:, the folder MW4, and start mw4vr_quest.exe.
     It says "Ready": close the container.
Every time:
  WinlatorXR, Shortcuts, "MW4VR". (The shortcut brings the settings the game needs along.)
Good to know:
  - The first start is slow, and so is each mech's first battle.
  - Controllers: left stick turns the mech and sets the throttle, right stick moves the torso and aims, the triggers fire.
    In a battle keep X and Y held for a second: a page tells what every button does.
    Keyboard and mouse can be connected to the headset by Bluetooth.
  - If the game does not come up: mw4vr_quest.txt and mw4vr.log in the headset's folder Download/MW4 say why.
'@
$tGame.Add_TextChanged({ Show-QuestGame })
$bGame.Add_Click({
    $d = New-Object Windows.Forms.FolderBrowserDialog
    $d.Description = 'The folder of MechWarrior 4: Mercenaries'
    if ($tGame.Text -and (Test-Path $tGame.Text)) { $d.SelectedPath = $tGame.Text }
    if ($d.ShowDialog($f) -eq 'OK') { $tGame.Text = $d.SelectedPath }
})
$bAdb.Add_Click({
    $d = New-Object Windows.Forms.OpenFileDialog
    $d.Filter = 'adb.exe|adb.exe'
    if ($d.ShowDialog($f) -eq 'OK') { $tAdb.Text = $d.FileName; Show-QuestHeadset }
})
$bLook.Add_Click({ if (-not $script:Job) { if (-not $tAdb.Text.Trim()) { $tAdb.Text = Find-Adb }; Show-QuestHeadset } })
$bGetAdb.Add_Click({ Start-Process 'https://developer.android.com/tools/releases/platform-tools' })
$bGetApp.Add_Click({ Start-Process 'https://github.com/WinlatorXR/WinlatorXR/releases' })
$bHow.Add_Click({ Say ''; foreach ($l in $QuestSteps -split "`r?`n") { Say $l } })
$bClose.Add_Click({ $f.Close() })
$f.Add_FormClosing({
    param($s, $ev)
    [void]$s # (the form itself: not needed)
    if ($script:Job -and -not $script:Job.HasExited) {
        if ([Windows.Forms.MessageBox]::Show($f, 'The copy is still running. Stop it? (The next one goes on where it was.)', 'MW4VR', 'YesNo') -ne 'Yes') { $ev.Cancel = $true; return }
        try { $script:Job.Kill() } catch { Write-Verbose "passed over: $($_.Exception.Message)" }
    }
    if ($env:MW4VR_SETUP_TEST) { return }
    $p = Read-PathList
    if (Test-Game $tGame.Text.Trim()) { $p['game'] = $tGame.Text.Trim() }
    if ($script:AdbExe -and (Test-Path -LiteralPath $script:AdbExe)) { $p['adb'] = $script:AdbExe }
    Write-PathList $p
})
$timer = New-Object Windows.Forms.Timer
$timer.Interval = 500
$timer.Add_Tick({
    if (-not $script:Job) { return }
    $over = $script:Job.HasExited # (asked before the log is read: its last lines are read then too)
    try {
        $fs = [IO.File]::Open($script:JobOut, 'Open', 'Read', 'ReadWrite')
        try {
            [void]$fs.Seek($script:JobPos, 'Begin')
            $new = (New-Object IO.StreamReader($fs)).ReadToEnd()
            $script:JobPos = $fs.Length
        } finally { $fs.Close() }
        if ($new) { $box.AppendText($new) }
    } catch { Write-Verbose "passed over: $($_.Exception.Message)" }
    if ($over) {
        $ok = $script:Job.ExitCode -eq 0
        $script:Job = $null
        $timer.Stop()
        if ($ok) { $bHow.PerformClick() } else { Say 'Not finished. "Copy to the headset" goes on where it was.' }
        Update-Go
    }
})
$bGo.Add_Click({
    $script:JobOut = Join-Path $env:TEMP 'mw4vr_quest_copy.txt'
    [IO.File]::WriteAllText($script:JobOut, '')
    $script:JobPos = [long]0
    $a = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', (Format-QuestArgument (Join-Path $PSScriptRoot 'mw4vr_quest.ps1')), '-Copy',
        '-Game', (Format-QuestArgument $tGame.Text.Trim()), '-Adb', (Format-QuestArgument $script:AdbExe),
        '-Serial', (Format-QuestArgument $script:AdbSerial), '-Log', (Format-QuestArgument $script:JobOut))
    if ($cFresh.Checked) { $a += '-Fresh' }
    $script:Job = Start-Process (Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe') -ArgumentList $a -WindowStyle Hidden -PassThru
    Update-Go
    $timer.Start()
})

$saved = Read-PathList
$tGame.Text = if (Test-Game $Game) { $Game } elseif ($saved['game'] -and (Test-Game $saved['game'])) { $saved['game'] } else { '' }
$tAdb.Text = Find-Adb $saved['adb']
Show-QuestGame
$f.Add_Shown({
    Show-QuestHeadset
    if ($env:MW4VR_SETUP_TEST) { # (a test: the window is built and shown, then closed again)
        Write-Host "window ok: $($lGame.Text) | $($lAdb.Text) | copy can be chosen: $($bGo.Enabled)"
        if ($env:MW4VR_SETUP_TEST -like '*.png') {
            $bHow.PerformClick()
            $bmp = New-Object Drawing.Bitmap($f.Width, $f.Height)
            $f.DrawToBitmap($bmp, (New-Object Drawing.Rectangle(0, 0, $f.Width, $f.Height)))
            $bmp.Save($env:MW4VR_SETUP_TEST)
        }
        $f.Close()
    }
})
[void]$f.ShowDialog()
