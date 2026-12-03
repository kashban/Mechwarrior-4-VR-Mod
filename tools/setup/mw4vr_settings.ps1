# MW4VR settings: a window for mw4vr.ini - a setting with a name, what its comment in the file says, and a tick
# box, a list or a field for its value. Started by mw4vr_settings.cmd from the game's folder, or by the setup's
# button. It opens with the few settings a player needs; "Show advanced settings" brings the rest.
# Which page a key is on, its name and how its value is shown: the table below. A key a later version adds and
# the table does not know shows up by itself, on the page "Other" of the advanced settings.
#   -Ini <file>: another mw4vr.ini than the one beside this script
#   -NoGui: only the functions (for tests):  . .\mw4vr_settings.ps1 -NoGui
param([string]$Ini = '', [switch]$NoGui)
$ErrorActionPreference = 'Stop'
if (-not $Ini) { $Ini = Join-Path $PSScriptRoot 'mw4vr.ini' }

# page | key ("section|key" outside [vr]) | name | S = also among the simple settings, A = advanced | check, choice, text
$script:Layout = @(
    'Picture|render_height|Render height|S|text'
    'Picture|fov_scale|Field of view|S|text'
    'Picture|world_turn|Smooth turning|S|choice'
    'Picture|world_move|Smooth moving things|S|choice'
    'Seat and size|seat_forward_m|Seat forward|S|text'
    'Seat and size|seat_up_m|Seat up|S|text'
    'Seat and size|world_scale|World scale|S|text'
    'Seat and size|cockpit_scale|Cockpit scale|S|text'
    'Seat and size|cockpit_range_m|Cockpit range|A|text'
    'Seat and size|mech_profiles|A profile for each mech|A|check'
    'HUD|hud_layer|HUD fixed to the mech|S|check'
    'HUD|hud_distance_m|Cross-hair distance|S|text'
    'HUD|menu_scale|Menu size|S|text'
    'HUD|hud_sway|HUD sways with the steps|S|check'
    'HUD|hud_sway_gain|Sway strength|A|text'
    'HUD|zoom_window_scale|Zoom window size|A|text'
    'HUD layout|hud_parts|HUD parts as panes|A|check'
    'HUD layout|hud_panel_distance_m|Flat frame distance|A|text'
    'HUD layout|hud_panel_scale|Flat frame size|A|text'
    'HUD layout|hud_panel_x_m|Flat frame right|A|text'
    'HUD layout|hud_panel_y_m|Flat frame up|A|text'
    'HUD layout|hud_top|Top strip ends|A|text'
    'HUD layout|hud_bottom|Bottom strip begins|A|text'
    'HUD layout|hud_left|Middle from|A|text'
    'HUD layout|hud_right|Middle to|A|text'
    'Cockpit|mw5_on|MechWarrior 5 cockpits|S|check'
    'Cockpit|mw5_cockpit|Cockpit for other mechs|S|text'
    'Cockpit|arms|The mech''s arms|S|check'
    'Cockpit|arms_swing|Arm swing|A|text'
    'Cockpit|arms_rigid|Mechs with rigid arms|A|text'
    'Cockpit light|mw5_emissive|Display brightness|A|text'
    'Cockpit light|mw5_ambient|Base light|A|text'
    'Cockpit light|mw5_light|World light|A|text'
    'Cockpit light|mw5_light_floor|Least light|A|text'
    'Cockpit light|mw5_light_inside|Light on inner faces|A|text'
    'Cockpit light|mw5_shade|Shade in corners|A|text'
    'Cockpit light|mw5_sun|Sun and fire|A|text'
    'Cockpit light|mw5_glow|Monitor glow|A|text'
    'Cockpit light|mw5_gloss|Gloss|A|text'
    'Cockpit light|mw5_reflect|Sky reflection|A|text'
    'Cockpit light|mw5_paint|Painted metal|A|text'
    'Cockpit light|mw5_paint_wear|Paint wear|A|text'
    'Cockpit screens|mw5_screens|HUD on the monitors|A|check'
    'Cockpit screens|mw5_glass|HUD on the glass|A|check'
    'Cockpit screens|mw5_screen_gain|Monitor brightness|A|text'
    'Cockpit screens|mw5_screen_red_boost|Red boost|A|text'
    'Recording|rec_fps|Pictures a second|S|text'
    'Recording|rec_bitrate_mbps|Data rate|S|text'
    'Recording|rec_hud|HUD in the video|S|check'
    'Recording|rec_audio|Sound in the video|S|check'
    'Recording|rec_light|Recording light|A|check'
    'General|tracking|Head tracking|S|check'
    'General|mouse_capture|Keep the cursor in the window|S|check'
    'General|help_size|Help page size|S|text'
    'General|help_pause|Help page pauses the game|A|check'
    'General|help_clock|Pause hidden from the game|A|check'
    'Troubleshooting|debug|level|Full log|A|check'
)
# keys with a few values to choose from: value -> what it means
$script:Choices = @{
    'world_turn' = [ordered]@{
        '1' = '1 - on (recommended)'
        '0' = '0 - off: every frame as the game has it'
        '2' = '2 - the thread alone, nothing carried on (to compare)'
    }
    'world_move' = [ordered]@{
        '1' = '1 - on (recommended)'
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

# The file's keys in their order: Section, Group (the "; --- heading ---" above them), Key, Value and Note (the
# comment lines above the key; keys that follow one another without a comment share the first one's).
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
            if ($note.Count) { $last = ($note -join ' ') }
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

# The rows the window shows, in the table's order: Page, Label, Kind ('check', 'choice' or 'text'), Simple and
# Entry. Without -Advanced only the simple settings. A key the table does not know: on the page "Other" among the
# advanced ones, under its own name, a tick box if its value is 0 or 1.
function Get-SettingView($Entries, [switch]$Advanced) {
    $byId = @{}
    foreach ($e in $Entries) { $id = Get-SettingId $e; if (-not $byId.ContainsKey($id)) { $byId[$id] = $e } }
    $view = New-Object Collections.Generic.List[object]
    $known = @{}
    foreach ($l in $script:Layout) {
        $p = $l -split '\|'
        $id = ($p[1..($p.Count - 4)] -join '|')
        $known[$id] = $true
        $simple = ($p[-2] -eq 'S')
        if (-not $byId.ContainsKey($id) -or (-not $simple -and -not $Advanced)) { continue }
        $view.Add([pscustomobject]@{ Page = $p[0]; Label = $p[-3]; Kind = $p[-1]; Simple = $simple; Entry = $byId[$id] })
    }
    if ($Advanced) {
        foreach ($e in $Entries) {
            $id = Get-SettingId $e
            if ($known.ContainsKey($id) -or $byId[$id] -ne $e) { continue }
            if ($e.Section -eq 'vr' -and $script:Hidden -contains $id) { continue }
            $kind = if ($e.Value -in '0', '1') { 'check' } else { 'text' }
            $view.Add([pscustomobject]@{ Page = 'Other'; Label = $e.Key; Kind = $kind; Simple = $false; Entry = $e })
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
[Windows.Forms.Application]::EnableVisualStyles()
if (-not (Test-Path $Ini)) {
    [void][Windows.Forms.MessageBox]::Show("mw4vr.ini was not found:`r`n$Ini`r`n`r`nInstall MW4VR with its setup first.", 'MW4VR Settings')
    return
}
$defaultsFile = "$Ini.default" # (the setup puts the package's file there)
$script:Entries = Read-SettingList $Ini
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

$f = New-Object Windows.Forms.Form
$f.Text = 'MW4VR Settings'
$f.ClientSize = New-Object Drawing.Size(900, 720)
$f.StartPosition = 'CenterScreen'
$f.MinimumSize = New-Object Drawing.Size(760, 480)
$f.Font = New-Object Drawing.Font('Segoe UI', 9)
$bold = New-Object Drawing.Font('Segoe UI', 9, [Drawing.FontStyle]::Bold)
$top = New-Object Windows.Forms.Label
$top.Text = "$Ini`r`nMost settings work within two seconds while the game runs; where a text says ""read at the start"", at the next start."
$top.Location = New-Object Drawing.Point(12, 8); $top.Size = New-Object Drawing.Size(690, 36); $top.Anchor = 'Top, Left, Right'
$cAdv = New-Object Windows.Forms.CheckBox
$cAdv.Text = 'Show advanced settings'; $cAdv.Location = New-Object Drawing.Point(718, 14); $cAdv.Size = New-Object Drawing.Size(170, 22); $cAdv.Anchor = 'Top, Right'
$tabs = New-Object Windows.Forms.TabControl
$tabs.Location = New-Object Drawing.Point(12, 48); $tabs.Size = New-Object Drawing.Size(876, 620); $tabs.Anchor = 'Top, Bottom, Left, Right'
$bSave = New-Object Windows.Forms.Button
$bSave.Text = 'Save'; $bSave.Location = New-Object Drawing.Point(12, 678); $bSave.Size = New-Object Drawing.Size(110, 30); $bSave.Anchor = 'Bottom, Left'
$bDef = New-Object Windows.Forms.Button
$bDef.Text = 'Defaults (this page)'; $bDef.Location = New-Object Drawing.Point(130, 678); $bDef.Size = New-Object Drawing.Size(150, 30); $bDef.Anchor = 'Bottom, Left'
$bDef.Enabled = [bool]$script:Defaults.Count
$status = New-Object Windows.Forms.Label
$status.Location = New-Object Drawing.Point(292, 685); $status.Size = New-Object Drawing.Size(470, 20); $status.Anchor = 'Bottom, Left, Right'
$bClose = New-Object Windows.Forms.Button
$bClose.Text = 'Close'; $bClose.Location = New-Object Drawing.Point(778, 678); $bClose.Size = New-Object Drawing.Size(110, 30); $bClose.Anchor = 'Bottom, Right'
$f.Controls.AddRange(@($top, $cAdv, $tabs, $bSave, $bDef, $status, $bClose))
$tip = New-Object Windows.Forms.ToolTip
$tip.AutoPopDelay = 30000

# one row for each setting: its name (the key below it), the control for its value, the comment's text
$script:Rows = New-Object Collections.Generic.List[object]
$small = New-Object Drawing.Font('Segoe UI', 7.5)
$noteW = 480
function Show-SettingRows {
    $was = if ($tabs.SelectedTab) { $tabs.SelectedTab.Text } else { '' }
    $tabs.SuspendLayout()
    foreach ($tp in @($tabs.TabPages)) { $tabs.TabPages.Remove($tp); $tp.Dispose() }
    $script:Rows.Clear()
    $pages = [ordered]@{}
    foreach ($v in (Get-SettingView $script:Entries -Advanced:$cAdv.Checked)) {
        $e = $v.Entry
        if (-not $pages.Contains($v.Page)) {
            $tp = New-Object Windows.Forms.TabPage
            $tp.Text = $v.Page
            $tp.AutoScroll = $true
            $tp.Padding = New-Object Windows.Forms.Padding(6)
            $tabs.TabPages.Add($tp)
            $pages[$v.Page] = @{ Page = $tp; Y = 10; Last = '' }
        }
        $pg = $pages[$v.Page]
        $id = Get-SettingId $e
        $val = if ($script:Pending.ContainsKey($id)) { $script:Pending[$id] } else { $e.Value }
        $name = New-Object Windows.Forms.Label
        $name.Text = $v.Label; $name.Font = $bold
        $name.Location = New-Object Drawing.Point(10, ($pg.Y + 3)); $name.Size = New-Object Drawing.Size(190, 18)
        $key = New-Object Windows.Forms.Label
        $key.Text = $e.Key; $key.Font = $small; $key.ForeColor = [Drawing.SystemColors]::GrayText
        $key.Location = New-Object Drawing.Point(10, ($pg.Y + 21)); $key.Size = New-Object Drawing.Size(190, 15)
        if ($v.Kind -eq 'check') {
            $c = New-Object Windows.Forms.CheckBox
            $c.Checked = ($val -eq '1'); $c.Text = 'on'
            $c.Size = New-Object Drawing.Size(150, 22)
        } elseif ($v.Kind -eq 'choice') {
            $c = New-Object Windows.Forms.ComboBox
            $c.DropDownStyle = 'DropDownList'
            $c.Size = New-Object Drawing.Size(150, 23); $c.DropDownWidth = 420
            $ch = $script:Choices[$id]
            foreach ($k in $ch.Keys) { [void]$c.Items.Add($ch[$k]) }
            if (-not $ch.Contains($val)) { [void]$c.Items.Add("$val - (as in the file)") }
            $c.SelectedIndex = [Math]::Max(0, [array]::IndexOf(@($c.Items | ForEach-Object { ("$_" -split ' ')[0] }), $val))
        } else {
            $c = New-Object Windows.Forms.TextBox
            $c.Text = $val
            $c.Size = New-Object Drawing.Size(150, 23)
        }
        $c.Location = New-Object Drawing.Point(206, $pg.Y)
        $note = New-Object Windows.Forms.Label
        # (keys that share one comment: its text at the first of them only)
        $note.Text = if ($e.Note -and $e.Note -eq $pg.Last) { '(see the setting above)' } else { $e.Note }
        $pg.Last = $e.Note
        $note.MaximumSize = New-Object Drawing.Size($noteW, 0); $note.AutoSize = $true
        $note.Location = New-Object Drawing.Point(368, ($pg.Y + 3))
        $note.ForeColor = [Drawing.SystemColors]::GrayText
        $pg.Page.Controls.AddRange(@($name, $key, $c, $note))
        if ($e.Note) { $tip.SetToolTip($name, $e.Note); $tip.SetToolTip($c, $e.Note) }
        $pg.Y += [Math]::Max(44, $note.PreferredHeight + 12)
        $script:Rows.Add([pscustomobject]@{ Entry = $e; Id = $id; Kind = $v.Kind; Control = $c; Page = $pg.Page })
    }
    foreach ($tp in $tabs.TabPages) { if ($tp.Text -eq $was) { $tabs.SelectedTab = $tp } }
    $tabs.ResumeLayout()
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
        $n = Save-SettingList $Ini $ch
        foreach ($e in $script:Entries) { $id = Get-SettingId $e; if ($script:Pending.ContainsKey($id)) { $e.Value = $script:Pending[$id] } }
        $script:Pending.Clear()
        $status.Text = "Saved: $n setting(s) changed. (The file as it first was: mw4vr.ini.before_settings)"
    } catch { $status.Text = "NOT saved: $($_.Exception.Message)" }
})
$bDef.Add_Click({
    $n = 0
    foreach ($r in $script:Rows) {
        if ($r.Page -ne $tabs.SelectedTab) { continue }
        $k = "$($r.Entry.Section)|$($r.Entry.Key.ToLower())"
        if ($script:Defaults.ContainsKey($k) -and (Get-RowValue $r) -ne $script:Defaults[$k]) { Set-RowValue $r $script:Defaults[$k]; $n++ }
    }
    $status.Text = if ($n) { "$n setting(s) of this page set to the defaults - not saved yet." } else { 'This page has the defaults already.' }
})
$cAdv.Add_CheckedChanged({
    Update-PendingList
    Show-SettingRows
    $status.Text = if ($cAdv.Checked) { 'All settings.' } else { 'The settings most players need.' }
})
$bClose.Add_Click({ $f.Close() })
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

# (a test can ask for the advanced view at once)
if ($env:MW4VR_SETTINGS_TEST_ADVANCED) { $cAdv.Checked = $true } else { Show-SettingRows }
if ($env:MW4VR_SETTINGS_TEST) { # (a test: the window is built and shown, then closed again; a .png: its picture)
    $f.Add_Shown({
        Write-Host "settings window ok: $($script:Rows.Count) settings on $($tabs.TabPages.Count) pages, defaults: $($script:Defaults.Count)"
        if ($env:MW4VR_SETTINGS_TEST -like '*.png') {
            if ($env:MW4VR_SETTINGS_TEST_PAGE) { $tabs.SelectedIndex = [int]$env:MW4VR_SETTINGS_TEST_PAGE; [Windows.Forms.Application]::DoEvents() }
            $bmp = New-Object Drawing.Bitmap($f.Width, $f.Height)
            $f.DrawToBitmap($bmp, (New-Object Drawing.Rectangle(0, 0, $f.Width, $f.Height)))
            $bmp.Save($env:MW4VR_SETTINGS_TEST)
        }
        $f.Close()
    })
}
[void]$f.ShowDialog()
