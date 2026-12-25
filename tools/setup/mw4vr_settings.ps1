# MW4VR settings: a window for mw4vr.ini - a setting with a name, what its comment in the file says, and a tick
# box, a list or a field for its value. Started by mw4vr_settings.cmd from the game's folder, or by the setup's
# button. It opens with the few settings a player needs; "Show advanced settings" brings the rest.
# The text's size: the slider and the - / + buttons at the top, Ctrl with the mouse wheel, Ctrl with + / - / 0
# (100 to 200 per cent; remembered in mw4vr_settings.view beside the ini).
# Which page a key is on, its name and how its value is shown: the table below. A key a later version adds and
# the table does not know shows up by itself, on the page "Other" of the advanced settings.
#   -Ini <file>: another mw4vr.ini than the one beside this script
#   -NoGui: only the functions (for tests):  . .\mw4vr_settings.ps1 -NoGui
param([string]$Ini = '', [switch]$NoGui)
$ErrorActionPreference = 'Stop'
if (-not $Ini) { $Ini = Join-Path $PSScriptRoot 'mw4vr.ini' }

# page | key ("section|key" outside [vr]) | name | S = also among the simple settings, A = advanced |
# check, choice or text | what it does, in a sentence or two (the file's comment is behind the row's "i")
$script:Layout = @(@'
Quality|quality|step|Quality|S|choice|How much the renderer draws. Slow picture: try High first. Works at once in a running game. In a battle: Ctrl+F8.
Quality|own|ssgi|Own: indirect light|S|check|SSGI: light thrown back by the ground and walls. Costs the most.
Quality|own|water_reflection|Own: water reflection|S|text|How strongly water mirrors the world, 0 to 1. 0 = not at all: much faster beside water.
Quality|own|water_reflection_scale|Own: reflection size|S|text|Size of the mirror image, 0.5 or 1. 0.5 = nearly as good and much faster.
Quality|own|ssao|Own: shade in corners|S|check|SSAO: darker corners and edges.
Quality|own|clutter|Own: grass and trees|S|check|MW4Engine's grass, stones, shrubs and additional trees. The game's own trees stay.
Quality|own|clutter_density|Own: how dense|S|text|1 = as MW4Engine has it, 0.5 = half as many.
Picture|render_height|Render height|S|text|Picture height in pixels. auto = what the headset asks for. Lower = faster and less sharp. Needs a restart.
Picture|edge_aa|Smooth edges|S|check|Staircase edges in the picture are smoothed: they crawl less as the head moves. Small writing gets a little softer.
Picture|temporal_aa|Calm leaves and grass|S|check|Each picture is mixed with the ones before: leaves, grass and thin things flicker less, the picture gets a little softer.
Picture|temporal_aa_share|New picture's share|S|text|0.02 to 1. Less = calmer and softer, more = sharper and more flicker. Default 0.1.
Picture|temporal_aa_sharpen|Sharpen after mixing|S|text|0 to 2. 0 = not sharpened, more = crisper and a little more flicker. Default 0.5.
Picture|fov_scale|Field of view|S|text|Rendered field of view against the headset's. Smaller = sharper, narrower view.
Seat and size|seat_forward_m|Seat forward|S|text|Moves the seat forward (+) or back (-), in metres. In a battle: Ctrl+Up / Down.
Seat and size|seat_up_m|Seat up|S|text|Moves the seat up (+) or down (-), in metres. In a battle: Ctrl+Right / Left.
Seat and size|world_scale|World scale|S|text|How large the world looks. Larger value = smaller world. In a battle: Ctrl+Shift+Ins / Del.
Seat and size|cockpit_scale|Cockpit scale|S|text|How large the cockpit looks. Larger value = smaller cockpit. In a battle: Ctrl+Ins / Del.
Seat and size|cockpit_range_m|Cockpit range|A|text|Everything nearer than this many metres counts as cockpit.
Seat and size|mech_profiles|A profile for each mech|A|check|Each mech keeps its own seat, cockpit scale and HUD places.
HUD|hud_layer|Floating HUD|S|check|The HUD floats before you, fixed to the mech. Off = it is left in the picture.
HUD|hud_distance_m|Cross-hair distance|S|text|How far away cross-hair and target marks float, in metres. In a battle: Ctrl+PgUp / PgDn.
HUD|menu_scale|Menu size|S|text|Size of the Esc menu in a battle. 0 = no menu screen of its own.
HUD|hud_sway|HUD sways with the steps|S|check|HUD and cockpit sway with the mech's steps.
HUD|hud_sway_gain|Sway strength|A|text|How strongly they sway. 1 = like the game's own cockpit.
HUD|zoom_window_scale|Zoom window size|A|text|Size of the zoom window against the game's picture.
HUD layout|hud_parts|HUD parts as panes|A|check|Radar, damage, weapons and so on as panes you can place. Off = one flat frame.
HUD layout|hud_panel_distance_m|Flat frame distance|A|text|Flat frame only: its distance in metres.
HUD layout|hud_panel_scale|Flat frame size|A|text|Flat frame only: its size (0.2 to 1).
HUD layout|hud_panel_x_m|Flat frame right|A|text|Flat frame only: moved to the right, in metres.
HUD layout|hud_panel_y_m|Flat frame up|A|text|Flat frame only: moved up, in metres.
HUD layout|hud_top|Top strip ends|A|text|Where the HUD picture's top strip ends (0 to 1 of its height).
HUD layout|hud_bottom|Bottom strip begins|A|text|Where the HUD picture's bottom strip begins (0 to 1 of its height).
HUD layout|hud_left|Middle from|A|text|Left side of the HUD picture's far middle (0 to 1 of its width).
HUD layout|hud_right|Middle to|A|text|Right side of the HUD picture's far middle (0 to 1 of its width).
Cockpit|mw5_on|MechWarrior 5 cockpits|S|check|Uses MechWarrior 5 cockpits where one is installed. In a battle: Ctrl+F11.
Cockpit|mw5_cockpit|Cockpit for other mechs|S|text|The cockpit for mechs that have none of their own. Empty = the game's own cockpit.
Cockpit|arms|The mech's arms|S|check|Shows the mech's own arms and weapons beside the cockpit.
Cockpit|arms_swing|Arm swing|A|text|How far the arms swing with the steps, in metres. 0 = not at all.
Cockpit|arms_rigid|Mechs with rigid arms|A|text|Mechs whose arms stay put (names with commas).
Cockpit light|mw5_emissive|Display brightness|A|text|Brightness of the cockpit's lit displays and lamps.
Cockpit light|mw5_ambient|Base light|A|text|Base light in the cockpit (0 to 1).
Cockpit light|mw5_light|World light|A|text|How much of the world's light falls on the cockpit (0 to 1).
Cockpit light|mw5_light_floor|Least light|A|text|The least light that is left, so that it never goes black (0 to 1).
Cockpit light|mw5_light_inside|Light on inner faces|A|text|Share of the world's light on faces that look into the cockpit (0 to 1).
Cockpit light|mw5_shade|Shade in corners|A|text|Shade in corners and gaps (0 to 1).
Cockpit light|mw5_sun|Sun and fire|A|text|The sun, fires and shots light the cockpit (0 to 1).
Cockpit light|mw5_glow|Monitor glow|A|text|Monitors and lamps light what is about them at night. 0 = off.
Cockpit light|mw5_gloss|Gloss|A|text|Gloss on all parts (0 to 1).
Cockpit light|mw5_reflect|Sky reflection|A|text|The sky mirrored on faces seen at a flat angle. 0 = off.
Cockpit light|mw5_paint|Painted metal|A|text|Patches and worn paint on mod cockpits (0 to 1).
Cockpit light|mw5_paint_wear|Paint wear|A|text|How much paint is worn off (0 to 1).
Cockpit screens|mw5_screens|HUD on the monitors|A|check|The cockpit's monitors show parts of the HUD.
Cockpit screens|mw5_glass|HUD on the glass|A|check|What no monitor shows appears on the cockpit's glass.
Cockpit screens|mw5_screen_gain|Monitor brightness|A|text|Brightness of the monitors. 1 = as the HUD is.
Cockpit screens|mw5_screen_red_boost|Red boost|A|text|Dark red on the monitors is shown up to this many times brighter.
Recording|rec_fps|Pictures a second|S|text|Pictures a second in the video (10 to 120). Ctrl+F5 begins and ends a video.
Recording|rec_bitrate_mbps|Data rate|S|text|Data rate in Mbit/s. 0 = chosen by the picture's size.
Recording|rec_hud|HUD in the video|S|check|The video shows the HUD too.
Recording|rec_audio|Sound in the video|S|check|The video has the game's sound.
Recording|rec_light|Recording light|A|check|A red light beside the cross-hair while a video runs.
General|tracking|Head tracking|S|check|The view follows your head (Ctrl+Home recentres). Off = a fixed screen.
General|mouse_capture|Keep the cursor in the window|S|check|Keeps the mouse cursor inside the game's window in a battle.
General|sound_keep|Sound outlives its device|A|check|The game goes on when its audio device goes (the headset asleep) and plays on the device Windows uses then. Needs a restart.
General|help_size|Help page size|S|text|Size of the help page (Ctrl+F1), 30 to 96 per cent.
General|help_pause|Help page pauses the game|A|check|The game waits while the help page is up.
General|help_clock|Pause hidden from the game|A|check|The game does not notice the time the help page was up.
Troubleshooting|world_turn|Smooth turning|A|choice|Keeps the picture smooth when the game is slower than the headset. Switch it off only if the headset shows no picture or a worse one. Needs a restart.
Troubleshooting|world_move|Smooth moving things|A|choice|Carries on mechs and vehicles that move, too. Switch it off only if they look wrong. Needs a restart.
Troubleshooting|mark_move|Smooth target box|A|check|The box on a target goes on with the target. Switch it off only if it looks wrong. Needs a restart.
Troubleshooting|debug|level|Full log|A|check|Writes everything into mw4vr.log and more files beside it. For reporting faults.
'@ -split '\r?\n' | Where-Object { $_.Trim() })
# keys with a few values to choose from: value -> what it means
$script:Choices = @{
    'quality|step' = [ordered]@{
        'Max' = 'Max - everything'
        'High' = 'High - no indirect light, smaller water reflection'
        'Medium' = 'Medium - also no shade in corners, half the grass'
        'Low' = 'Low - no water reflection, no grass'
        'Own' = 'Own - the values below'
    }
    'world_turn' = [ordered]@{
        '1' = '1 - on'
        '0' = '0 - off: every frame as the game has it'
        '2' = '2 - the thread alone, nothing carried on (to compare)'
    }
    'world_move' = [ordered]@{
        '1' = '1 - on'
        '0' = '0 - off'
        '2' = '2 - on, and coloured by how far a thing goes (to look into it)'
    }
}
# Keys the window does not show. They stay in the file and work as before.
#  - what was made to compare one way with another and has one value that is right; a file from an older version
#    still has these lines (the setup keeps a player's file and only adds to it)
#  - what only the mod's own way of drawing reads (a MW4Engine without its interface, or [vr] api=0)
#  - enabled: the mod is switched off by taking it out, not here
$script:Hidden = @(
    'enabled'
    'double_draw', 'fog_cull', 'load_hold', 'water_both_eyes', 'half_rate', 'mech_auto_fit'
    'cockpit_mask', 'world_walk', 'world_outside'
    'hud_twist_rect', 'hud_twist_shift', 'hud_cross_rect', 'hud_cross_scale'
    'mw5_linear_output', 'mw5_depth_front'
    'arms_side', 'arms_low', 'arms_deep', 'arms_wide', 'arms_above', 'arms_near', 'arms_all'
    'replay_right', 'hud_extra_width', 'zoom_scale', 'mw5_reversed_depth', 'cam_planes', 'cam_keep', 'cam_local'
    'mech_reproject'
)

# The quality's steps, as mod/src/core.h has them (MC_QUALITY; tests/test_settings.py compares the two). They are
# settings of MW4Engine's mw4hook.ini; the player's own values are kept in mw4vr.ini, [quality] own.
$script:Quality = [ordered]@{
    'Max' = 'ssgi=1 water_reflection=1.0 water_reflection_scale=1.0 ssao=1 clutter=1 clutter_density=1.0'
    'High' = 'ssgi=0 water_reflection=1.0 water_reflection_scale=0.5 ssao=1 clutter=1 clutter_density=1.0'
    'Medium' = 'ssgi=0 water_reflection=1.0 water_reflection_scale=0.5 ssao=0 clutter=1 clutter_density=0.5'
    'Low' = 'ssgi=0 water_reflection=0 water_reflection_scale=0.5 ssao=0 clutter=0 clutter_density=0.5'
}
# "key=value key=value" -> a table in that order
function ConvertFrom-QualityText([string]$Text) {
    $t = [ordered]@{}
    foreach ($p in ($Text -split '\s+')) { if ($p -match '^(\w+)=(\S*)$') { $t[$Matches[1]] = $Matches[2] } }
    return $t
}
function Test-Number([string]$Text) {
    $x = 0.0
    return [double]::TryParse($Text, [Globalization.NumberStyles]'AllowDecimalPoint', [Globalization.CultureInfo]::InvariantCulture, [ref]$x)
}
function ConvertTo-Number([string]$Text) { if (Test-Number $Text) { return [double]::Parse($Text, [Globalization.CultureInfo]::InvariantCulture) } return -1.0 }
# (a file's bytes as they are, whatever its encoding: only the values change)
$script:Bytes = [Text.Encoding]::GetEncoding(28591)
$script:QualityLine = '(?m)^([ \t]*{0}[ \t]*=[ \t]*)([^\r\n]*?)([ \t]*\r?)$'
# Step (Max ... Low, or Own) and Own (a table of the values) from mw4hook.ini and mw4vr.ini; $null: mw4hook.ini is
# not there or lacks one of the settings
function Read-Quality([string]$Hook, [string]$Path) {
    if (-not (Test-Path $Hook)) { return $null }
    $text = [IO.File]::ReadAllText($Hook, $script:Bytes)
    $now = [ordered]@{}
    foreach ($k in (ConvertFrom-QualityText $script:Quality['Max']).Keys) {
        $m = [regex]::Match($text, ($script:QualityLine -f $k))
        if (-not $m.Success) { return $null }
        $now[$k] = $m.Groups[2].Value
    }
    $step = 'Own'
    foreach ($q in $script:Quality.Keys) {
        $want = ConvertFrom-QualityText $script:Quality[$q]
        if (-not @($want.Keys | Where-Object { (ConvertTo-Number $want[$_]) -ne (ConvertTo-Number $now[$_]) }).Count) { $step = $q; break }
    }
    $own = $now
    if ($step -ne 'Own') {
        $kept = @(Read-SettingList $Path | ForEach-Object { $_ } | Where-Object { $_.Section -eq 'quality' -and $_.Key -eq 'own' })[0]
        if ($kept) { $t = ConvertFrom-QualityText $kept.Value; foreach ($k in @($now.Keys)) { if ($t.Contains($k)) { $own[$k] = $t[$k] } } }
    }
    return [pscustomobject]@{ Step = $step; Own = $own }
}
# The step into mw4hook.ini and the own values into mw4vr.ini. An own value that is no number: an error, nothing is
# written.
function Save-Quality([string]$Hook, [string]$Path, [string]$Step, $Own) {
    foreach ($k in $Own.Keys) { if (-not (Test-Number $Own[$k])) { throw "$k must be a number (with a point), not '$($Own[$k])'" } }
    $line = @($Own.Keys | ForEach-Object { "$_=$($Own[$_])" }) -join ' '
    $set = if ($Step -eq 'Own') { $Own } else { ConvertFrom-QualityText $script:Quality[$Step] }
    $text = [IO.File]::ReadAllText($Hook, $script:Bytes)
    $new = $text
    foreach ($k in $set.Keys) {
        $value = $set[$k]
        $new = (New-Object regex ($script:QualityLine -f $k)).Replace($new, { param($m) $m.Groups[1].Value + $value + $m.Groups[3].Value }.GetNewClosure(), 1)
    }
    # (first the player's own values: once the step is written over them they are nowhere else)
    $ini = [IO.File]::ReadAllText($Path, $script:Bytes)
    $sec = New-Object regex '(?im)^[ \t]*\[quality\][^\r\n]*(\r?\n|$)'
    $m = $sec.Match($ini)
    if (-not $m.Success) { $ini = $ini.TrimEnd() + "`r`n`r`n[quality]`r`nown=$line`r`n" }
    else {
        $rest = $ini.Substring($m.Index + $m.Length)
        $end = [regex]::Match($rest, '(?m)^[ \t]*\['); $n = if ($end.Success) { $end.Index } else { $rest.Length }
        $part = $rest.Substring(0, $n); $key = New-Object regex '(?im)^[ \t]*own[ \t]*=[^\r\n]*'
        $part = if ($key.IsMatch($part)) { $key.Replace($part, "own=$line", 1) } else { "own=$line`r`n" + $part }
        $ini = $ini.Substring(0, $m.Index) + "[quality]`r`n" + $part + $rest.Substring($n)
    }
    [IO.File]::WriteAllText($Path, $ini, $script:Bytes)
    if ($new -ne $text) { [IO.File]::WriteAllText($Hook, $new, $script:Bytes) }
}
# the same as rows of the window: entries as Read-SettingList makes them
function Get-QualityEntry($Quality) {
    if (-not $Quality) { return }
    [pscustomobject]@{ Section = 'quality'; Group = 'Quality'; Key = 'step'; Value = $Quality.Step; Note = '' }
    foreach ($k in $Quality.Own.Keys) {
        $v = $Quality.Own[$k]
        if ($k -in 'ssgi', 'ssao', 'clutter') { $v = if ((ConvertTo-Number $v) -eq 0) { '0' } else { '1' } }
        [pscustomobject]@{ Section = 'own'; Group = 'Quality'; Key = $k; Value = $v; Note = '' }
    }
}

# The file's keys in their order: Section, Group (the "; --- heading ---" above them), Key, Value and Note (the
# comment lines above the key, a line each; keys that follow one another without a comment share the first one's).
function Read-SettingList([string]$Path) {
    $list = New-Object Collections.Generic.List[object]
    $sec = ''; $group = 'General'; $note = @(); $last = ''
    foreach ($l in [IO.File]::ReadAllLines($Path, [Text.Encoding]::Default)) {
        if ($l -match '^\s*\[(.+?)\]') {
            $sec = $Matches[1].ToLower(); $note = @(); $last = ''
            if ($sec -ne 'vr') { $group = $sec.Substring(0, 1).ToUpper() + $sec.Substring(1) }
            continue
        }
        if ($l -match '^\s*;\s*-{2,}\s*(.+?)\s*-{2,}\s*$') { $group = $Matches[1]; $note = @(); $last = ''; continue }
        if ($l -match '^\s*;\s?(.*)$') { $note += $Matches[1]; continue }
        if ($l -match '^\s*([^;=\s][^=]*?)\s*=\s*(.*?)\s*$') {
            if (-not $sec) { continue } # (a key before any section is nobody's)
            if ($note.Count) { $last = ($note -join "`n") }
            $list.Add([pscustomobject]@{ Section = $sec; Group = $group; Key = $Matches[1]; Value = $Matches[2]; Note = $last })
            $note = @()
            continue
        }
        if (-not $l.Trim()) { $note = @(); $last = '' }
    }
    return , $list
}

# a key's name in the tables above: the key itself in [vr], "section|key" elsewhere
function Get-SettingId($Entry) {
    if ($Entry.Section -eq 'vr') { return $Entry.Key.ToLower() }
    return "$($Entry.Section)|$($Entry.Key.ToLower())"
}

# The rows the window shows, in the table's order: Page, Label, Kind ('check', 'choice' or 'text'), Simple, Short
# (what it does; '' for a key the table does not know) and Entry. Without -Advanced only the simple settings. A key the table does not know: on the page "Other" among the
# advanced ones, under its own name, a tick box if its value is 0 or 1.
function Get-SettingView($Entries, [switch]$Advanced) {
    $byId = @{}
    foreach ($e in $Entries) { $id = Get-SettingId $e; if (-not $byId.ContainsKey($id)) { $byId[$id] = $e } }
    $view = New-Object Collections.Generic.List[object]
    $known = @{}
    foreach ($l in $script:Layout) {
        $p = $l -split '\|'
        $id = ($p[1..($p.Count - 5)] -join '|')
        $known[$id] = $true
        $simple = ($p[-3] -eq 'S')
        if (-not $byId.ContainsKey($id) -or (-not $simple -and -not $Advanced)) { continue }
        $view.Add([pscustomobject]@{ Page = $p[0]; Label = $p[-4]; Kind = $p[-2]; Simple = $simple; Short = $p[-1]; Entry = $byId[$id] })
    }
    if ($Advanced) {
        foreach ($e in $Entries) {
            $id = Get-SettingId $e
            if ($known.ContainsKey($id) -or $byId[$id] -ne $e) { continue }
            if ($e.Section -eq 'vr' -and $script:Hidden -contains $id) { continue }
            if ($id -eq 'quality|own') { continue } # (the page "Quality" has it, a value a row)
            $kind = if ($e.Value -in '0', '1') { 'check' } else { 'text' }
            $view.Add([pscustomobject]@{ Page = 'Other'; Label = $e.Key; Kind = $kind; Simple = $false; Short = ''; Entry = $e })
        }
    }
    return , $view
}

# Writes values into the file: $Changes is "section|key" -> value. Only those lines change; comments, order and
# every other key stay. The file as it was the first time: <file>.before_settings. -> how many lines changed
function Save-SettingList([string]$Path, [hashtable]$Changes) {
    $enc = [Text.Encoding]::Default
    $lines = [IO.File]::ReadAllLines($Path, $enc)
    $sec = ''; $n = 0
    for ($i = 0; $i -lt $lines.Count; $i++) {
        if ($lines[$i] -match '^\s*\[(.+?)\]') { $sec = $Matches[1].ToLower(); continue }
        if ($lines[$i] -match '^\s*([^;=\s][^=]*?)\s*=\s*(.*?)\s*$') {
            $k = "$sec|$($Matches[1].ToLower())"
            if ($Changes.ContainsKey($k) -and "$($Changes[$k])" -ne $Matches[2]) {
                $lines[$i] = "$($Matches[1])=$($Changes[$k])"
                $n++
            }
        }
    }
    if ($n) {
        if (-not (Test-Path "$Path.before_settings")) { Copy-Item $Path "$Path.before_settings" }
        [IO.File]::WriteAllLines($Path, $lines, $enc)
    }
    return $n
}

# a value typed into a field: no line break, no leading or trailing blanks ('' stays '')
function Format-SettingValue([string]$Text) { return (($Text -replace '[\r\n]+', ' ').Trim()) }

if ($NoGui) { return }

# ---- the window ---------------------------------------------------------------------------------
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
# Ctrl with the mouse wheel, wherever in the window the pointer is (the wheel's message is taken before the field
# or page below it gets it), and Windows' dark title bar and scroll bars. Without these - no compiler at hand, an
# older Windows - the window works all the same.
$wheel = $null; $script:Native = $false
try {
    Add-Type -ReferencedAssemblies System.Windows.Forms -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Windows.Forms;
public class Mw4vrWheelFilter : IMessageFilter {
    public event Action<int> Turned;
    public bool PreFilterMessage(ref Message m) {
        if (m.Msg != 0x020A || (Control.ModifierKeys & Keys.Control) == 0) return false;
        int d = (short)((m.WParam.ToInt64() >> 16) & 0xFFFF);
        if (Turned != null && d != 0) Turned(d > 0 ? 1 : -1);
        return true;
    }
}
public static class Mw4vrLook {
    [DllImport("uxtheme.dll", CharSet = CharSet.Unicode)] static extern int SetWindowTheme(IntPtr h, string app, string ids);
    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr h, int attr, ref int v, int size);
    public static void DarkBars(IntPtr h) { try { SetWindowTheme(h, "DarkMode_Explorer", null); } catch { } }
    public static void DarkTitle(IntPtr h) { try { int on = 1; DwmSetWindowAttribute(h, 20, ref on, 4); } catch { } }
    [DllImport("user32.dll")] static extern bool SetProcessDPIAware();
    public static void Sharp() { try { SetProcessDPIAware(); } catch { } }
}
'@
    [Mw4vrLook]::Sharp() # (before anything of Windows' own drawing is asked for: later it does not take)
    $wheel = New-Object Mw4vrWheelFilter
    $script:Native = $true
} catch { $wheel = $null }
$g = [Drawing.Graphics]::FromHwnd([IntPtr]::Zero)
$script:Dpi = $g.DpiX / 96.0 # (1 where Windows goes on stretching the window)
$g.Dispose()

