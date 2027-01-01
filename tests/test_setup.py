"""tools/setup/mw4vr_setup.ps1: which builds of MW4Engine DX11 the installer knows."""
import os
import struct
import subprocess
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SETUP = os.path.join(ROOT, 'tools', 'setup', 'mw4vr_setup.ps1')
POWERSHELL = os.path.join(os.environ.get('SystemRoot', r'C:\Windows'), r'System32\WindowsPowerShell\v1.0\powershell.exe')


def dll(stamp, more=b''):
    """as much of a DLL as the installer reads: the PE header's place and its time stamp"""
    return b'MZ' + bytes(58) + struct.pack('<I', 64) + b'PE\0\0' + struct.pack('<HHI', 0x14c, 1, stamp) + bytes(4096) + more


CASES = {  # folder: (mw4hook.dll, the state)
    'v108': (dll(0x6b06a117, b'MW4Hook_GetApi'), 'old'),
    'dec18': (dll(0x6b25838f, b'MW4Hook_GetApi'), 'ok'),
    'v109': (dll(0x6b342e79, b'MW4Hook_GetApi'), 'ok'),
    'later': (dll(0x6b999999, b'MW4Hook_GetApi'), 'api'),
    'older': (dll(0x6a000000), 'other'),
    'nodll': (b'MZ' + b'\xff' * 5000, 'other'),
    'none': (None, 'none'),
}


@unittest.skipUnless(os.path.exists(POWERSHELL), 'Windows PowerShell only')
class HookState(unittest.TestCase):
    def test_builds(self):
        with tempfile.TemporaryDirectory() as tmp:
            for name, (data, _) in CASES.items():
                os.makedirs(os.path.join(tmp, name))
                if data is not None:
                    with open(os.path.join(tmp, name, 'mw4hook.dll'), 'wb') as f:
                        f.write(data)
            script = (". $env:MW4VR_T_SETUP -NoGui; foreach ($n in $env:MW4VR_T_NAMES -split ',') "
                      "{ \"$n=$(Get-HookState (Join-Path $env:MW4VR_T_DIR $n))\" }")
            env = dict(os.environ, MW4VR_T_SETUP=SETUP, MW4VR_T_DIR=tmp, MW4VR_T_NAMES=','.join(CASES))
            run = subprocess.run([POWERSHELL, '-NoProfile', '-ExecutionPolicy', 'Bypass', '-Command', script],
                                 env=env, capture_output=True, text=True, timeout=120)
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(run.stdout.split(), [f'{n}={state}' for n, (_, state) in CASES.items()])


if __name__ == '__main__':
    unittest.main()
