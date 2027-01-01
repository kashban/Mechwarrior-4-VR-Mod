"""The settings window's and the benchmark's functions (tools/setup/mw4vr_settings.ps1, mw4vr_benchmark.ps1):

    python tests/test_settings.py
"""

import os
import re
import subprocess
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SETUP = os.path.join(ROOT, 'tools', 'setup')
POWERSHELL = os.path.join(os.environ.get('SystemRoot', r'C:\Windows'), r'System32\WindowsPowerShell\v1.0\powershell.exe')
HOOK = (b'; ssgi=7 is a comment \xc3\xa4\r\n[clutter]\r\nclutter=1\r\nclutter_density=1.0\r\n[look]\r\nwater_reflection=1.0\r\n'
        b'water_reflection_scale = 1.0\r\nssgi=0\r\nssgi_radius=2\r\nssao=1\r\n')
INI = b'; mine \xe4\r\n[vr]\r\nenabled=1\r\n'
OWN = 'ssgi=0 water_reflection=1.0 water_reflection_scale=1.0 ssao=1 clutter=1 clutter_density=1.0'


def powershell(script: str, **env: str) -> str:
    run = subprocess.run([POWERSHELL, '-NoProfile', '-ExecutionPolicy', 'Bypass', '-Command',
                          "$ErrorActionPreference = 'Stop'; " + script],
                         env=dict(os.environ, T_SETUP=SETUP, **env), capture_output=True, text=True, timeout=120)
    if run.returncode:
        raise AssertionError(run.stderr)
    return run.stdout


def steps() -> dict[str, str]:
    """The quality's steps as the mod has them."""
    with open(os.path.join(ROOT, 'mod', 'src', 'core.h'), encoding='utf-8') as f:
        table = re.search(r'MC_QUALITY\[MC_QUALITIES\] = \{(.*?)\n\};', f.read(), re.S)
    assert table
    return dict(re.findall(r'\{"(\w+)", "([^"]*)"\}', table.group(1)))


@unittest.skipUnless(os.path.exists(POWERSHELL), 'Windows PowerShell only')
class Quality(unittest.TestCase):
    def run_in(self, script: str) -> tuple[str, bytes, bytes]:
        with tempfile.TemporaryDirectory() as tmp:
            hook, ini = os.path.join(tmp, 'mw4hook.ini'), os.path.join(tmp, 'mw4vr.ini')
            for path, data in ((hook, HOOK), (ini, INI)):
                with open(path, 'wb') as f:
                    f.write(data)
            out = powershell('. "$env:T_SETUP\\mw4vr_settings.ps1" -NoGui; $h = $env:T_HOOK; $i = $env:T_INI; '
                             'function Show { $q = Read-Quality $h $i; "$($q.Step): " + '
                             '(@($q.Own.Keys | ForEach-Object { "$_=$($q.Own[$_])" }) -join " ") }; ' + script,
                             T_HOOK=hook, T_INI=ini)
            with open(hook, 'rb') as f, open(ini, 'rb') as g:
                return out, f.read(), g.read()

    def test_steps_are_the_mods(self):
        out = powershell('. "$env:T_SETUP\\mw4vr_settings.ps1" -NoGui; '
                         'foreach ($k in $script:Quality.Keys) { "$k|$($script:Quality[$k])" }')
        self.assertEqual(dict(line.split('|') for line in out.split('\n') if line), steps())

    def test_round(self):
        # own settings -> High -> own again: every byte beside the values stays
        out, hook, ini = self.run_in('Show; $q = Read-Quality $h $i; Save-Quality $h $i "High" $q.Own; Show; '
                                     '$q = Read-Quality $h $i; Save-Quality $h $i "Own" $q.Own; Show')
        self.assertEqual(out.split('\n')[:3], [f'Own: {OWN}', f'High: {OWN}', f'Own: {OWN}'])
        self.assertEqual(hook, HOOK)
        self.assertEqual(ini, INI + b'\r\n[quality]\r\nown=' + OWN.encode() + b'\r\n')

    def test_every_step(self):
        out, hook, _ = self.run_in('$q = Read-Quality $h $i; foreach ($s in "Max", "High", "Medium", "Low") '
                                   '{ Save-Quality $h $i $s $q.Own; (Read-Quality $h $i).Step }')
        self.assertEqual(out.split(), ['Max', 'High', 'Medium', 'Low'])
        self.assertIn(b'water_reflection=0\r\nwater_reflection_scale = 0.5\r\nssgi=0\r\nssgi_radius=2\r\nssao=0', hook)

    def test_no_number(self):
        out, hook, ini = self.run_in('$q = Read-Quality $h $i; $q.Own["clutter_density"] = "0,5"; '
                                     'try { Save-Quality $h $i "Own" $q.Own; "saved" } catch { "refused" }')
        self.assertEqual((out.split(), hook, ini), (['refused'], HOOK, INI))

    def test_setting_missing(self):
        out, _, _ = self.run_in('Set-Content $h "ssgi=1"; $null -eq (Read-Quality $h $i)')
        self.assertEqual(out.split(), ['True'])


