"""tools/setup/mw4vr_quest.ps1: what is copied to a headset of its own, and the copy itself - against a folder of this PC in
the headset's place, its shell commands run by Git's bash."""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
POWERSHELL = os.path.join(os.environ.get('SystemRoot', r'C:\Windows'), r'System32\WindowsPowerShell\v1.0\powershell.exe')


def git_bash():
    """Git's own (not the bash.exe of Windows, which is WSL's)"""
    git = shutil.which('git')
    for up in (2, 3) if git else ():
        at = git
        for _ in range(up):
            at = os.path.dirname(at)
        if os.path.exists(os.path.join(at, 'bin', 'bash.exe')):
            return os.path.join(at, 'bin', 'bash.exe')
    return ''


def put(folder, files):
    for name, text in files.items():
        path = os.path.join(folder, *name.split('/'))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as f:
            f.write(text.encode('latin1'))


def get(folder, name):
    with open(os.path.join(folder, *name.split('/')), 'rb') as f:
        return f.read().decode('latin1').replace('\r', '')


# in adb's place: push copies into the folder, shell runs in bash, where the headset's own programs are stood in for
FAKE = r'''
$script:AdbExe = 'none'; $script:AdbSerial = ''
$script:QuestTo = $env:T_HEADSET.Replace('\', '/')
$script:Pushed = New-Object Collections.Generic.List[string]
$stubs = @"
dumpsys() { echo '    versionName=dawn-42'; echo 'Failed to write: Broken pipe' >&2; }
getprop() { echo 'Quest 3'; }
ps() { echo "`$T_RUNS"; }
pm() { echo 'package:/data/app/x/base.apk'; echo 'Broken pipe' >&2; }
unzip() { [ -z "`$T_NORUNTIME" ] && head -c 60000 /dev/zero; }
"@.Replace("`r", '')
function Invoke-Adb([string[]]$Arguments) {
    if ($Arguments[0] -eq 'push') {
        $to = $Arguments[-1]
        foreach ($f in $Arguments[1..($Arguments.Count - 2)]) {
            $script:Pushed.Add((Split-Path -Leaf $f))
            if ($env:T_BREAK -and (Split-Path -Leaf $f) -eq $env:T_BREAK) { return [pscustomobject]@{ Code = 1; Out = ''; Err = "adb: error: gone`n" } }
            if ($to.EndsWith('/')) { Copy-Item -LiteralPath $f ($to + (Split-Path -Leaf $f)) -Force } else { Copy-Item -LiteralPath $f $to -Force }
        }
        return [pscustomobject]@{ Code = 0; Out = ''; Err = '' }
    }
    if ($Arguments[0] -eq 'pull') { Copy-Item -LiteralPath $Arguments[1] $Arguments[2] -Force; return [pscustomobject]@{ Code = 0; Out = ''; Err = '' } }
    $sh = Join-Path $env:T_WORK 'cmd.sh'
    [IO.File]::WriteAllText($sh, "$stubs`n$($Arguments[1])`n", (New-Object Text.UTF8Encoding($false)))
    $ErrorActionPreference = 'Continue'
    $out = (& $env:T_BASH $sh 2>"$env:T_WORK\err.txt" | Out-String).Replace("`r", '')
    return [pscustomobject]@{ Code = $LASTEXITCODE; Out = $out; Err = (Get-Content -Raw "$env:T_WORK\err.txt") }
}
'''

GAME = {
    'MW4Mercs.exe': 'game', 'mw4hook.dll': 'hook', 'version.dll': 'version', 'd3d11.dll': 'an older one', 'options.ini': 'pc options',
    'mw4hook.ini': '[display]\nmode=borderless\nresolution=1920x1080\n\n[d3d11]\n; light\nssao=1\nfov=90\n',
    'mw4vr.ini': '[vr]\nenabled=1\n', 'mw4vr_mechs.ini': 'mechs of the PC',
    'RESOURCE/core.mw4': 'core', "RESOURCE/Pilots/It's me.mw4": 'pilot', 'New Arenas/a b.txt': 'arena',
    'Content/TexturesHD/grass.png': 'x', 'Content/Textures/grass.png': 'y', 'mw4vr_cockpits/atlas.mwc': 'cockpit',
    'mw4vr_cockpits/atlas.ini': 'size=1', 'mw4vr_cockpits/atlas.ini.new': 'x', 'mw4vr_videos/v.mp4': 'x', 'mw4hook.log': 'x',
    'd3d11.dll.before_mw4vr': 'x', 'mw4vr_menu/0123456789abcdef_s1.bmp': 'x', 'mw4vr_menu/0123456789abcdef_1.pgm': 'm',
    'mw4vr_menu/handover/x.txt': 'x', 'mw4hook_old.dll': 'x',
}
PACKAGE = {
    'game/d3d11.dll': 'mod', 'game/dinput.dll': 'input', 'quest/mw4vr_quest.exe': 'start', 'game/mw4vr_cockpit_map.ini': 'map',
    'game/mw4vr_mechs.ini': 'mechs of the package', 'game/mw4vr_cockpits/atlas.ini': 'size=2', 'game/mw4vr_cockpits/zeus.ini': 'size=3',
    'game/mw4vr.ini': '; the mod\n[vr]\n; on?\nenabled=1\nworld_turn=1\nnew_key=5\n',
    'quest/mw4vr.ini': '[vr]\nenabled=3\ninset=1\n[input]\njoysticks=0\n',
    'quest/mw4hook.ini': '[game]\nantihack=0\n[display]\nmode=windowed\n[d3d11]\nssao=0\n',
}