[Windows.Forms.Application]::EnableVisualStyles()
if (-not (Test-Path $Ini)) {
    [void][Windows.Forms.MessageBox]::Show("mw4vr.ini was not found:`r`n$Ini`r`n`r`nInstall MW4VR with its setup first.", 'MW4VR Settings')
    return
}
$defaultsFile = "$Ini.default" # (the setup puts the package's file there)
$script:Entries = Read-SettingList $Ini
$hookIni = Join-Path (Split-Path -Parent ([IO.Path]::GetFullPath($Ini))) 'mw4hook.ini'
foreach ($e in @(Get-QualityEntry (Read-Quality $hookIni $Ini))) { $script:Entries.Add($e) }
$script:Defaults = @{}
if (Test-Path $defaultsFile) {
    # the package's file: the values "Defaults" goes back to, and its comments - a player's file from an older
    # version has that version's
    $notes = @{}
    foreach ($e in (Read-SettingList $defaultsFile)) {
        $script:Defaults["$($e.Section)|$($e.Key.ToLower())"] = $e.Value
        $notes["$($e.Section)|$($e.Key.ToLower())"] = $e.Note
    }
    foreach ($e in $script:Entries) { $k = "$($e.Section)|$($e.Key.ToLower())"; if ($notes[$k]) { $e.Note = $notes[$k] } }
}
# what the fields hold for keys whose value was changed and not saved (it outlives a change of the view)
$script:Pending = @{}

