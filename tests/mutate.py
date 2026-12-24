# Do the tests find bugs? Plants one small error at a time into a copy of a source file and runs its tests:
# a mutant is killed when a test fails (or the copy no longer compiles), a survivor went unnoticed. The score
# is the share killed.
#   python tests/mutate.py            all scopes; fails (exit 1) when a score is below its floor
#   python tests/mutate.py core       the scopes named
#   python tests/mutate.py --check 100   also: 100 of the mutants built together are run the slow way, each in
#                                        a build of its own; a different verdict fails (exit 1)
#   python tests/mutate.py --each     every mutant in a build of its own (the slow way throughout)
#   set MUTATE_JOBS=2                 so many at a time (default: one for each processor)
# The floors (tests/mutation_floor.json) only rise: when new tests lift a score, raise its floor to it.
#
# A scope: the file; how its tests are run against a copy of it (command, environment); the comment sign;
# which operators; and what is left alone - lines (skip), blocks from a line to a line (skip_blocks), parts
# of lines (protect: (lines matching, parts matching)).
#
# All mutants in one build ('together': core.h): compiling the test program once for every mutant was nearly all of
# the time. A function with mutants gets, before its own body, a copy of that body for each of them - "if this
# mutant is asked for, run this copy" - and the test program is built once and run once per mutant, MC_MUTANT
# naming it. One mutant is active in a run, the others' copies are never entered: the verdict is the one a build
# of its own gives. What cannot be done so goes the slow way as before: a mutant outside a function's body (a
# constant, a signature), and one whose copy does not compile (it would take the whole build with it; alone it
# counts as killed, as it always did).
import json, os, re, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
VCVARS = r'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars32.bat'

# (pattern, replacement): each match on a line is one mutant
COMMON = [
    (r' <= ', ' < '), (r' >= ', ' > '), (r' < ', ' <= '), (r' > ', ' >= '),
    (r' == ', ' != '), (r' != ', ' == '),
    (r' \+ ', ' - '), (r' - ', ' + '), (r' \* ', ' / '), (r' / ', ' * '),
    (r' \+= ', ' -= '), (r' -= ', ' += '), (r' \*= ', ' /= '), (r' /= ', ' *= '),
]
PYTHON = COMMON + [
    (r' // ', ' * '), (r' //= ', ' *= '),
    (r'\bmin\(', 'max('), (r'\bmax\(', 'min('),
    (r' and ', ' or '), (r' or ', ' and '), (r'\bnot ', ''),
    (r'\bTrue\b', 'False'), (r'\bFalse\b', 'True'),
    (r'\bis None\b', 'is not None'), (r'\bis not None\b', 'is None'),
    (r'(?<![\w.])(\d+)(?![\w.])', lambda m: str(int(m.group(1)) + 1)),  # an integer, one more
    (r'(?<![\w.])(\d+\.\d+)(?![\w.])', lambda m: repr(float(m.group(1)) + 1)),
    (r'\.min\(', '.max('), (r'\.max\(', '.min('),
    (r'\bcontinue\b', 'pass'), (r'\breturn None\b', 'return 0'),
]
CPP = COMMON + [
    (r' && ', ' || '), (r' \|\| ', ' && '),
    (r'\btrue\b', 'false'), (r'\bfalse\b', 'true'),
    (r'(?<![\w.])(\d+)(?![\w.])', lambda m: str(int(m.group(1)) + 1)),
    (r'(?<![\w.])(\d+\.\d+)f\b', lambda m: repr(float(m.group(1)) + 1) + 'f'),
    (r'(?<![\w.)\]] )(?<![\w.)\]])-(?=[a-zA-Z(])', ''),  # a sign dropped
    (r'\bfmaxf\(', 'fminf('), (r'\bfminf\(', 'fmaxf('), (r'\bfabsf\(', '('),
    (r'\+\+', '--'), (r'\bcontinue;', ';'),
    (r'if \(!\(', 'if (('), (r'if \(!(?!\()', 'if ('),
]

