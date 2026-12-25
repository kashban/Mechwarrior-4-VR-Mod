# MW4VR benchmark: starts the game straight into a battle, lets the mod find the best quality this computer is fast
# enough for (mod/src/cost.cpp: each step of the quality is measured twice, about 50 seconds), and ends the game. The
# step found is set in mw4hook.ini; Ctrl+F8 in a battle changes it, Ctrl+F7 there runs the benchmark again.
# Started by the settings window's button or the setup's, or by itself from the game's folder.
# The battle is started by MW4Engine DX11 ("instant action by code") with one of the player's pilots; that pilot's
# files and the game's options are put back afterwards.
#   -Game <folder>: another game folder than this script's
#   -Map, -Mech: the battle: a map's number in MW4Engine's instant action (1: Eaton - Governor's Mansion, where the mech
#      stands free, a house, trees and grass before it), a mech's name
#   -Run: no window, at once; the result as text (for tests)
#   -NoGui: only the functions (for tests)
param([string]$Game = '', [string]$Map = '1', [string]$Mech = 'Mad Cat', [switch]$Run, [switch]$NoGui)
$ErrorActionPreference = 'Stop'
if (-not $Game) { $Game = $PSScriptRoot }

# the pilot played last, or '' when there is none
function Get-BenchPilot([string]$Game) {
    $d = Get-ChildItem (Join-Path $Game 'Resource\Pilots') -Directory -ErrorAction SilentlyContinue |
        Where-Object { Test-Path (Join-Path $_.FullName 'options.mw4') } |
        Sort-Object { (Get-Item (Join-Path $_.FullName 'options.mw4')).LastWriteTime } -Descending | Select-Object -First 1
    if ($d) { return $d.Name }
    return ''
}

# what the mod wrote: key=value lines -> a table (empty: nothing there yet)
function Read-BenchResult([string]$Path) {
    $r = @{}
    if (Test-Path $Path) {
        foreach ($l in @(Get-Content $Path -ErrorAction SilentlyContinue)) { if ($l -match '^(\w+)=(.*)$') { $r[$Matches[1]] = $Matches[2].Trim() } }
    }
    return $r
}

# the result in words
function Format-BenchResult([hashtable]$R) {
    if ($R['failed']) { return "No result: $($R['failed'])." }
    if (-not $R['step']) { return 'No result.' }
    $n = @("$($R['steps'])" -split ' ')
    $t = "Best quality for this computer: $($R['step']) ($($R['fps']) frames a second). It is set."
    if ($R['reached'] -ne '1' -and $R['step'] -ne 'Low') {
        $t = "$($R['step']) is set ($($R['fps']) frames a second). That is less than wanted, but a lower quality is no faster here: the processor is the limit, not the graphics card."
    } elseif ($R['reached'] -ne '1') {
        $t = "Even Low reaches only $($R['fps']) frames a second. Low is set. A lower resolution or refresh rate in Virtual Desktop, SteamVR or the headset's own app makes it faster."
    }
    if ($n.Count -eq 4) { $t += "`r`n`r`nMax $($n[0])   High $($n[1])   Medium $($n[2])   Low $($n[3])" }
    $t += "`r`nWanted: at least $($R['target'])"
    if ([double]$R['hz'] -gt 0) { $t += " (half of the headset's $($R['hz']) Hz and a reserve)" }
    return $t
}

# what keeps the benchmark from being started, or ''
function Get-BenchHindrance([string]$Game) {
    foreach ($n in 'MW4Mercs.exe', 'mw4hook.dll', 'mw4hook.ini', 'd3d11.dll') {
        if (-not (Test-Path (Join-Path $Game $n))) { return "$n is not in the game's folder - install MW4VR with its setup first." }
    }
    if (Get-Process MW4Mercs -ErrorAction SilentlyContinue) { return 'The game is running - close it first (or press Ctrl+F7 in a battle).' }
    if (-not (Get-BenchPilot $Game)) { return 'There is no pilot yet: start the game once and make one.' }
    return ''
}

