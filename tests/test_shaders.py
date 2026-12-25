# Do the mod's shaders compile? The game compiles them when it starts (D3DCompile); a slip in one would show
# only there, as a missing cockpit. Here the Windows SDK's fxc compiles the same texts with the same entry
# points and targets. Skipped where no fxc is found (FXC names one; otherwise the Windows Kits are searched).
import glob, os, re, subprocess, tempfile, unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', 'mod', 'src')


def find_fxc():
    if os.environ.get('FXC'):
        return os.environ['FXC']
    found = sorted(glob.glob(r'C:\Program Files (x86)\Windows Kits\10\bin\*\x86\fxc.exe'))
    return found[-1] if found else None


FXC = find_fxc()


def read(name):
    with open(os.path.join(SRC, name), encoding='utf-8') as f:
        return f.read()


def hlsl_in(name):
    """the text between R"HLSL( and )HLSL" of a source file. A long text is written in parts that follow one
    another (a string of the compiler's is 16380 bytes at most), with nothing but comments between them: the
    compiler makes one string of them, and so does this"""
    text = read(name)
    parts = list(re.finditer(r'R"HLSL\((.*?)\)HLSL"', text, re.S))
    assert parts, name
    for a, b in zip(parts, parts[1:]):  # one text, not two that stand in the same file
        assert not re.sub(r'//.*', '', text[a.end():b.start()]).strip(), name
    return ''.join(m.group(1) for m in parts)


def compile_calls():
    """(text's variable, entry point, target) of every D3DCompile call in the mod's sources"""
    calls = []
    for name in sorted(os.listdir(SRC)):
        if name.endswith('.cpp'):
            calls += re.findall(r'g_compile\((\w+), sizeof\(\1\) - 1, "[^"]*", (?:nullptr|defs), nullptr, "(\w+)", "(\w+)"', read(name))
    return calls


class Sources(unittest.TestCase):
    def test_header_is_the_hlsl_file(self):
        # eye_tl_vs.h holds eye_tl_vs.hlsl as a string: the two must not drift apart
        self.assertEqual(hlsl_in('eye_tl_vs.h').strip(), read('eye_tl_vs.hlsl').strip())

    def test_every_compile_call_is_known(self):
        self.assertEqual(sorted(compile_calls()), [('g_aaHlsl', 'ps', 'ps_5_0'), ('g_aaHlsl', 'ps', 'ps_5_0'), ('g_aaHlsl', 'ps_lin', 'ps_5_0'), ('g_aaHlsl', 'ps_lin', 'ps_5_0'), ('g_aaHlsl', 'ps_seat', 'ps_5_0'), ('g_aaHlsl', 'ps_sharp', 'ps_5_0'), ('g_aaHlsl', 'ps_time', 'ps_5_0'), ('g_aaHlsl', 'vs', 'vs_5_0'),
                                                 ('g_btHlsl', 'ps', 'ps_5_0'), ('g_btHlsl', 'ps_mask', 'ps_5_0'), ('g_btHlsl', 'vs', 'vs_5_0'), ('g_crHlsl', 'ps_cross', 'ps_5_0'), ('g_crHlsl', 'ps_menu', 'ps_5_0'), ('g_crHlsl', 'ps_plain', 'ps_5_0'), ('g_crHlsl', 'ps_quad', 'ps_5_0'), ('g_crHlsl', 'ps_rest', 'ps_5_0'), ('g_crHlsl', 'vs', 'vs_5_0'), ('g_crHlsl', 'vs_quad', 'vs_5_0'),
                                                 ('g_eyeTlHlsl', 'main', 'vs_5_0'), ('g_inHlsl', 'ps', 'ps_5_0'), ('g_inHlsl', 'vs', 'vs_5_0'), ('g_labHlsl', 'ps', 'ps_5_0'), ('g_labHlsl', 'ps_away', 'ps_5_0'), ('g_labHlsl', 'ps_back', 'ps_5_0'), ('g_labHlsl', 'ps_front', 'ps_5_0'), ('g_labHlsl', 'ps_pointer', 'ps_5_0'),
                                                 ('g_labHlsl', 'ps_relief', 'ps_5_0'), ('g_labHlsl', 'ps_stands', 'ps_5_0'), ('g_labHlsl', 'vs', 'vs_5_0'), ('g_labHlsl', 'vs_relief', 'vs_5_0'), ('g_m5Hlsl', 'ps', 'ps_5_0'), ('g_m5Hlsl', 'vs', 'vs_5_0'),
                                                 ('g_maskHlsl', 'ps', 'ps_5_0'), ('g_maskHlsl', 'ps_arm', 'ps_5_0'), ('g_maskHlsl', 'ps_move', 'ps_5_0'), ('g_maskHlsl', 'ps_mv', 'ps_5_0'),
                                                 ('g_maskHlsl', 'ps_obj', 'ps_5_0'),
                                                 ('g_maskHlsl', 'vs', 'vs_5_0'), ('g_maskHlsl', 'vs_arm', 'vs_5_0'), ('g_maskHlsl', 'vs_obj', 'vs_5_0'),
                                                 ('g_mkHlsl', 'cs_edges', 'cs_5_0'), ('g_mkHlsl', 'cs_pair', 'cs_5_0'), ('g_mkHlsl', 'ps_mark', 'ps_5_0'), ('g_mkHlsl', 'ps_out', 'ps_5_0'), ('g_mkHlsl', 'ps_patch', 'ps_5_0'), ('g_mkHlsl', 'vs_mark', 'vs_5_0'), ('g_mkHlsl', 'vs_patch', 'vs_5_0'),
                                                 ('g_recHlsl', 'ps', 'ps_5_0'), ('g_recHlsl', 'vs', 'vs_5_0'),
                                                 ('g_turnHlsl', 'ps', 'ps_5_0'), ('g_turnHlsl', 'vs', 'vs_5_0'), ('g_waHlsl', 'ps', 'ps_5_0')])