SCOPES = [
    {'name': 'cockpit_convert', 'file': 'tools/cockpit_convert.py', 'ops': PYTHON, 'comment': '#',
     # (-f: the run ends at the first test that fails - one is enough to kill a mutant)
     'run': lambda path: ([sys.executable, 'tests/test_convert.py', '-f'], {'MW4VR_CONVERT': path} if path else {}),
     'skip': [r'^\s*log\(', r'^\s*#', r"^if __name__", r'^\s*""".*"""\s*$', r'^\s*main\(sys\.argv'],
     'skip_blocks': [(r'^\s*"""[^"]*$', r'"""')]},
    {'name': 'vr_screens', 'file': 'tools/vr_screens.py', 'ops': PYTHON, 'comment': '#',
     'run': lambda path: ([sys.executable, 'tests/test_vr_screens.py'], {'MW4VR_VR_SCREENS': path} if path else {}),
     'skip': [r'^\s*log\(', r'^\s*#', r"^if __name__", r'^\s*""".*"""\s*$', r'^\s*main\(sys\.argv'],
     'skip_blocks': [(r'^\s*"""[^"]*$', r'"""')]},
    # core.h: the constants' own values (enum) and the structs' layouts are not behaviour a test of the header
    # alone could see; a declared array's size neither (one more element changes nothing)
    {'name': 'core', 'file': 'mod/src/core.h', 'ops': CPP, 'comment': '//', 'vcvars': True, 'timeout': 30,
     'together': True,
     'run': lambda path: (['cmd', '/c', 'tests\\core_test.bat'] + ([os.path.dirname(path)] if path else []), {}),
     'skip': [r'^\s*//', r'^\s*#', r'^enum\b'],
     'skip_blocks': [(r'^struct\b', r'^\};')],
     'protect': [(r'^\s*(const |static )*(float|int|bool|unsigned)\b', r'\b\w+(\[\d+\])+(?= = \{|,|;)'),
                 (r'^\s*(const )?double\b', r'\b\w+\[\d+\](?= = \{|;)'),  # (a double array's size, as above)
                 # A bound that is its own value: at the bound itself both sides give the bound.
                 #   x > MAX ? MAX : ... x        x < MIN ? MIN : x        if (x < MIN) x = MIN;
                 (r'f > MC_TURN_MAX \? MC_TURN_MAX : f < MC_TURN_BACK \? MC_TURN_BACK : \(float\)f', r' [<>] '),
                 (r'tris < MC_COCKPIT_TRIS \? \(int\)MC_COCKPIT_TRIS : tris', r' < '),
                 (r'^\s*if \(own < 0\) own = 0;', r' < |(?<= < )0'),  # (whole numbers: under 1 is 0 or under)
                 (r'^\s*if \(own > period / 2\) own = period / 2;', r' > '),
                 # mcPaceStand: no time between two frames is no period, with or without this
                 (r'if \(period <= 0 \|\| dt <= 0\) return 0;', r'(?<=dt) <= '),
                 # mcListBox: one column more or less at the right is too narrow for a list, in either case
                 (r'x \+ wide < w; \+\+x', r'(?<=wide) < | \+ (?=wide)'),
                 # mcListBox: a bottom line found in the row below the picture makes a box mcListIn refuses
                 (r'by <= last \+ cut && by < h;', r'(?<=by) < (?=h)'),
                 # mcQuatFromM: the length is 0.5 at least or no number at all - never the bound itself
                 (r'^\s*if \(l > 1e-6f\)$', r' > '),
                 # the inset (headset on its own): a width is even, so over 4096 is over 4097; with no room the middle
                 # begins at 0 either way; a place at 0 rounds to 0; step 0 is the first step either way; a pause of
                 # 40 doubled is the cap; a step's share in per cent is never a percent and a half
                 (r'^\s*if \(out > 4096\) out = 4096,', r' > |(?<= > )4096'),
                 (r'\|\| px >= whole\) return 0;', r' >= '),
                 (r'return at <= 0 \? 0 : at >= \(float\)room', r'(?<=at) <= '),
                 (r'return k\[step < 0 \? 0 :', r'(?<=step) < |(?<=step < )0'),
                 (r'a\.pause = a\.pause < 40 \? 2 \* a\.pause : 80', r'(?<=pause) < '),
                 (r'mcInsetScale\(n\) \* 100 < \(float\)percent - 0\.5f', r'(?<=100) < '),
                 # mcAxisSpan: v is not 0 there (returned before); mcLeverStep: a product and a quotient below 0 alike
                 # where l.at is not 0, and l.at = 0 sets what is there where it is
                 (r'^\s*return v < 0 \? -a : a;', r' < '),
                 (r'^\s*if \(was \* l\.at < 0\) l\.at = 0;', r' \* '),
                 # McClock: never backwards - at the same time the same answer
                 (r'^\s*if \(at > c\.last\) c\.last = at;', r' > '),
                 (r'return q > c\.last \? c\.last = q : c\.last;', r'(?<=q) > ')]},
]