@unittest.skipUnless(sys.platform == 'win32' and git_bash(), "needs Windows' PowerShell and Git's bash")
class QuestCopy(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.game, self.pkg, self.headset = (os.path.join(self.dir, n) for n in ('The game', 'pkg', 'headset'))
        put(self.game, GAME)
        put(self.pkg, PACKAGE)

    def run_ps(self, script, **env):
        path = os.path.join(self.dir, 'run.ps1')
        with open(path, 'w', encoding='utf-8-sig') as f:
            f.write(f". '{os.path.join(ROOT, 'tools', 'setup', 'mw4vr_quest.ps1')}' -NoGui\n$script:Pkg = $env:T_PKG\n"
                    "$script:LogFile = Join-Path $env:T_WORK 'log.txt'\n" + FAKE + script)
        full = dict(os.environ, T_HEADSET=self.headset, T_GAME=self.game, T_PKG=self.pkg, T_WORK=self.dir, T_BASH=git_bash(),
                    **{'T_RUNS': '', **env})
        r = subprocess.run([POWERSHELL, '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', path], capture_output=True, env=full,
                           timeout=300)
        return r.returncode, (r.stdout + r.stderr).decode('cp850', 'replace').replace('\r', '')

    def copy(self, fresh=False, **env):
        code, out = self.run_ps("try { Copy-QuestGame $env:T_GAME $%s } catch { \"FAILED $($_.Exception.Message)\" }\n"
                                "\"pushed: $($script:Pushed -join '|')\"\n" % fresh, **env)
        self.assertEqual(code, 0, out)
        self.pushed = set(out.rsplit('pushed: ', 1)[1].strip().split('|')) - {'mw4vr_quest_files.txt', ''}
        return out

    def test_first_copy_then_changes(self):
        out = self.copy()
        self.assertIn('The game is on the headset.', out)
        there = {os.path.relpath(os.path.join(d, f), self.headset).replace('\\', '/') for d, _, fs in os.walk(self.headset) for f in fs}
        self.assertEqual(there, {
            'MW4Mercs.exe', 'mw4hook.dll', 'version.dll', 'd3d11.dll', 'dinput.dll', 'mw4vr_quest.exe', 'openxr_wxr32.dll', 'options.ini',
            'mw4hook.ini', 'mw4vr.ini', 'mw4vr_mechs.ini', 'mw4vr_cockpit_map.ini', 'RESOURCE/core.mw4', "RESOURCE/Pilots/It's me.mw4",
            'New Arenas/a b.txt', 'Content/Textures/grass.png', 'mw4vr_cockpits/atlas.mwc', 'mw4vr_cockpits/atlas.ini',
            'mw4vr_cockpits/zeus.ini', 'mw4vr_menu/0123456789abcdef_1.pgm', 'mw4vr_quest_files.txt'})
        self.assertEqual(get(self.headset, 'd3d11.dll'), 'mod')  # (the package's, not the one on the PC)
        self.assertEqual(get(self.headset, 'mw4vr_cockpits/atlas.ini'), 'size=1')  # (the player's before the package's)
        self.assertEqual(get(self.headset, 'mw4vr_mechs.ini'), 'mechs of the PC')
        self.assertEqual(get(self.headset, 'mw4vr.ini'),
                         '; the mod\n[vr]\n; on?\nenabled=3\nworld_turn=1\nnew_key=5\ninset=1\n\n[input]\njoysticks=0\n')
        self.assertEqual(get(self.headset, 'mw4hook.ini'),
                         '[display]\nmode=windowed\nresolution=1920x1080\n\n[d3d11]\n; light\nssao=0\nfov=90\n\n[game]\nantihack=0\n')
        self.assertEqual(get(self.game, 'mw4hook.ini'), GAME['mw4hook.ini'])  # (nothing changes on the PC)
        # nothing new: nothing is copied
        self.copy()
        self.assertEqual(self.pushed, set())
        # what the player has changed there stays; what is new on the PC comes, also in the same size
        put(self.headset, {'options.ini': 'mine', 'mw4vr.ini': '[vr]\nenabled=2\n', 'mw4vr_cockpits/atlas.ini': 'size=9',
                           "RESOURCE/Pilots/It's me.mw4": 'further on'})
        put(self.game, {'RESOURCE/core.mw4': 'CORE', "RESOURCE/Pilots/It's me.mw4": 'PILOT', 'options.ini': 'other'})
        os.utime(os.path.join(self.game, 'RESOURCE', 'core.mw4'), (1e9, 1e9))
        self.copy()
        self.assertEqual(self.pushed, {'core.mw4', 'there_mw4vr.ini'})
        self.assertEqual(get(self.headset, 'RESOURCE/core.mw4'), 'CORE')
        self.assertEqual(get(self.headset, "RESOURCE/Pilots/It's me.mw4"), 'further on')
        self.assertEqual(get(self.headset, 'options.ini'), 'mine')
        self.assertEqual(get(self.headset, 'mw4vr_cockpits/atlas.ini'), 'size=9')
        self.assertIn('enabled=2', get(self.headset, 'mw4vr.ini'))
        self.assertIn('inset=1', get(self.headset, 'mw4vr.ini'))
        # set anew: all but the pilots
        self.copy(fresh=True)
        self.assertIn('enabled=3', get(self.headset, 'mw4vr.ini'))
        self.assertEqual(get(self.headset, 'options.ini'), 'other')
        self.assertEqual(get(self.headset, 'mw4vr_cockpits/atlas.ini'), 'size=1')
        self.assertEqual(get(self.headset, "RESOURCE/Pilots/It's me.mw4"), 'further on')

    def test_cut_off_goes_on(self):
        self.assertIn('FAILED copying failed: adb: error: gone', self.copy(T_BREAK='core.mw4'))
        self.assertIn('The game is on the headset.', self.copy())
        self.assertEqual(get(self.headset, 'RESOURCE/core.mw4'), 'core')
        self.assertEqual(get(self.headset, 'd3d11.dll'), 'mod')

    def test_what_stands_in_the_way(self):
        self.assertIn('FAILED The game is running on the headset', self.copy(T_RUNS='u0 1 MW4Mercs.exe'))
        self.assertFalse(os.path.exists(self.headset))
        self.assertIn('FAILED this WinlatorXR has no 32-bit OpenXR runtime', self.copy(T_NORUNTIME='1'))
        os.remove(os.path.join(self.game, 'version.dll'))
        self.assertIn('FAILED version.dll is not in the game', self.copy())

    def test_parts(self):
        code, out = self.run_ps(r'''
$d = @(Read-DeviceList "List of devices attached`n1WMHH  device product:eureka model:Quest_3 device:eureka transport_id:1`nabc unauthorized usb:1`n`n")
"$($d.Count) $($d[0].Serial) $($d[0].Model) $($d[1].State)"
Format-QuestArgument 'C:\a b\'
Format-QuestArgument 'say "x"'
$s = @{}; 1..500 | ForEach-Object { $s["d/f$_"] = [pscustomobject]@{ FullName = 'x' * 150; Length = 1MB } }; $s['top'] = [pscustomobject]@{ FullName = 'x'; Length = 1 }
$p = @(Split-QuestWork $s (@($s.Keys | Sort-Object)))
"$(($p | ForEach-Object { $_.Paths.Count } | Measure-Object -Sum).Sum) $(@($p | Where-Object { $_.Chars -gt 24000 -or $_.Bytes -gt 301MB }).Count) $($p[-1].Dir.Length)"
''')
        self.assertEqual(code, 0, out)
        self.assertEqual(out.split('\n')[:4], ['2 1WMHH Quest 3 unauthorized', r'"C:\a b\\"', r'"say \"x\""', '501 0 0'])


class QuestSettings(unittest.TestCase):
    def test_overlays_are_whole(self):
        """every line of defaults/quest is a comment, a section or key=value, no key is there twice"""
        for name in ('mw4vr.ini', 'mw4hook.ini'):
            seen, section = set(), ''
            with open(os.path.join(ROOT, 'defaults', 'quest', name), encoding='ascii') as f:
                for line in filter(None, (x.strip() for x in f)):
                    if line.startswith('['):
                        section = line
                    elif not line.startswith(';'):
                        key = (section, line.partition('=')[0])
                        self.assertTrue(section and '=' in line and key not in seen, line)
                        seen.add(key)
            self.assertTrue(seen)


if __name__ == '__main__':
    unittest.main()