# the text's size in per cent (100 .. 200 in steps of 10), as it was left the last time
$viewFile = Join-Path (Split-Path -Parent ([IO.Path]::GetFullPath($Ini))) 'mw4vr_settings.view'
$script:Size = 100
if ($env:MW4VR_SETTINGS_TEST_SIZE) { $script:Size = [int]$env:MW4VR_SETTINGS_TEST_SIZE }
elseif (Test-Path $viewFile) { if ((Get-Content $viewFile -Raw) -match 'text_size=(\d+)') { $script:Size = [int]$Matches[1] } }
$script:Size = [Math]::Min(200, [Math]::Max(100, [int][Math]::Round($script:Size / 10.0) * 10))
# a length of the window as drawn at 100 per cent -> at the size chosen
# (and at the screen's scale: the window tells Windows it reckons that itself, or its text is drawn at 100 per
# cent and stretched - blurred - on a screen set to 125 or 150)
function Z([double]$n) { return [int][Math]::Round($n * $script:Dpi * $script:Size / 100.0) }

# The window's look: the colours and the type of the mod's site (site/style.css) and its logo - dark steel, the
# HUD's green, Bahnschrift where Windows has it.
function Get-Hue([string]$Hex) { return [Drawing.ColorTranslator]::FromHtml($Hex) }
$hue = @{
    Bg = Get-Hue '#0c1013'; Panel = Get-Hue '#141a1e'; Line = Get-Hue '#2a3238'; Steel = Get-Hue '#8d98a1'
    Text = Get-Hue '#d9dfe3'; Dim = Get-Hue '#98a3ab'; Hud = Get-Hue '#3dff55'; HudDim = Get-Hue '#1f8a30'
    Amber = Get-Hue '#ffb43d'; Ink = Get-Hue '#060b08'; White = Get-Hue '#e6eaed'
}
$face = 'Segoe UI'; $facePt = 9.0
$try = New-Object Drawing.Font('Bahnschrift', 10)
if ($try.Name -eq 'Bahnschrift') { $face = 'Bahnschrift'; $facePt = 10.0 }
$try.Dispose()
function New-FlatButton([string]$Text, [switch]$Primary) {
    $b = New-Object Windows.Forms.Button
    $b.Text = $Text; $b.FlatStyle = 'Flat'; $b.UseVisualStyleBackColor = $false
    if ($Primary) {
        $b.BackColor = $hue.Hud; $b.ForeColor = $hue.Ink
        $b.FlatAppearance.BorderColor = $hue.Hud; $b.FlatAppearance.MouseOverBackColor = Get-Hue '#8dff9a'
    } else {
        $b.BackColor = $hue.Panel; $b.ForeColor = $hue.Text
        $b.FlatAppearance.BorderColor = $hue.Line; $b.FlatAppearance.MouseOverBackColor = $hue.Line
    }
    return $b
}