def code_part(line, sign):
    """the line without a trailing comment (quotes respected roughly)"""
    q = None
    for i, c in enumerate(line):
        if q:
            if c == q:
                q = None
        elif c in '\'"':
            q = c
        elif line.startswith(sign, i):
            return line[:i]
    return line


def mutants(lines, scope):
    """(line number, column, original text, mutated line)"""
    block_end = None
    for n, line in enumerate(lines):
        if block_end:
            if re.search(block_end, line):
                block_end = None
            continue
        for start, end in scope.get('skip_blocks', []):
            if re.search(start, line):
                block_end = end
                break
        if block_end or not line.strip() or any(re.search(p, line) for p in scope['skip']):
            continue
        code = code_part(line, scope['comment'])
        kept = [m.span() for when, what in scope.get('protect', []) if re.search(when, code) for m in re.finditer(what, code)]
        for pat, rep in scope['ops']:
            for m in re.finditer(pat, code):
                if any(a <= m.start() and m.end() <= b for a, b in kept):
                    continue
                new = rep(m) if callable(rep) else rep
                yield n, m.start(), m.group(0).strip(), line[:m.start()] + new + line[m.end():]


def vcvars_env():
    """the environment of a Visual Studio x86 command prompt (asked for once, not per mutant)"""
    out = subprocess.run('cmd /c ""%s" >nul 2>&1 && set"' % VCVARS, capture_output=True, text=True, errors='replace').stdout
    env = dict(line.split('=', 1) for line in out.splitlines() if '=' in line)
    return env if 'VSCMD_VER' in env else dict(os.environ)


