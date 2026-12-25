"""Test runs on a headset of its own (WinlatorXR), driven over adb: nobody wears it, nobody presses a key.

Needed once: mw4run.exe (tools/quest/mw4run.cpp, built by tools/quest/build.bat) in the game's folder on the
headset. Every run opens the container anew with it (--container: its number in WinlatorXR): a game that had to be
ended by force leaves a container behind in which the next one hangs.

    python tools/quest/run.py --pilot <pilot> --map 1 --lance 3 --set now: --set plain:water_plain=0

Every --set is a run: a name, then settings of [vr] in mw4vr.ini for it alone, with commas ("input.<key>=<value>":
of [input], "hook.<key>=<value>" is one of mw4hook.ini, "env.<name>=<value>" a variable of the container's, the
emulator's among them; "container=<number>" another container). The battle is started by mw4hook's "instant action
by code", the keys come from a test plan (mod/src/e2e.cpp). The headset is told that it is worn while the runs go
on, and the settings' files come back at the end. A run whose pictures stop for a minute counts as frozen; its log
is kept (with jerk_log=1 every thread's place stands in it).
With another device or an emulator on the same PC: name the headset in the variable ANDROID_SERIAL first.
"""

import argparse
import csv
import os
import re
import statistics
import subprocess
import sys
import tempfile
import time

INI, HOOK = 'mw4vr.ini', 'mw4hook.ini'
APP = 'com.winlator.cmod'
BENCH = 'mw4vr_bench.txt'
KEPT = ('mw4vr.log', 'mw4vr_perf.csv', 'mw4vr_e2e.csv', 'mw4hook.log', 'mw4hook_stats.txt', 'options.ini', BENCH)
PARTS = ('us', 'eye0', 'eye1', 'ours', 'wait', 'endf')


def adb(*args, check=True):
    """an adb command's output"""
    env = dict(os.environ, MSYS_NO_PATHCONV='1')
    r = subprocess.run(['adb', *args], capture_output=True, env=env, timeout=180)
    out, err = (b.decode('utf-8', 'replace').replace('\r', '') for b in (r.stdout, r.stderr))
    if check and r.returncode:
        raise RuntimeError(f'adb {args[0]}: {err.strip() or out.strip()}')
    return out


def locked():
    """a lock screen with a PIN or a pattern is up: that is the owner's to open"""
    return bool(re.search(r'deviceLocked=1', adb('shell', 'dumpsys trust', check=False)))


def wake():
    """the headset awake and told that it is worn (between two series it goes to sleep)"""
    for _ in range(10):
        adb('shell', 'input keyevent KEYCODE_WAKEUP')
        adb('shell', 'am broadcast -a com.oculus.vrpowermanager.prox_close')
        time.sleep(2)
        if 'mWakefulness=Awake' in adb('shell', 'dumpsys power'):
            return True
    return False


def changed(data, values):
    """an .ini's bytes with other values; a key that is not there goes into [vr], 'input.key' into [input] - of the
    sections [quality] alone is made where it is missing"""
    for name, value in values.items():
        section, _, key = name.rpartition('.')
        line = f'{key}={value}'.encode()

        def instead(_m: re.Match[bytes], new: bytes = line) -> bytes:  # (a function: the value may hold backslashes)
            return new

        def below(m: re.Match[bytes], new: bytes = line) -> bytes:
            return m.group(0) + new + m.group(1)

        data, n = re.subn(rb'(?m)^' + re.escape(key.encode()) + rb'=[^\r\n]*', instead, data, count=1)
        if not n:
            data, n = re.subn(rb'(?m)^\[' + (section or 'vr').encode() + rb'\](\r?\n)', below, data, count=1)
        if not n and section == 'quality':
            data, n = data.rstrip() + b'\r\n\r\n[quality]\r\n' + line + b'\r\n', 1
        if not n:
            raise ValueError(f'no place for {key}')
    return data


def parse_set(text):
    """'name:key=value,key=value' as (name, settings of mw4vr.ini, of mw4hook.ini, the container's variables)"""
    name, _, rest = text.partition(':')
    own, hook, env = {}, {}, {}
    for part in filter(None, re.split(r'(?<!\\),', rest)):  # (a comma within a value: \,)
        key, eq, value = part.replace('\\,', ',').partition('=')
        if not eq:
            raise ValueError(f'{part}: no value')
        if key.startswith('hook.'):
            hook[key[5:]] = value
        elif key.startswith('env.'):
            env[key[4:]] = value
        else:
            own[key] = value
    return name, own, hook, env


def phases(rows, spans):
    """each span's frames a second and its parts' mean times, ms"""
    out = {}
    for name, a, b in spans:
        part = [r for r in rows if a <= float(r['t']) < b]
        if len(part) < 30:
            continue
        us = sorted(float(r['us']) for r in part)
        out[name] = {'n': len(part), 'fps': 1e6 * len(part) / sum(us), 'p99': us[int(len(us) * 0.99)] / 1000}
        out[name].update({k: statistics.fmean(float(r[k]) for r in part) / 1000 for k in PARTS})
    return out