$f = New-Object Windows.Forms.Form
$f.Text = 'MW4VR Settings'
$f.AutoScaleMode = 'None' # (every place and size is reckoned here, by the text's size)
$f.StartPosition = 'CenterScreen'
$f.MinimumSize = New-Object Drawing.Size([int](760 * $script:Dpi), [int](480 * $script:Dpi))
$f.KeyPreview = $true
$f.BackColor = $hue.Bg; $f.ForeColor = $hue.Text
# the name as the logo writes it, "SETTINGS" in the banner's spaced capitals
$mark = New-Object Windows.Forms.Panel
$mark.Add_Paint({
    param($s, $ev)
    $g = $ev.Graphics
    $g.TextRenderingHint = 'AntiAliasGridFit'
    $fmt = [Drawing.StringFormat]::GenericTypographic
    $b1 = New-Object Drawing.SolidBrush($hue.White); $b2 = New-Object Drawing.SolidBrush($hue.Hud); $b3 = New-Object Drawing.SolidBrush($hue.Steel)
    $w = $g.MeasureString('MW4', $script:big, 1000, $fmt).Width
    $w2 = $g.MeasureString('VR', $script:big, 1000, $fmt).Width
    $g.DrawString('MW4', $script:big, $b1, 0, 0, $fmt)
    $g.DrawString('VR', $script:big, $b2, $w, 0, $fmt)
    $x = $w + $w2 + (Z 14)
    foreach ($ch in 'SETTINGS'.ToCharArray()) {
        $g.DrawString("$ch", $f.Font, $b3, $x, $s.Height - $f.Font.Height - (Z 6), $fmt)
        $x += $g.MeasureString("$ch", $f.Font, 100, $fmt).Width + (Z 4)
    }
    $b1.Dispose(); $b2.Dispose(); $b3.Dispose()
})
$top = New-Object Windows.Forms.Label
$top.Text = "$Ini`r`nMost settings work within two seconds while the game runs; some need a restart."
$top.ForeColor = $hue.Dim
$rule = New-Object Windows.Forms.Panel
$rule.BackColor = $hue.Hud
$lSize = New-Object Windows.Forms.Label
$lSize.Text = 'Text size'; $lSize.TextAlign = 'MiddleLeft'; $lSize.ForeColor = $hue.Dim
$bLess = New-FlatButton '-'
$track = New-Object Windows.Forms.TrackBar
$track.AutoSize = $false; $track.TickStyle = 'None'; $track.BackColor = $hue.Bg
$track.Minimum = 100; $track.Maximum = 200; $track.SmallChange = 10; $track.LargeChange = 10; $track.Value = $script:Size
$bMore = New-FlatButton '+'
$cAdv = New-Object Windows.Forms.CheckBox
$cAdv.Text = 'Show advanced settings'; $cAdv.FlatStyle = 'Flat'; $cAdv.ForeColor = $hue.Hud
# the pages' names down the left, the chosen page beside them (a frame one pixel wide about it)
$nav = New-Object Windows.Forms.Panel
$navMark = New-Object Windows.Forms.Panel
$navMark.BackColor = $hue.Hud
$frame = New-Object Windows.Forms.Panel
$frame.BackColor = $hue.Line
$body = New-Object Windows.Forms.Panel
$body.BackColor = $hue.Panel
$frame.Controls.Add($body)
$bSave = New-FlatButton 'Save' -Primary
$bDef = New-FlatButton 'Defaults (this page)'
$bDef.Enabled = [bool]$script:Defaults.Count
$status = New-Object Windows.Forms.Label
$status.ForeColor = $hue.Amber
$bClose = New-FlatButton 'Close'
$f.Controls.AddRange(@($mark, $top, $lSize, $bLess, $track, $bMore, $cAdv, $rule, $nav, $frame, $bSave, $bDef, $status, $bClose))
$tip = New-Object Windows.Forms.ToolTip
$tip.AutoPopDelay = 30000
$tip.SetToolTip($track, 'Text size (also: Ctrl with the mouse wheel, Ctrl with + / - / 0)')