@unittest.skipUnless(FXC and os.path.exists(FXC), 'no fxc.exe (Windows SDK)')
class Compile(unittest.TestCase):
    TEXTS = {'g_aaHlsl': 'aa.cpp', 'g_btHlsl': 'between.cpp', 'g_inHlsl': 'inset.cpp', 'g_eyeTlHlsl': 'eye_tl_vs.h', 'g_m5Hlsl': 'mw5.cpp', 'g_crHlsl': 'cross.cpp', 'g_mkHlsl': 'mark_hlsl.h', 'g_labHlsl': 'lab.cpp', 'g_recHlsl': 'rec.cpp', 'g_maskHlsl': 'mask.cpp', 'g_turnHlsl': 'vr.cpp', 'g_waHlsl': 'water.cpp'}

    def test_all(self):
        for var, entry, target in compile_calls():
            with self.subTest(shader=var, entry=entry), tempfile.TemporaryDirectory() as d:
                src, out = os.path.join(d, 'shader.hlsl'), os.path.join(d, 'shader.cso')
                with open(src, 'w', encoding='ascii') as f:
                    f.write(hlsl_in(self.TEXTS[var]))
                r = subprocess.run([FXC, '/nologo', '/O3', '/T', target, '/E', entry, '/Fo', out, src], capture_output=True, text=True, errors='replace')
                self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
                self.assertGreater(os.path.getsize(out), 100)
                self.assertNotIn('warning', (r.stdout + r.stderr).lower(), r.stdout + r.stderr)

    def test_a_broken_shader_fails(self):
        # the test itself: fxc's verdict is read rightly
        with tempfile.TemporaryDirectory() as d:
            src = os.path.join(d, 'shader.hlsl')
            with open(src, 'w', encoding='ascii') as f:
                f.write(hlsl_in('mw5.cpp').replace('float4', 'float5', 1))
            r = subprocess.run([FXC, '/nologo', '/T', 'vs_5_0', '/E', 'vs', '/Fo', os.path.join(d, 'x.cso'), src], capture_output=True)
            self.assertNotEqual(r.returncode, 0)


if __name__ == '__main__':
    unittest.main()