def seconds(clock):
    """'07:31:46.464' as seconds of the day"""
    h, m, s = clock.split(':')
    return int(h) * 3600 + int(m) * 60 + float(s)


def shown(log, system, spans):
    """what reached the eyes: new pictures a second and the compositor's count of old ones, from the system's line"""
    start = re.search(r"(?m)^([\d:.]+) .*the plan's clock starts", log)
    if not start:
        return {}
    start = seconds(start[1])
    lines = [
        (seconds(m[1]) - start, float(m[2]), float(m[3]), float(m[4]))
        for m in re.finditer(r'(?m)^\S+ ([\d:.]+) .*?FPS=(\d+)/.*?Stale=(\d+),.*?App=([\d.]+)ms', system)
    ]
    out = {}
    for name, a, b in spans:
        part = [x for x in lines if a + 1 <= x[0] < b]  # (a line tells of the second before it)
        if part:
            columns = list(zip(*part, strict=True))[1:]
            out[name] = dict(zip(('shown', 'stale', 'app'), map(statistics.fmean, columns), strict=True))
    return out


class Headset:
    """the game's folder on the headset"""

    def __init__(self, folder):
        self.folder = folder

    def sh(self, command, check=True):
        return adb('shell', f'cd {self.folder} && {command}', check=check)

    def push(self, data, name):
        """whole or not at all: written under another name first"""
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, 'f')
            with open(path, 'wb') as f:
                f.write(data)
            adb('push', path, f'{self.folder}/{name}.new')
        self.sh(f'mv -f {name}.new {name} && touch {name}')

    def pull(self, name, to):
        adb('pull', f'{self.folder}/{name}', to, check=False)

    def state(self):
        """what the helper tells: its word, its count"""
        lines = self.sh('cat mw4run_is.txt 2>/dev/null', check=False).split('\n')
        return (lines[0].split() or [''])[0], lines[1] if len(lines) > 1 else ''

    def open_container(self, number, env):
        """the app closed and opened anew, with the helper in the container"""
        entry = (
            '[Desktop Entry]\nType=Application\nName=mw4run\nExec=env wine D:\\\\\\\\MW4\\\\\\\\mw4run.exe\n'
            f'container_id={number}\n\n[Extra Data]\nautoclose=0\n'
        )
        if env:
            entry += 'envVars=' + ' '.join(f'{k}={v}' for k, v in env.items()) + '\n'
        adb('shell', f'am force-stop {APP}')
        self.push(entry.encode(), 'mw4run.desktop')
        self.sh('rm -f mw4run_is.txt mw4run_do.txt')
        adb(
            'shell',
            f'am start -n {APP}/com.winlator.xr.runtime.MetaQuest --ei container_id {number} '
            f'--es shortcut_path {self.folder}/mw4run.desktop',
        )

    def helper(self):
        """does the helper run?"""
        was = self.state()[1]
        for _ in range(60):  # (the container starts; the helper stands still for some seconds then)
            time.sleep(1)
            if self.state()[1] not in ('', was):
                return True
        return False

    def wait_for(self, words, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if self.state()[0] in words:
                return True
            time.sleep(1)
        return False


def one_run(q, args, plan, out):
    """one_battle, with the system's own figures written along"""
    with open(os.path.join(out, 'system.txt'), 'wb') as f:
        system = subprocess.Popen(
            ['adb', 'logcat', '-v', 'time', '-T', '1', '-s', 'VrApi:I'], stdout=f, stderr=subprocess.DEVNULL
        )
        try:
            return one_battle(q, args, plan, out)
        finally:
            system.kill()
            system.wait()


def one_battle(q, args, plan, out):
    """starts the game, waits for the plan's end; 'done', 'frozen', 'ended' or 'late'"""
    q.sh('rm -f ' + ' '.join(n for n in KEPT if n != 'options.ini'))  # (a game that does not start leaves none behind)
    q.push(plan.encode(), 'mw4vr_plan.ini')
    battle = (
        f'pilot={args.pilot};mech={args.mech};map={args.map};diff={args.diff};lance={args.lance};mates={args.mates}'
        + args.more
    )
    more = 'env MW4VR_BENCH=1\n' if args.bench else ''
    q.push(f'{more}env MW4VR_E2E=D:\\MW4\\mw4vr_plan.ini\nenv MW4HOOK_IA={battle}\nstart\n'.encode(), 'mw4run_do.txt')
    if not q.wait_for(('running',), 20):
        return 'ended'
    began = moved = time.monotonic()
    size, why = '', 'late'
    while time.monotonic() - began < args.timeout:
        time.sleep(5)
        if q.state()[0] != 'running':
            why = 'ended'
            break
        now, _, last = q.sh('stat -c %s mw4vr_e2e.csv; tail -n 2 mw4vr_e2e.csv | head -n 1', check=False).partition(
            '\n'
        )
        if now != size:
            size, moved = now, time.monotonic()
        elif time.monotonic() - moved > 60:
            why = 'frozen'
            break
        if args.bench and 'steps=' in q.sh(f'cat {BENCH} 2>/dev/null', check=False):
            why = 'done'
            break
        cells = last.split(',')
        if len(cells) > 3 and re.fullmatch(r'-?[\d.]+', cells[2]) and float(cells[2]) >= args.seconds:
            why = 'done'
            break
    q.push(b'stop\n', 'mw4run_do.txt')
    q.wait_for(('ended', 'idle'), 30)
    for name in KEPT:
        q.pull(name, out)
    newest = q.sh('ls -t mw4vr_shots/ | grep stereo | head -n 1', check=False).strip()
    if newest:
        q.pull(f'mw4vr_shots/{newest}', os.path.join(out, 'shot.bmp'))
    return why


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--pilot', required=True)
    p.add_argument('--mech', default='Mad Cat')
    p.add_argument('--map', type=int, default=1)
    p.add_argument('--lance', type=int, default=3, help='lancemates')
    p.add_argument('--mates', default='Mad Cat', help='their mechs')
    p.add_argument('--diff', type=int, default=1)
    p.add_argument('--more', default='', help="more of mw4hook's words for the battle, with a leading ;")
    p.add_argument('--set', action='append', dest='sets', help='name:key=value,hook.key=value')
    p.add_argument('--keys', default='3:W:60')
    p.add_argument('--shots', default='')
    p.add_argument('--axes', default='', help="the game's joystick, as e2e.cpp has it")
    p.add_argument('--seconds', type=float, default=90)
    p.add_argument('--phase', action='append', help='name:from:to, seconds of the plan')
    p.add_argument(
        '--stay-awake', action='store_true', help='another series follows: the headset is not let go to sleep'
    )
    p.add_argument(
        '--bench', action='store_true', help='the benchmark (mod/src/cost.cpp) once the battle runs; the mech stands'
    )
    p.add_argument('--container', type=int, default=3)
    p.add_argument('--timeout', type=float, default=420)
    p.add_argument('--folder', default='/sdcard/Download/MW4')
    p.add_argument('--out', required=True)
    args = p.parse_args()
    sets = [parse_set(s) for s in args.sets or ['now:']]
    spans = [(n, float(a), float(b)) for n, a, b in (s.split(':') for s in args.phase or [f'all:5:{args.seconds}'])]
    if args.bench:
        args.keys, args.seconds = '', max(args.seconds, 150)
    plan = f'[e2e]\nstill=1\nperf=1\nkeys={args.keys}\nshots={args.shots}\naxes={args.axes}\n'
    q = Headset(args.folder)
    if q.state()[0] == 'running' and q.sh('pidof MW4Mercs.exe', check=False).strip():
        sys.exit('the game runs already - nothing done')
    kept = {}
    for name in (INI, HOOK):
        with tempfile.TemporaryDirectory() as d:
            q.pull(name, os.path.join(d, 'f'))
            with open(os.path.join(d, 'f'), 'rb') as f:
                kept[name] = f.read()
    if not wake():
        sys.exit('the headset does not wake up')
    if locked():
        adb('shell', 'am broadcast -a com.oculus.vrpowermanager.automation_disable', check=False)
        sys.exit('the headset is locked - put it on, unlock it, and start this again')
    bad = 0
    try:
        for i, (name, own, hook, env) in enumerate(sets):
            out = os.path.join(args.out, f'{i:02d}_{name}')
            os.makedirs(out, exist_ok=True)
            q.open_container(own.pop('container', args.container), env)
            q.push(changed(kept[INI], own), INI)
            q.push(changed(kept[HOOK], hook), HOOK)
            why = one_run(q, args, plan, out) if q.helper() else 'no helper'
            bad += why != 'done'
            print(f'== {name}: {why}', flush=True)
            path = os.path.join(out, BENCH)
            if args.bench and os.path.exists(path):
                q.pull(INI, out)  # (what the benchmark set)
                with open(path, encoding='utf-8', errors='replace') as f:
                    print('   ' + ' '.join(f.read().split()), flush=True)
            path = os.path.join(out, 'mw4vr_perf.csv')
            if os.path.exists(path):
                with open(path, encoding='utf-8', errors='replace') as f:
                    rows = [r for r in csv.DictReader(f) if r.get('api') and re.fullmatch(r'-?[\d.]+', r['t'] or '')]
                texts = []
                for name_ in ('mw4vr.log', 'system.txt'):
                    with open(os.path.join(out, name_), encoding='utf-8', errors='replace') as f:
                        texts.append(f.read())
                seen = shown(texts[0], texts[1], spans)
                for phase, v in phases(rows, spans).items():
                    v.update(seen.get(phase, {}))
                    print(f'   {phase}: ' + ' '.join(f'{k} {x:.1f}' for k, x in v.items()), flush=True)
    finally:
        for name, data in kept.items():
            q.push(data, name)
        adb('shell', f'am force-stop {APP}', check=False)
        if not args.stay_awake:  # (asleep it locks itself: the next series needs its owner then)
            adb('shell', 'am broadcast -a com.oculus.vrpowermanager.automation_disable', check=False)
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