# the fonts for the size chosen, and the window's own parts put where they belong in the window as large as it is
function Set-Frame {
    $k = $script:Size / 100.0
    $script:bold = New-Object Drawing.Font($face, ($facePt * $k), [Drawing.FontStyle]::Bold)
    $script:small = New-Object Drawing.Font($face, (($facePt - 1.5) * $k))
    $script:big = New-Object Drawing.Font($face, (20 * $k), [Drawing.FontStyle]::Bold)
    $f.Font = New-Object Drawing.Font($face, ($facePt * $k))
    $bSave.Font = $script:bold
    $w = $f.ClientSize.Width; $h = $f.ClientSize.Height
    $rx = $w - 14 - (Z 240) # (the right block: the text's size above, the advanced settings' box below)
    $mark.SetBounds(14, 8, [Math]::Max(100, $rx - 28), (Z 36))
    $top.SetBounds(14, 10 + (Z 36), [Math]::Max(100, $rx - 28), (Z 58))
    $lSize.SetBounds($rx, 12, (Z 72), (Z 26))
    $bLess.SetBounds($rx + (Z 74), 12, (Z 28), (Z 26))
    $track.SetBounds($rx + (Z 104), 12, (Z 100), (Z 26))
    $bMore.SetBounds($rx + (Z 206), 12, (Z 28), (Z 26))
    $cAdv.SetBounds($rx, 14 + (Z 34), (Z 240), (Z 24))
    $ry = 14 + (Z 98)
    $rule.SetBounds(14, $ry, $w - 28, 2)
    $ty = $ry + 12; $by = $h - 14 - (Z 32)
    $nw = (Z 176)
    $nav.SetBounds(14, $ty, $nw, [Math]::Max(50, $by - 12 - $ty))
    $frame.SetBounds(14 + $nw + 10, $ty, [Math]::Max(100, $w - 38 - $nw), [Math]::Max(50, $by - 12 - $ty))
    $body.SetBounds(1, 1, $frame.Width - 2, $frame.Height - 2)
    $bSave.SetBounds(14, $by, (Z 110), (Z 32))
    $bDef.SetBounds(14 + (Z 118), $by, (Z 160), (Z 32))
    $bClose.SetBounds($w - 14 - (Z 110), $by, (Z 110), (Z 32))
    $sx = 14 + (Z 290)
    $status.SetBounds($sx, $by + (Z 7), [Math]::Max(10, $w - 28 - (Z 110) - $sx), (Z 20))
    $mark.Invalidate()
}

# A comment of the file as its parts, in their order: Kind 'p' a paragraph, 'b' a point of a list, 'h' a heading.
# The comment's lines say which: an empty line ends a paragraph; a line that begins with "- " is a point, and the
# lines after it that are set in by two spaces or more go on with it; a paragraph that ends with a colon right
# before a list is that list's heading. Lines without any of this are one paragraph, as comments were before.
function Get-NoteBlock([string]$Text) {
    $blocks = New-Object Collections.Generic.List[object]
    $cur = $null
    foreach ($l in ("$Text" -split "`r?`n")) {
        $t = $l.Trim()
        if (-not $t) { $cur = $null; continue }
        if ($l -match '^\s*-\s+(\S.*)$') { $cur = @{ Kind = 'b'; Text = $Matches[1].Trim() }; $blocks.Add($cur); continue }
        if ($cur -and ($cur.Kind -eq 'p' -or $l -match '^\s{2,}')) { $cur.Text += " $t"; continue }
        $cur = @{ Kind = 'p'; Text = $t }; $blocks.Add($cur)
    }
    for ($i = 0; $i -lt $blocks.Count - 1; $i++) {
        if ($blocks[$i].Kind -eq 'p' -and $blocks[$i].Text.EndsWith(':') -and $blocks[$i + 1].Kind -eq 'b') { $blocks[$i].Kind = 'h' }
    }
    return , $blocks
}