@unittest.skipUnless(os.path.exists(POWERSHELL), 'Windows PowerShell only')
class Benchmark(unittest.TestCase):
    def test_functions(self):
        with tempfile.TemporaryDirectory() as tmp:
            for i, name in enumerate(('Older', 'Newer', 'Empty')):
                folder = os.path.join(tmp, 'Resource', 'Pilots', name)
                os.makedirs(folder)
                if name != 'Empty':
                    path = os.path.join(folder, 'options.mw4')
                    with open(path, 'wb'):
                        pass
                    os.utime(path, (1700000000 + i * 1000,) * 2)
            with open(os.path.join(tmp, 'r.txt'), 'w', encoding='ascii') as f:
                f.write('step=High\nfps=59\ntarget=52\nhz=90\nreached=1\nsteps=40 59 65 71\n')
            out = powershell('. "$env:T_SETUP\\mw4vr_benchmark.ps1" -NoGui; $d = $env:T_DIR; Get-BenchPilot $d; '
                             'Get-BenchHindrance $d; (Read-BenchResult "$d\\none.txt").Count; '
                             '$r = Read-BenchResult "$d\\r.txt"; Format-BenchResult $r; $r["reached"] = "0"; '
                             'Format-BenchResult $r; $r["step"] = "Low"; Format-BenchResult $r; '
                             'Format-BenchResult @{ failed = "why" }; "[$(Get-BenchPilot "$d\\Resource")]"', T_DIR=tmp)
        lines = [line for line in out.splitlines() if line]
        self.assertEqual(lines[0], 'Newer')
        self.assertTrue(lines[1].startswith('MW4Mercs.exe is not in'))
        self.assertEqual(lines[2], '0')
        self.assertEqual(lines[3:6], ['Best quality for this computer: High (59 frames a second). It is set.',
                                      'Max 40   High 59   Medium 65   Low 71',
                                      "Wanted: at least 52 (half of the headset's 90 Hz and a reserve)"])
        self.assertIn('the processor is the limit', lines[6])
        self.assertTrue(lines[9].startswith('Even Low reaches only 59'))
        self.assertEqual(lines[12:], ['No result: why.', '[]'])


@unittest.skipUnless(os.path.exists(POWERSHELL), 'Windows PowerShell only')
class Look(unittest.TestCase):
    """The windows' shared look (mw4vr_look.ps1)."""

    def test_parts(self):
        # its compiled parts are there (not only Windows' own, the way out without a compiler) and keep their values
        out = powershell('. "$env:T_SETUP\\mw4vr_look.ps1"; $look; $w = New-LookWindow "a" "b"; $w.GetType().FullName; '
                         '$s = New-LookSlider 100 200 10; $s.Value; $s.Value = 250; $s.Value; '
                         '$c = New-LookChoice; $w.Controls.Add($c); $c.Items.AddRange(@("x", "y")); '
                         '$c.SelectedIndex = 1; $c.SelectedItem; (New-LookTick "t" $true).Checked; '
                         '(New-LookButton "go" Launch).Kind')
        self.assertEqual(out.split(), ['True', 'Mw4vr.Shell', '100', '200', 'y', 'True', '1'])

    def test_goes_along(self):
        # every window asks for it beside itself: in the package, in its folder "game", in the game's folder
        for name, times in ((os.path.join('tools', 'package.ps1'), 2),
                            (os.path.join('tools', 'setup', 'mw4vr_setup.ps1'), 2)):
            with open(os.path.join(ROOT, name), encoding='utf-8') as f:
                self.assertEqual(f.read().count('mw4vr_look.ps1'), times, name)


if __name__ == '__main__':
    unittest.main()