# The game's window to the front: behind another one the game runs slower and nothing is measured. Windows lets a
# process do that only after it has had input: a tap on Alt counts. Not a window of the OpenXR simulator's, which
# belongs to the game's process too (tests).
Add-Type -Namespace Mw4vrBench -Name Win -MemberDefinition @'
delegate bool Each(IntPtr h, IntPtr p);
[DllImport("user32.dll")] static extern bool EnumWindows(Each f, IntPtr p);
[DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
[DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
[DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr h, System.Text.StringBuilder s, int n);
[DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
[DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr h);
[DllImport("user32.dll")] static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
// true: it was in front already
public static bool Front(int pid) {
    IntPtr found = IntPtr.Zero;
    EnumWindows(delegate(IntPtr h, IntPtr p) {
        uint of;
        GetWindowThreadProcessId(h, out of);
        if (of != (uint)pid || !IsWindowVisible(h)) return true;
        var c = new System.Text.StringBuilder(256);
        GetClassName(h, c, 256);
        if (c.ToString().StartsWith("OpenXR Simulator")) return true;
        found = h;
        return false;
    }, IntPtr.Zero);
    if (found == IntPtr.Zero) return false;
    if (GetForegroundWindow() == found) return true;
    keybd_event(0x12, 0, 0, UIntPtr.Zero);
    keybd_event(0x12, 0, 2, UIntPtr.Zero);
    SetForegroundWindow(found);
    return false;
}
'@

$script:InFront = 0 # looks at which the game's window was in front, one after another
$script:P = $null; $script:Kept = ''; $script:Since = $null

function Start-Bench([string]$Game, [string]$Map, [string]$Mech) {
    $script:Kept = Join-Path ([IO.Path]::GetTempPath()) ('mw4vr_bench_' + [Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory $script:Kept | Out-Null
    Copy-Item (Join-Path $Game 'Resource\Pilots') (Join-Path $script:Kept 'Pilots') -Recurse
    if (Test-Path (Join-Path $Game 'options.ini')) { Copy-Item (Join-Path $Game 'options.ini') $script:Kept }
    Remove-Item (Join-Path $Game 'mw4vr_bench.txt') -ErrorAction SilentlyContinue
    $env:MW4VR_BENCH = '1'
    $env:MW4HOOK_IA = "pilot=$(Get-BenchPilot $Game);mech=$Mech;map=$Map"
    $env:__COMPAT_LAYER = 'RunAsInvoker' # (no administrator prompt, as mw4vr_start.ps1)
    try { $script:P = Start-Process -FilePath (Join-Path $Game 'MW4Mercs.exe') -WorkingDirectory $Game -PassThru }
    finally { $env:MW4VR_BENCH = $null; $env:MW4HOOK_IA = $null; $env:__COMPAT_LAYER = $null }
    $script:Since = Get-Date; $script:InFront = 0
}

# Looks once: a table when the run is over, however it went, else $null
function Get-BenchState([string]$Game) {
    $r = Read-BenchResult (Join-Path $Game 'mw4vr_bench.txt')
    if ($r.Count) { return $r }
    if ($script:P.HasExited) { return @{ failed = 'the game has ended before the benchmark was done' } }
    # (once it has stayed there for ten seconds it is left to the player, who may want to press "Cancel")
    if ($script:InFront -lt 20) { if ([Mw4vrBench.Win]::Front($script:P.Id)) { $script:InFront++ } else { $script:InFront = 0 } }
    $s = ((Get-Date) - $script:Since).TotalSeconds
    if ($s -gt 240) { return @{ failed = "nothing after $([int]$s) seconds - is the headset connected?" } }
    return $null
}

# Ends the game that was started and puts the pilots and the options back. '' or what went wrong
function Stop-Bench([string]$Game) {
    if ($script:P) {
        for ($i = 0; $i -lt 120 -and -not $script:P.HasExited; $i++) {
            try { $script:P.Kill() } catch { Write-Verbose "passed over: $($_.Exception.Message)" }
            [void]$script:P.WaitForExit(500)
        }
        if (-not $script:P.HasExited) { return "The game does not end. Your pilots as they were are in $($script:Kept)." }
        $script:P = $null
    }
    if ($script:Kept -and (Test-Path $script:Kept)) {
        Copy-Item (Join-Path $script:Kept 'Pilots\*') (Join-Path $Game 'Resource\Pilots') -Recurse -Force
        $o = Join-Path $script:Kept 'options.ini'
        if (Test-Path $o) { Copy-Item $o (Join-Path $Game 'options.ini') -Force }
        Remove-Item $script:Kept -Recurse -Force
    }
    $script:Kept = ''
    return ''
}

if ($NoGui) { return }

if ($Run) {
    $why = Get-BenchHindrance $Game
    if ($why) { Write-Host $why; exit 2 }
    $r = $null; $bad = ''
    try {
        Start-Bench $Game $Map $Mech
        while (-not $r) { Start-Sleep -Milliseconds 500; $r = Get-BenchState $Game }
        Start-Sleep -Seconds 2 # (the last of the mod's files)
    } finally { $bad = Stop-Bench $Game }
    Write-Host (Format-BenchResult $r)
    if ($bad) { Write-Host $bad }
    exit $(if ($r['step'] -and -not $bad) { 0 } else { 1 })
}

# ---- the window ---------------------------------------------------------------------------------
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
[Windows.Forms.Application]::EnableVisualStyles()
function Get-Hue([string]$Hex) { return [Drawing.ColorTranslator]::FromHtml($Hex) }
$f = New-Object Windows.Forms.Form
$f.Text = 'MW4VR Benchmark'
$f.AutoScaleMode = 'None'
$f.ClientSize = New-Object Drawing.Size(560, 330)
$f.FormBorderStyle = 'FixedDialog'; $f.MaximizeBox = $false; $f.StartPosition = 'CenterScreen'
$f.BackColor = Get-Hue '#0c1013'; $f.ForeColor = Get-Hue '#d9dfe3'
$f.Font = New-Object Drawing.Font('Segoe UI', 10)
$text = New-Object Windows.Forms.Label
$text.Location = New-Object Drawing.Point(18, 16); $text.Size = New-Object Drawing.Size(524, 250)
$text.Text = "Finds the best quality your computer is fast enough for.`r`n`r`n" +
    "1. Connect the headset as you do to play, with the settings you play with (resolution, refresh rate, a laptop on its power supply).`r`n" +
    "2. Press Start and put the headset on.`r`n" +
    "3. The game starts into a battle by itself. Touch nothing; look about as you like. The pictures change now and then.`r`n`r`n" +
    "It takes about two minutes. Then the game ends, the result is shown here and the quality is set. In a battle Ctrl+F8 changes it, and Ctrl+F7 runs the benchmark again."
$bStart = New-Object Windows.Forms.Button
$bStart.Text = 'Start'; $bStart.SetBounds(18, 282, 130, 32)
$bEnd = New-Object Windows.Forms.Button
$bEnd.Text = 'Close'; $bEnd.SetBounds(412, 282, 130, 32)
foreach ($b in $bStart, $bEnd) {
    $b.FlatStyle = 'Flat'; $b.UseVisualStyleBackColor = $false
    $b.BackColor = Get-Hue '#141a1e'; $b.FlatAppearance.BorderColor = Get-Hue '#2a3238'
}
$bStart.BackColor = Get-Hue '#3dff55'; $bStart.ForeColor = Get-Hue '#060b08'
$f.Controls.AddRange(@($text, $bStart, $bEnd))

$timer = New-Object Windows.Forms.Timer
$timer.Interval = 500
function Complete-Bench([hashtable]$R) {
    $timer.Stop()
    Start-Sleep -Seconds 2 # (the last of the mod's files)
    $bad = Stop-Bench $Game
    $text.Text = (Format-BenchResult $R) + $(if ($bad) { "`r`n`r`n$bad" } else { '' })
    $bStart.Text = 'Again'; $bStart.Enabled = $true; $bEnd.Text = 'Close'
    $f.Activate()
}
$timer.Add_Tick({
    $r = Get-BenchState $Game
    if ($r) { Complete-Bench $r }
    else { $text.Text = "Running for $([int]((Get-Date) - $script:Since).TotalSeconds) seconds. Put the headset on and touch nothing.`r`n`r`nCancel ends the game; your settings stay as they were." }
})
$bStart.Add_Click({
    $why = Get-BenchHindrance $Game
    if ($why) { $text.Text = $why; return }
    $bStart.Enabled = $false; $bEnd.Text = 'Cancel'
    try { Start-Bench $Game $Map $Mech; $timer.Start() } catch { Complete-Bench @{ failed = $_.Exception.Message } }
})
$bEnd.Add_Click({ if ($timer.Enabled) { Complete-Bench @{ failed = 'cancelled' } } else { $f.Close() } })
$f.Add_FormClosing({ if ($timer.Enabled) { $timer.Stop(); [void](Stop-Bench $Game) } })
if ($env:MW4VR_BENCH_TEST) { # (a test: the window is built and shown, then closed again; a .png: its picture)
    $f.Add_Shown({
        Write-Host 'benchmark window ok'
        if ($env:MW4VR_BENCH_TEST -like '*.png') {
            $bmp = New-Object Drawing.Bitmap($f.Width, $f.Height)
            $f.DrawToBitmap($bmp, (New-Object Drawing.Rectangle(0, 0, $f.Width, $f.Height)))
            $bmp.Save($env:MW4VR_BENCH_TEST)
        }
        $f.Close()
    })
}
[void]$f.ShowDialog()