# what the file says at a key, in a window of its own in the text's size: paragraphs, lists and their headings
# (Get-NoteBlock). $Picture: a test - the window's picture is saved there and the window closed again.
function Show-SettingNote([string]$Title, [string]$Text, [string]$Picture = '') {
    $d = New-Object Windows.Forms.Form
    $d.Text = $Title; $d.Font = $f.Font; $d.AutoScaleMode = 'None'
    $d.BackColor = $hue.Panel; $d.ForeColor = $hue.Text
    $d.StartPosition = 'CenterParent'; $d.FormBorderStyle = 'FixedDialog'; $d.MaximizeBox = $false; $d.MinimizeBox = $false
    $w = (Z 540); $x = (Z 16); $y = (Z 14); $before = ''
    $body = New-Object Windows.Forms.Panel
    $body.BackColor = $hue.Panel
    foreach ($b in (Get-NoteBlock $Text)) {
        # (points of one list stand close together; everything else a little apart)
        if ($before) { $y += if ($b.Kind -eq 'b' -and $before -eq 'b') { (Z 4) } elseif ($b.Kind -eq 'b' -and $before -eq 'h') { (Z 5) } else { (Z 12) } }
        $in = if ($b.Kind -eq 'b') { (Z 18) } else { 0 }
        $l = New-Object Windows.Forms.Label
        $l.Text = $b.Text; $l.UseMnemonic = $false
        $l.Font = if ($b.Kind -eq 'h') { $script:bold } else { $d.Font }
        if ($b.Kind -eq 'h') { $l.ForeColor = $hue.White }
        # (its height as the label breaks the text itself: asked of a label not shown yet, a third line was missed)
        $th = [Windows.Forms.TextRenderer]::MeasureText($b.Text, $l.Font, (New-Object Drawing.Size(($w - $in), 100000)), 'WordBreak, TextBoxControl, NoPrefix').Height
        $l.AutoSize = $false
        $l.SetBounds($x + $in, $y, $w - $in, $th)
        $body.Controls.Add($l)
        if ($b.Kind -eq 'b') {
            $dot = New-Object Windows.Forms.Label
            $dot.Text = [string][char]0x2022; $dot.ForeColor = $hue.Hud; $dot.AutoSize = $true
            $dot.Location = New-Object Drawing.Point(($x + (Z 4)), $y)
            $body.Controls.Add($dot)
        }
        $y += $th
        $before = $b.Kind
    }
    # (a long text on a small screen: the text scrolls, the button stays)
    $most = [Math]::Max((Z 200), [Windows.Forms.Screen]::FromControl($f).WorkingArea.Height - (Z 150))
    $h = [Math]::Min($y + (Z 6), $most)
    $body.AutoScroll = ($y + (Z 6) -gt $most)
    $body.SetBounds(0, 0, $w + 2 * $x + $(if ($body.AutoScroll) { [Windows.Forms.SystemInformation]::VerticalScrollBarWidth } else { 0 }), $h)
    $ok = New-FlatButton 'OK' -Primary
    $ok.Font = $script:bold; $ok.DialogResult = 'OK'
    $d.Controls.AddRange(@($body, $ok))
    $ok.SetBounds($body.Width - $x - (Z 90), $h + (Z 12), (Z 90), (Z 32))
    $d.ClientSize = New-Object Drawing.Size($body.Width, ($h + (Z 58)))
    $d.AcceptButton = $ok; $d.CancelButton = $ok
    if ($script:Native) { [Mw4vrLook]::DarkTitle($d.Handle) }
    if ($Picture) {
        $d.Show($f); [Windows.Forms.Application]::DoEvents()
        $bmp = New-Object Drawing.Bitmap($d.Width, $d.Height)
        $d.DrawToBitmap($bmp, (New-Object Drawing.Rectangle(0, 0, $d.Width, $d.Height)))
        $bmp.Save($Picture); $bmp.Dispose()
        $d.Close()
    } else {
        [void]$d.ShowDialog($f)
    }
    $d.Dispose()
}

# the page of that name comes up, its name at the left is marked
function Select-SettingPage([string]$Name) {
    if (-not $script:Pages.Contains($Name)) { $Name = @($script:Pages.Keys)[0] }
    $script:Current = $Name
    foreach ($n in $script:Pages.Keys) {
        $pg = $script:Pages[$n]; $on = ($n -eq $Name)
        $pg.Page.Visible = $on
        $pg.Button.ForeColor = if ($on) { $hue.Hud } else { $hue.Dim }
        $pg.Button.BackColor = if ($on) { $hue.Panel } else { $hue.Bg }
        if ($on) { $navMark.SetBounds(0, $pg.Button.Top, 3, $pg.Button.Height) }
    }
}

