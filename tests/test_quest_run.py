# tools/quest/run.py: the parts that need no headset.
import importlib.util
import os
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SPEC = importlib.util.spec_from_file_location('quest_run', os.path.join(HERE, '..', 'tools', 'quest', 'run.py'))
run = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(run)


class Settings(unittest.TestCase):
    def test_parse(self):
        self.assertEqual(run.parse_set('now:'), ('now', {}, {}, {}))
        self.assertEqual(run.parse_set('a:x=1,hook.timing=0,y=2 3,env.T=1'),
                         ('a', {'x': '1', 'y': '2 3'}, {'timing': '0'}, {'T': '1'}))
        with self.assertRaises(ValueError):
            run.parse_set('a:x')

    def test_changed_keeps_the_rest(self):
        ini = b'[eye]\r\nx=1\r\n[vr]\r\n; fast=9\r\nfast=0\r\nfast_clock=1\r\n'
        self.assertEqual(run.changed(ini, {'fast': '1'}), ini.replace(b'\r\nfast=0', b'\r\nfast=1'))
        self.assertEqual(run.changed(ini, {'new': r'D:\1'}), ini.replace(b'[vr]\r\n', b'[vr]\r\nnew=D:\\1\r\n'))
        self.assertEqual(run.changed(ini, {}), ini)
        with self.assertRaises(ValueError):
            run.changed(b'[d3d11]\n', {'gone': '1'})

    def test_changed_makes_the_quality_section(self):
        got = run.changed(b'[vr]\r\na=1\r\n', {'quality.steps': 'quest', 'quality.fps': '36'})
        self.assertEqual(got, b'[vr]\r\na=1\r\n\r\n[quality]\r\nfps=36\r\nsteps=quest\r\n')

    def test_phases(self):
        rows = [dict({k: '20000' for k in run.PARTS}, t=str(i / 50)) for i in range(200)]
        got = run.phases(rows, [('a', 0, 2), ('none', 90, 99)])
        self.assertEqual(list(got), ['a'])
        self.assertEqual((got['a']['n'], round(got['a']['fps']), got['a']['us']), (100, 50, 20))


if __name__ == '__main__':
    unittest.main()