def run_cmd(cmd, env, timeout):
    p = subprocess.Popen(cmd, cwd=ROOT, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        return p.wait(timeout)
    except subprocess.TimeoutExpired:  # a mutant that never ends: the whole tree goes (the test program is a grandchild)
        subprocess.run(['taskkill', '/T', '/F', '/PID', str(p.pid)], capture_output=True)
        p.wait()
        return -1


# The unchanged file's run is the first one: the compiler starts cold there (26 s on GitHub's runner for a build that
# takes 3 s afterwards), and a mutant's limit - made for a loop that never ends - would call sound tests failed.
FIRST_RUN_S = 300


def run_tests(scope, path, base_env, limit=None):
    cmd, extra = scope['run'](path)
    return run_cmd(cmd, dict(base_env, **extra), limit or scope.get('timeout', 120))


def jobs():
    return int(os.environ.get('MUTATE_JOBS') or 0) or os.cpu_count() or 4


def functions(lines):
    """the functions defined at a line's start: (the line its body opens on, the line of its closing brace, its type)"""
    out, n = [], 0
    while n < len(lines):
        m = re.match(r'static inline (.+?)\b\w+\(', lines[n])
        a = n
        n += 1
        if not m:
            continue
        while a < len(lines) and not lines[a].rstrip().endswith(('{', ';', '}')):
            a += 1  # (a signature over several lines)
        if a >= len(lines) or not lines[a].rstrip().endswith('{'):
            continue  # a declaration, or a function on one line: its mutants go the slow way
        b = a + 1
        while b < len(lines) and lines[b].rstrip() != '}':
            b += 1
        if b < len(lines):
            out.append((a, b, m.group(1).strip()))
            n = b + 1
    return out


def together_source(lines, funcs, live):
    """The file with a copy of its function's body for every mutant in live ({number: (line, new line)}).
    Returns the lines and, for each, the mutant it belongs to (None: the file's own)."""
    by_func = {}
    for k, (n, _) in sorted(live.items()):
        f = next(i for i, (a, b, _) in enumerate(funcs) if a < n < b)
        by_func.setdefault(f, []).append(k)
    opens = {funcs[f][0]: f for f in by_func}
    out = ['#include <cstdlib>', '#pragma warning(suppress : 4996)',
           'static const int g_mcMutant = getenv("MC_MUTANT") ? atoi(getenv("MC_MUTANT")) : -1;']
    own = [None] * len(out)
    for n, line in enumerate(lines):
        out.append(line)
        own.append(None)
        if n not in opens:
            continue
        a, b, kind = funcs[opens[n]]
        for k in by_func[opens[n]]:
            at, new = live[k]
            body = lines[a + 1:at] + [new] + lines[at + 1:b]
            copy = ['if (g_mcMutant == %d) return [&]() -> %s {' % (k, kind)] + body + ['}();']
            out += copy
            own += [k] * len(copy)
    return out, own


def run_together(scope, lines, muts, env, folder):
    """Builds as many of the mutants as can be into one test program and runs it once for each.
    Returns {number: killed?}; the mutants not in it are left to the slow way."""
    funcs = functions(lines)
    live = {k: (n, new) for k, (n, _, _, new) in enumerate(muts) if any(a < n < b for a, b, _ in funcs)}
    path = os.path.join(folder, os.path.basename(scope['file']))
    log = os.path.join(folder, 'core_test_build.log')
    cmd, extra = scope['run'](path)
    for _ in range(8):
        if not live:
            return {}
        out, own = together_source(lines, funcs, live)
        with open(path, 'w', encoding='utf-8', newline='\n') as f:
            f.write('\n'.join(out))
        code = run_cmd(cmd, dict(env, **extra), 600)  # (builds, and runs the tests with no mutant asked for)
        if code == 0:
            break
        bad = set()
        if os.path.exists(log):
            with open(log, errors='replace') as f:
                for m in re.finditer(r'%s\((\d+)\)\s*:\s*(?:fatal )?error' % re.escape(os.path.basename(path)), f.read()):
                    k = own[int(m.group(1)) - 1] if 0 < int(m.group(1)) <= len(own) else None
                    if k is not None:
                        bad.add(k)
        if not bad:  # it does not build, or its tests fail unmutated, and no mutant is to blame: all the slow way
            print('   %s: the build of all mutants together did not work (code %d) - each in its own' % (scope['name'], code))
            return {}
        for k in bad:
            del live[k]
    else:
        return {}
    exe = os.path.join(folder, 'core_test.exe')

    def one(k):
        return k, run_cmd([exe], dict(env, MC_MUTANT=str(k)), scope.get('timeout', 120)) != 0
    with ThreadPoolExecutor(jobs()) as pool:
        return dict(pool.map(one, sorted(live)))


def run_scope(scope, each=False, check=0):
    src = os.path.join(ROOT, scope['file'])
    with open(src, encoding='utf-8') as f:
        lines = f.read().split('\n')
    env = vcvars_env() if scope.get('vcvars') else dict(os.environ)
    t0 = time.time()
    code = run_tests(scope, None, env, FIRST_RUN_S)
    if code != 0:
        print('%s: the tests fail on the unchanged file - nothing mutated (%s after %.0f s)'
              % (scope['name'], 'no end' if code == -1 else 'exit code %d' % code, time.time() - t0))
        return None
    killed, survivors = 0, []
    t0 = time.time()
    muts = list(mutants(lines, scope))
    differ = []
    with tempfile.TemporaryDirectory() as d:
        def one(job):  # each mutant in a folder of its own, several at a time
            k, (n, col, what, new) = job
            os.mkdir(os.path.join(d, str(k)))
            path = os.path.join(d, str(k), os.path.basename(scope['file']))
            with open(path, 'w', encoding='utf-8', newline='\n') as f:
                f.write('\n'.join(lines[:n] + [new] + lines[n + 1:]))
            return k, run_tests(scope, path, env) != 0
        dead = {}
        if scope.get('together') and not each:
            os.mkdir(os.path.join(d, 'together'))
            dead = run_together(scope, lines, muts, env, os.path.join(d, 'together'))
        n_together = len(dead)
        with ThreadPoolExecutor(jobs()) as pool:
            if check and dead:  # some of them the slow way too: the verdicts must agree
                ks = sorted(dead)
                picked = [ks[i * len(ks) // check] for i in range(min(check, len(ks)))]
                for k, d2 in pool.map(one, [(k, muts[k]) for k in picked]):
                    if d2 != dead[k]:
                        differ.append((k, dead[k], d2))
                print('   %s: %d mutants also run each in a build of its own - %d verdicts differ' %
                      (scope['name'], len(picked), len(differ)))
            dead.update(pool.map(one, [(k, m) for k, m in enumerate(muts) if k not in dead]))
        for k, (n, col, what, new) in enumerate(muts):
            if dead[k]:
                killed += 1
            else:
                survivors.append((n + 1, what, new.strip()))
    total = killed + len(survivors)
    score = 100.0 * killed / total if total else 100.0
    print('%s: %d of %d mutants killed, %.1f %% (%.0f s%s)' % (
        scope['name'], killed, total, score, time.time() - t0,
        '; %d of them in one build' % n_together if scope.get('together') and not each else ''))
    for k, a, b in differ:
        print('   DIFFERENT  %s:%d  %s  - together: %s, alone: %s' % (
            scope['file'], muts[k][0] + 1, muts[k][3].strip()[:90], 'killed' if a else 'survived', 'killed' if b else 'survived'))
    if differ:
        return None
    for n, what, new in survivors:
        print('   survived  %s:%d  %-6s -> %s' % (scope['file'], n, what, new[:110]))
    return score


def main():
    if os.name == 'nt':  # a crashing mutant ends quietly, without Windows' error box
        import ctypes
        ctypes.windll.kernel32.SetErrorMode(0x8003)
    args = sys.argv[1:]
    check = int(args[args.index('--check') + 1]) if '--check' in args else 0
    if check:
        del args[args.index('--check'):args.index('--check') + 2]
    names = [a for a in args if not a.startswith('-')]
    floor_file = os.path.join(HERE, 'mutation_floor.json')
    floors = {}
    if os.path.exists(floor_file):
        with open(floor_file) as f:
            floors = json.load(f)
    ok = True
    for scope in SCOPES:
        if names and scope['name'] not in names:
            continue
        score = run_scope(scope, '--each' in args, check)
        floor = floors.get(scope['name'], 0)
        if score is None or score + 1e-9 < floor:
            print('   BELOW THE FLOOR of %s %%' % floor)
            ok = False
        elif score >= floor + 1:
            print('   above its floor of %s %%: raise it in tests/mutation_floor.json' % floor)
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()