# one row for each setting: its name (the key below it), the control for its value, an "i" for the comment the file
# has at the key, and what the setting does in short (a key the table does not know: the file's comment)
$script:Rows = New-Object Collections.Generic.List[object]
$script:Pages = [ordered]@{}
$script:Current = ''
function Show-SettingList {
    $was = $script:Current
    $f.SuspendLayout()
    foreach ($c in @($body.Controls)) { $body.Controls.Remove($c); $c.Dispose() }
    foreach ($c in @($nav.Controls)) { if ($c -ne $navMark) { $nav.Controls.Remove($c); $c.Dispose() } }
    if (-not $nav.Controls.Contains($navMark)) { $nav.Controls.Add($navMark) }
    $script:Rows.Clear()
    $script:Pages = [ordered]@{}
    $script:RowsWidth = $body.Width
    $noteW = [Math]::Max((Z 200), $body.Width - (Z 398) - [int](40 * $script:Dpi)) # (what the page leaves beside the fields, less a scroll bar)
    foreach ($v in (Get-SettingView $script:Entries -Advanced:$cAdv.Checked)) {
        $e = $v.Entry
        if (-not $script:Pages.Contains($v.Page)) {
            $tp = New-Object Windows.Forms.Panel
            $tp.Dock = 'Fill'; $tp.AutoScroll = $true; $tp.BackColor = $hue.Panel; $tp.Visible = $false
            $body.Controls.Add($tp)
            if ($script:Native) { [Mw4vrLook]::DarkBars($tp.Handle) }
            $nb = New-FlatButton $v.Page
            $nb.FlatAppearance.BorderSize = 0; $nb.TextAlign = 'MiddleLeft'
            $nb.Padding = New-Object Windows.Forms.Padding((Z 10), 0, 0, 0)
            $nb.SetBounds(3, $script:Pages.Count * (Z 36), $nav.Width - 3, (Z 34))
            $nb.Tag = $v.Page
            $nb.Add_Click({ param($b) Select-SettingPage "$($b.Tag)" })
            $nav.Controls.Add($nb)
            $script:Pages[$v.Page] = @{ Page = $tp; Button = $nb; Y = (Z 14) }
        }
        $pg = $script:Pages[$v.Page]
        $id = Get-SettingId $e
        $val = if ($script:Pending.ContainsKey($id)) { $script:Pending[$id] } else { $e.Value }
        $name = New-Object Windows.Forms.Label
        $name.Text = $v.Label; $name.Font = $script:bold; $name.ForeColor = $hue.White
        $name.SetBounds((Z 14), $pg.Y + (Z 3), (Z 186), (Z 18))
        $key = New-Object Windows.Forms.Label
        $key.Text = $e.Key; $key.Font = $script:small; $key.ForeColor = $hue.Steel
        $key.SetBounds((Z 14), $pg.Y + (Z 22), (Z 186), (Z 15))
        if ($v.Kind -eq 'check') {
            $c = New-Object Windows.Forms.CheckBox
            $c.Checked = ($val -eq '1'); $c.Text = 'on'; $c.FlatStyle = 'Flat'; $c.ForeColor = $hue.Hud
        } elseif ($v.Kind -eq 'choice') {
            $c = New-Object Windows.Forms.ComboBox
            $c.DropDownStyle = 'DropDownList'; $c.FlatStyle = 'Flat'; $c.BackColor = $hue.Bg; $c.ForeColor = $hue.Text
            $c.DropDownWidth = (Z 420)
            $ch = $script:Choices[$id]
            foreach ($k in $ch.Keys) { [void]$c.Items.Add($ch[$k]) }
            if (-not $ch.Contains($val)) { [void]$c.Items.Add("$val - (as in the file)") }
            $c.SelectedIndex = [Math]::Max(0, [array]::IndexOf(@($c.Items | ForEach-Object { ("$_" -split ' ')[0] }), $val))
        } else {
            $c = New-Object Windows.Forms.TextBox
            $c.Text = $val; $c.BorderStyle = 'FixedSingle'; $c.BackColor = $hue.Bg; $c.ForeColor = $hue.Text
        }
        $c.SetBounds((Z 206), $pg.Y, (Z 150), (Z 23))
        $note = New-Object Windows.Forms.Label
        $note.Text = if ($v.Short) { $v.Short } else { (@(Get-NoteBlock $e.Note | ForEach-Object { $_.Text }) -join ' ') }
        $note.ForeColor = $hue.Text
        $note.MaximumSize = New-Object Drawing.Size($noteW, 0); $note.AutoSize = $true
        $note.Location = New-Object Drawing.Point((Z 398), ($pg.Y + (Z 3)))
        $pg.Page.Controls.AddRange(@($name, $key, $c, $note))
        if ($v.Short -and $e.Note) {
            $info = New-FlatButton 'i'
            $info.Font = $script:bold; $info.ForeColor = $hue.Hud; $info.FlatAppearance.BorderColor = $hue.HudDim
            $info.SetBounds((Z 364), $pg.Y - 1, (Z 24), (Z 24))
            $info.Tag = @("$($v.Label)  ($($e.Key))", $e.Note)
            $info.Add_Click({ param($b) Show-SettingNote $b.Tag[0] $b.Tag[1] })
            $tip.SetToolTip($info, 'More about this setting')
            $pg.Page.Controls.Add($info)
        }
        $pg.Y += [Math]::Max((Z 46), $note.PreferredHeight + (Z 14))
        $script:Rows.Add([pscustomobject]@{ Entry = $e; Id = $id; Kind = $v.Kind; Control = $c; Page = $pg.Page })
    }
    if ($script:Pages.Contains('Quality')) {
        $pg = $script:Pages['Quality']
        $b = New-FlatButton 'Find the best quality ...'
        $b.ForeColor = $hue.Hud; $b.SetBounds((Z 14), $pg.Y + (Z 4), (Z 342), (Z 32))
        $b.Enabled = Test-Path $script:Bench
        $b.Add_Click({ Start-Benchmark })
        $l = New-Object Windows.Forms.Label
        $l.Text = 'A benchmark of about two minutes: the game starts into a battle, and the best quality your computer is fast enough for is set. In a battle: Ctrl+F7.'
        $l.ForeColor = $hue.Text; $l.MaximumSize = New-Object Drawing.Size($noteW, 0); $l.AutoSize = $true
        $l.Location = New-Object Drawing.Point((Z 398), $pg.Y)
        $pg.Page.Controls.AddRange(@($b, $l))
    }
    Select-SettingPage $was
    $f.ResumeLayout()
}

# the benchmark's window, a program of its own (what it finds shows here when this window is in front again)
$script:Bench = Join-Path $PSScriptRoot 'mw4vr_benchmark.ps1'
function Start-Benchmark {
    $a = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-WindowStyle', 'Hidden', '-File', ('"' + $script:Bench + '"'), '-Game', ('"' + (Split-Path -Parent $hookIni) + '"'))
    Start-Process (Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe') -WindowStyle Hidden -ArgumentList $a
}
# the quality may have been changed meanwhile, by the benchmark or by Ctrl+F8 in the game
function Update-Quality {
    $changed = $false
    try { $now = @(Get-QualityEntry (Read-Quality $hookIni $Ini)) } catch { return } # (being written just now)
    foreach ($n in $now) {
        $e = @($script:Entries | Where-Object { $_.Section -eq $n.Section -and $_.Key -eq $n.Key })[0]
        if ($e -and $e.Value -ne $n.Value) {
            if (-not $changed) { Update-PendingList }
            $e.Value = $n.Value; $changed = $true
        }
    }
    if ($changed) { Show-SettingList }
}

function Get-RowValue($Row) {
    if ($Row.Kind -eq 'check') { if ($Row.Control.Checked) { return '1' } else { return '0' } }
    if ($Row.Kind -eq 'choice') { return ("$($Row.Control.SelectedItem)" -split ' ')[0] }
    return (Format-SettingValue $Row.Control.Text)
}
function Set-RowValue($Row, [string]$Value) {
    if ($Row.Kind -eq 'check') { $Row.Control.Checked = ($Value -eq '1'); return }
    if ($Row.Kind -eq 'choice') {
        for ($i = 0; $i -lt $Row.Control.Items.Count; $i++) { if (("$($Row.Control.Items[$i])" -split ' ')[0] -eq $Value) { $Row.Control.SelectedIndex = $i } }
        return
    }
    $Row.Control.Text = $Value
}
# what the fields say goes into $script:Pending (a value as the file has it is no change)
function Update-PendingList {
    foreach ($r in $script:Rows) {
        $v = Get-RowValue $r
        if ($v -ne $r.Entry.Value) { $script:Pending[$r.Id] = $v } else { $script:Pending.Remove($r.Id) }
    }
}
# "section|key" -> value for all that was changed, in this view or the other
function Get-ChangeList {
    Update-PendingList
    $ch = @{}
    foreach ($e in $script:Entries) {
        $id = Get-SettingId $e
        if ($script:Pending.ContainsKey($id)) { $ch["$($e.Section)|$($e.Key.ToLower())"] = $script:Pending[$id] }
    }
    return $ch
}
$bSave.Add_Click({
    $ch = Get-ChangeList
    if (-not $ch.Count) { $status.Text = 'Nothing has changed.'; return }
    try {
        $qc = @($ch.Keys | Where-Object { $_ -eq 'quality|step' -or $_ -like 'own|*' })
        if ($qc.Count) { # (these are not lines of mw4vr.ini)
            $q = Read-Quality $hookIni $Ini
            foreach ($k in $qc) { if ($k -like 'own|*') { $q.Own[($k -split '\|')[1]] = $ch[$k] } else { $q.Step = $ch[$k] } }
            Save-Quality $hookIni $Ini $q.Step $q.Own
            foreach ($k in $qc) { $ch.Remove($k) }
        }
        $n = (Save-SettingList $Ini $ch) + $qc.Count
        foreach ($e in $script:Entries) { $id = Get-SettingId $e; if ($script:Pending.ContainsKey($id)) { $e.Value = $script:Pending[$id] } }
        $script:Pending.Clear()
        $status.Text = "Saved: $n setting(s) changed. (The file as it first was: mw4vr.ini.before_settings)"
    } catch { $status.Text = "NOT saved: $($_.Exception.Message)" }
})
$bDef.Add_Click({
    if ($script:Current -eq 'Quality') { $status.Text = 'This page has no defaults: choose a step, or let the benchmark find it.'; return }
    $n = 0
    foreach ($r in $script:Rows) {
        if ($r.Page -ne $script:Pages[$script:Current].Page) { continue }
        $k = "$($r.Entry.Section)|$($r.Entry.Key.ToLower())"
        if ($script:Defaults.ContainsKey($k) -and (Get-RowValue $r) -ne $script:Defaults[$k]) { Set-RowValue $r $script:Defaults[$k]; $n++ }
    }
    $status.Text = if ($n) { "$n setting(s) of this page set to the defaults - not saved yet." } else { 'This page has the defaults already.' }
})
$cAdv.Add_CheckedChanged({
    Update-PendingList
    Show-SettingList
    $status.Text = if ($cAdv.Checked) { 'All settings.' } else { 'The settings most players need.' }
})

# Another size for the text: the window grows or shrinks with it (not beyond the screen), every part is put anew.
function Set-TextSize([int]$Percent) {
    $n = [Math]::Min(200, [Math]::Max(100, [int][Math]::Round($Percent / 10.0) * 10))
    if ($track.Value -ne $n) { $track.Value = $n }
    if ($n -eq $script:Size) { return }
    Update-PendingList
    $script:Size = $n
    if ($f.WindowState -eq 'Normal') {
        $area = [Windows.Forms.Screen]::FromControl($f).WorkingArea
        $edge = $f.Size - $f.ClientSize
        $cw = [Math]::Min($area.Width - $edge.Width, (Z $script:Base.Width))
        $chh = [Math]::Min($area.Height - $edge.Height, (Z $script:Base.Height))
        $f.ClientSize = New-Object Drawing.Size($cw, $chh)
        $script:Made = $f.ClientSize
        $x = [Math]::Max($area.Left, [Math]::Min($f.Left, $area.Right - $f.Width))
        $y = [Math]::Max($area.Top, [Math]::Min($f.Top, $area.Bottom - $f.Height))
        $f.Location = New-Object Drawing.Point($x, $y)
    }
    Set-Frame
    Show-SettingList
    $status.Text = "Text size: $n %"
    if (-not $env:MW4VR_SETTINGS_TEST) { try { [IO.File]::WriteAllText($viewFile, "text_size=$n`r`n") } catch { $status.Text += ' (not remembered: the folder cannot be written)' } }
}
$track.Add_ValueChanged({ Set-TextSize $track.Value })
$bLess.Add_Click({ Set-TextSize ($script:Size - 10) })
$bMore.Add_Click({ Set-TextSize ($script:Size + 10) })
$f.Add_KeyDown({
    param($s, $ev)
    [void]$s
    if (-not $ev.Control) { return }
    if ($ev.KeyCode -in 'Add', 'Oemplus') { Set-TextSize ($script:Size + 10); $ev.SuppressKeyPress = $true }
    elseif ($ev.KeyCode -in 'Subtract', 'OemMinus') { Set-TextSize ($script:Size - 10); $ev.SuppressKeyPress = $true }
    elseif ($ev.KeyCode -in 'D0', 'NumPad0') { Set-TextSize 100; $ev.SuppressKeyPress = $true }
})
if ($wheel) {
    $wheel.add_Turned({ param($d) if ([Windows.Forms.Form]::ActiveForm -eq $f) { Set-TextSize ($script:Size + 10 * $d) } })
    [Windows.Forms.Application]::AddMessageFilter($wheel)
}
# the window made larger or smaller: its parts follow at once, the rows' texts are wrapped anew when it is done
$f.Add_Resize({ if ($f.WindowState -ne 'Minimized') { Set-Frame; if ($f.WindowState -ne $script:WinState) { $script:WinState = $f.WindowState; Update-PendingList; Show-SettingList } } })
$f.Add_ResizeEnd({
    # (a size the player has drawn is the window's from now on, reckoned back to 100 per cent)
    if ($f.ClientSize -ne $script:Made) {
        $script:Made = $f.ClientSize
        $script:Base = New-Object Drawing.Size([int]($f.ClientSize.Width * 100 / $script:Size), [int]($f.ClientSize.Height * 100 / $script:Size))
    }
    if ($body.Width -ne $script:RowsWidth) { Update-PendingList; Show-SettingList }
})
$bClose.Add_Click({ $f.Close() })
$f.Add_Activated({ if ($script:Rows.Count) { Update-Quality } })
$f.Add_FormClosing({
    param($s, $ev)
    [void]$s # (the form itself: not needed)
    if ($env:MW4VR_SETTINGS_TEST) { return }
    if ((Get-ChangeList).Count) {
        $a = [Windows.Forms.MessageBox]::Show($f, 'Some settings were changed and not saved. Save them now?', 'MW4VR Settings', 'YesNoCancel')
        if ($a -eq 'Cancel') { $ev.Cancel = $true }
        elseif ($a -eq 'Yes') { $bSave.PerformClick() }
    }
})

$area = [Windows.Forms.Screen]::PrimaryScreen.WorkingArea
# the window's size at 100 per cent; the text's size makes it larger, as far as the screen goes
$script:Base = New-Object Drawing.Size(940, 720)
$f.ClientSize = New-Object Drawing.Size([Math]::Min($area.Width - 40, (Z 940)), [Math]::Min($area.Height - 60, (Z 720)))
$script:Made = $f.ClientSize
$script:WinState = $f.WindowState
if ($script:Native) { [Mw4vrLook]::DarkTitle($f.Handle) }
Set-Frame
# (a test can ask for the advanced view at once)
if ($env:MW4VR_SETTINGS_TEST_ADVANCED) { $cAdv.Checked = $true } else { Show-SettingList }
if ($env:MW4VR_SETTINGS_TEST) { # (a test: the window is built and shown, then closed again; a .png: its picture)
    $f.Add_Shown({
        Write-Host "settings window ok: $($script:Rows.Count) settings on $($script:Pages.Count) pages, defaults: $($script:Defaults.Count)"
        if ($env:MW4VR_SETTINGS_TEST -like '*.png' -and $env:MW4VR_SETTINGS_TEST_NOTE) { # (the note of this key)
            $e = @($script:Entries | Where-Object { $_.Key -eq $env:MW4VR_SETTINGS_TEST_NOTE })[0]
            if ($e) { Show-SettingNote "$($e.Key)" $e.Note $env:MW4VR_SETTINGS_TEST } else { Write-Host "no such key: $($env:MW4VR_SETTINGS_TEST_NOTE)" }
        } elseif ($env:MW4VR_SETTINGS_TEST -like '*.png') {
            if ($env:MW4VR_SETTINGS_TEST_PAGE) { Select-SettingPage @($script:Pages.Keys)[[int]$env:MW4VR_SETTINGS_TEST_PAGE]; [Windows.Forms.Application]::DoEvents() }
            $bmp = New-Object Drawing.Bitmap($f.Width, $f.Height)
            $f.DrawToBitmap($bmp, (New-Object Drawing.Rectangle(0, 0, $f.Width, $f.Height)))
            $bmp.Save($env:MW4VR_SETTINGS_TEST)
        }
        $f.Close()
    })
}
[void]$f.ShowDialog()
if ($wheel) { [Windows.Forms.Application]::RemoveMessageFilter($wheel) }
