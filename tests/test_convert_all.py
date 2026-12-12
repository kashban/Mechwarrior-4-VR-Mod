# Tests of tools/convert_all.py on a made-up export: the game's cockpits, and those of them the MechWarrior 5 mod
# MechWarriorVR rebuilt (<export root>/vr: the mesh, and the blueprint that places its screens).
#   python -m unittest discover -s tests
import contextlib, io, os, sys, tempfile, unittest
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', 'tools'))
import packages as pk
import convert_all as ca
import cockpit_convert as cc
from test_convert import quad, two_monitors, write_gltf, put, get

MESH = ('Game', 'Objects', 'Mechs', 'Atlas', 'Model', 'Cockpit')
CONSOLE = {'RelativeRotation': (20.0, 90.0, 0.0), 'RelativeScale3D': (0.024, 0.024, 0.024), 'DrawSize': (600, 600)}


def export(d, vr=True, blueprint=True, screens=None, own=True, named=None):
    """an export root in d: the Atlas's cockpit of the game (two monitor faces), a Crab's the mod did not touch, and
    under vr the Atlas as rebuilt (a hull only) with its blueprint. -> the root"""
    root = os.path.join(d, 'export')
    rows = []
    for mech, folder in (('Atlas', MESH), ('Crab', ('Game', 'Objects', 'Mechs', 'Crab', 'Model', 'Cockpit'))):
        at = os.path.join(root, *folder)
        os.makedirs(at)
        os.replace(write_gltf(at, [('Hull_MTI',) + quad(-1, -1, 1, 1, -3), ('Panels_MTI',) + two_monitors()]),
                   os.path.join(at, mech + '_Cockpit_SKM.gltf'))
        rows.append('%s\t%s' % (mech, os.path.join(at, mech + '_Cockpit_SKM')))
    put(os.path.join(root, 'cockpits.txt'), '\n'.join(rows) + '\n')
    if vr:
        at = os.path.join(root, 'vr', *MESH)
        os.makedirs(at)
        os.replace(write_gltf(at, named or [('Hull_MTI',) + quad(-2, -1, 2, 1, -3), ('Panels_MTI',) + two_monitors()]),
                   os.path.join(at, 'Atlas_Cockpit_SKM.gltf'))
    if own:  # the mesh from the mod's own files: wider still, its materials without their names
        at = os.path.join(root, 'vr', 'own', *MESH)
        os.makedirs(at)
        os.replace(write_gltf(at, [('dummy_material_0',) + quad(-3, -1, 3, 1, -3), ('dummy_material_1',) + two_monitors()]),
                   os.path.join(at, 'Atlas_Cockpit_SKM.gltf'))
    if blueprint:
        if screens is None:
            screens = [('VR_WeaponsScreenComponent', {**CONSOLE, 'RelativeLocation': (18.0, -47.0, -30.0)}, 'VR_ScreenManager'),
                       ('VR_MapScreenComponent', {**CONSOLE, 'RelativeLocation': (0.0, -47.0, -30.0)}, 'VR_ScreenManager'),
                       ('VR_ObjectivesScreenComponent', {**CONSOLE, 'RelativeLocation': (-40.0, -47.0, -30.0)}, 'VR_ScreenManager')]
        pk.cockpit(os.path.join(root, 'vr', 'UmodelSaved', *MESH, 'Atlas_Cockpit.uasset'), screens)
    return root


def run(root, out, *more):
    said = io.StringIO()
    with contextlib.redirect_stdout(said):
        ca.main(['convert_all.py', root, out, *more])
    return said.getvalue().split('\n')


class Rebuilt(unittest.TestCase):
    def test_the_rebuilt_cockpit_with_the_blueprints_screens(self):
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, 'out')
            said = run(export(d), out)
            self.assertEqual(said[:3], ['atlas             3 monitors,    0 MB, as MechWarriorVR rebuilt it', 'crab              2 monitors,    0 MB',
                                        '2 converted, 0 failed'])
            atlas = cc.read_mwc(os.path.join(out, 'atlas.mwc'))
            self.assertEqual([g['name'] for g in atlas], ['Hull_MTI', 'Panels_MTI', 'SCREEN:0', 'SCREEN:1', 'SCREEN:2'])
            np.testing.assert_allclose(atlas[0]['verts'][:, 0].min(), -3)  # the mesh from the mod's own files, named by the other
            np.testing.assert_allclose([g['verts'][:, 0].mean() for g in atlas[2:]], [-0.40, 0.0, 0.18], atol=1e-6)
            ini = get(os.path.join(out, 'atlas.ini'), 'r')
            self.assertIn('; radar\nscreen_1=' + cc.HUD_PARTS['radar'], ini)
            self.assertIn('; weapons\nscreen_2=' + cc.HUD_PARTS['weapons'], ini)
            self.assertNotIn('\nscreen_0=', ini)
            self.assertFalse(os.path.exists(os.path.join(out, 'atlas.ini.new')))
            # the cockpit the mod left alone: the game's, its monitors found among its faces
            self.assertEqual([g['name'] for g in cc.read_mwc(os.path.join(out, 'crab.mwc'))], ['Hull_MTI', 'SCREEN:0', 'SCREEN:1'])

    def test_as_the_game_has_it_where_a_part_is_missing(self):
        for kind in ({'vr': False}, {'blueprint': False}, {'screens': []}, {'own': False},
                     {'named': [('Hull_MTI',) + quad(-2, -1, 2, 1, -3)]},  # another mod's cockpit, of other parts
                     {'screens': [('VR_MapScreenComponent', CONSOLE, 'VR_CameraRoot')]}):
            with tempfile.TemporaryDirectory() as d:
                out = os.path.join(d, 'out')
                said = run(export(d, **kind), out)
                self.assertEqual(said[0], 'atlas             2 monitors,    0 MB', kind)
                self.assertEqual([g['name'] for g in cc.read_mwc(os.path.join(out, 'atlas.mwc'))], ['Hull_MTI', 'SCREEN:0', 'SCREEN:1'])

    def test_a_blueprint_that_is_none(self):
        with tempfile.TemporaryDirectory() as d:
            root = export(d)
            good = os.path.join(root, 'vr', 'UmodelSaved', *MESH, 'Atlas_Cockpit.uasset')
            blueprints = ca.vr.index(os.path.join(root, 'vr', 'UmodelSaved'))
            with open(good[:-len('uasset')] + 'uexp', 'wb') as f:
                f.write(b'cut')
            said = []
            path = os.path.join(root, *MESH, 'Atlas_Cockpit_SKM')
            self.assertIsNone(ca.rebuilt(root, path, blueprints, lambda *a: said.append(a[0])))
            self.assertEqual(len(said), 1)
            self.assertTrue(said[0].startswith('  what MechWarriorVR made of this cockpit is not readable ('), said)

    def test_a_cockpit_outside_the_export_root(self):
        with tempfile.TemporaryDirectory() as d:
            root = export(d)
            blueprints = {'/../elsewhere/atlas_cockpit_skm': 'x'}
            self.assertIsNone(ca.rebuilt(root, os.path.join(d, 'elsewhere', 'Atlas_Cockpit_SKM'), blueprints))

    def test_an_ini_without_the_monitors_gets_them(self):
        # (the setup puts the package's .ini there before the cockpits are converted: many name no monitor)
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, 'out')
            os.makedirs(out)
            was = '[cockpit]\nscale=0.950\nscreens=0\n; screen_<n> = ...\nglass_radar=1 2 3 4\n'
            put(os.path.join(out, 'atlas.ini'), was)
            said = run(export(d), out)
            self.assertEqual(said[0], 'atlas             3 monitors,    0 MB, as MechWarriorVR rebuilt it '
                                      '(other monitors than its .ini named: that one is atlas.ini.old, its other values taken over)')
            new = get(os.path.join(out, 'atlas.ini'), 'r')
            self.assertIn('; radar\nscreen_1=' + cc.HUD_PARTS['radar'], new)
            self.assertIn(';   2: 0.18 m to the right, 0.47 m ahead, 207 cm2', new)
            self.assertIn('\nscreens=1\n', new)
            self.assertIn('\nscale=0.950\n', new)
            self.assertTrue(new.endswith('\nglass_radar=1 2 3 4\n'))
            self.assertEqual(get(os.path.join(out, 'atlas.ini.old'), 'r'), was)
            self.assertFalse(os.path.exists(os.path.join(out, 'atlas.ini.new')))

    def test_an_ini_that_names_other_monitors_gets_the_cockpits(self):
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, 'out')
            os.makedirs(out)
            was = '[cockpit]\nscreens=1\n;   0: 0.50 m to the right, 0.40 m ahead, 100 cm2\nscreen_0=0 0 1 1\n'
            put(os.path.join(out, 'atlas.ini'), was)
            run(export(d), out)
            new = get(os.path.join(out, 'atlas.ini'), 'r')
            self.assertNotIn('screen_0=', new)  # the old numbers are other monitors now
            self.assertIn('screen_1=' + cc.HUD_PARTS['radar'], new)
            self.assertEqual(get(os.path.join(out, 'atlas.ini.old'), 'r'), was)

    def test_the_games_own_cockpit_as_well(self):
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, 'out')
            os.makedirs(out)
            put(os.path.join(out, 'crab.ini'), '[cockpit]\neye_up_m=0.050\nscreens=0\n')
            said = run(export(d), out)
            self.assertEqual(said[1], 'crab              2 monitors,    0 MB '
                                      '(other monitors than its .ini named: that one is crab.ini.old, its other values taken over)')
            new = get(os.path.join(out, 'crab.ini'), 'r')
            self.assertIn('\neye_up_m=0.050\n', new)
            self.assertIn(';   1: ', new)
            self.assertFalse(os.path.exists(os.path.join(out, 'crab.ini.new')))

    def test_an_ini_of_the_cockpits_monitors_stays_as_it_is(self):
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, 'out')
            root = export(d)
            run(root, out)
            mine = {}
            for name in ('atlas', 'crab'):
                ini = os.path.join(out, name + '.ini')
                mine[name] = get(ini, 'r').replace('scale=1.000', 'scale=0.900') + 'screen_0=0 0 1 1\n'
                put(ini, mine[name])
                os.remove(os.path.join(out, name + '.mwc'))  # (as the setup finds it: the .ini there, no cockpit yet)
            said = run(root, out)
            self.assertEqual(said[:3], ['atlas             3 monitors,    0 MB, as MechWarriorVR rebuilt it',
                                        'crab              2 monitors,    0 MB', '2 converted, 0 failed'])
            for name in mine:
                self.assertEqual(get(os.path.join(out, name + '.ini'), 'r'), mine[name])
            self.assertEqual([f for f in os.listdir(out) if f.endswith(('.aside', '.new', '.old'))], [])

    def test_again_a_cockpit_the_mod_rebuilt_since_gets_its_monitors(self):
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, 'out')
            run(export(d, vr=False, own=False, blueprint=False), out)  # at first: as the game has them
            ini = os.path.join(out, 'atlas.ini')
            first = get(ini, 'r').replace('eye_up_m=0.000', 'eye_up_m=0.040') + 'glass_radar=1 2 3 4\n'
            put(ini, first)
            self.assertIn('\nscreens=0\n', first)
            root = export(os.path.join(d, 'second'))  # then MechWarriorVR is installed
            self.assertEqual(run(root, out)[0], '0 converted, 0 failed')  # (without --again: left alone)
            said = run(root, out, '--again')
            self.assertEqual(said[0], 'atlas             3 monitors,    0 MB, as MechWarriorVR rebuilt it '
                                      '(other monitors than its .ini named: that one is atlas.ini.old, its other values taken over)')
            self.assertEqual(said[1:3], ['crab              2 monitors,    0 MB', '2 converted, 0 failed'])
            self.assertEqual(len(cc.read_mwc(os.path.join(out, 'atlas.mwc'))), 5)
            new = get(ini, 'r')
            self.assertIn('; radar\nscreen_1=' + cc.HUD_PARTS['radar'], new)
            self.assertIn('\nscreens=1\n', new)  # the new monitors decide this
            self.assertIn('\neye_up_m=0.040\n', new)  # yours, in its place
            self.assertEqual(new.count('eye_up_m='), 1)
            self.assertTrue(new.endswith('\nglass_radar=1 2 3 4\n'))  # yours, which the new one did not have
            self.assertEqual(get(ini + '.old', 'r'), first)
            self.assertEqual([f for f in os.listdir(out) if f.endswith(('.aside', '.new'))], [])

    def test_again_an_ini_of_the_same_monitors_stays_yours(self):
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, 'out')
            root = export(d)
            run(root, out)
            for name in ('atlas', 'crab'):
                ini = os.path.join(out, name + '.ini')
                put(ini, get(ini, 'r').replace('scale=1.000', 'scale=0.900') + 'screen_0=0 0 1 1\n')
            mine = get(os.path.join(out, 'atlas.ini'), 'r')
            said = run(root, out, '--again')
            self.assertEqual(said[:3], ['atlas             3 monitors,    0 MB, as MechWarriorVR rebuilt it',
                                        'crab              2 monitors,    0 MB', '2 converted, 0 failed'])
            self.assertEqual(get(os.path.join(out, 'atlas.ini'), 'r'), mine)
            self.assertIn('scale=0.900', get(os.path.join(out, 'crab.ini'), 'r'))
            self.assertEqual([f for f in os.listdir(out) if f.endswith(('.aside', '.new', '.old'))], [])

    def test_again_a_cockpit_that_fails_keeps_what_was_there(self):
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, 'out')
            root = export(d, vr=False, own=False, blueprint=False)
            run(root, out)
            before = {f: get(os.path.join(out, f), 'rb') for f in ('atlas.mwc', 'atlas.ini')}
            os.remove(os.path.join(root, *MESH, 'Atlas_Cockpit_SKM.gltf'))
            said = run(root, out, '--again')
            self.assertTrue(said[0].startswith('atlas            FAILED: '), said)
            self.assertEqual(said[2], '1 converted, 1 failed')
            self.assertEqual({f: get(os.path.join(out, f), 'rb') for f in before}, before)
            self.assertEqual([f for f in os.listdir(out) if f.endswith('.aside')], [])

    def test_a_mods_own_cockpit_is_not_looked_up(self):
        with tempfile.TemporaryDirectory() as d:
            root = export(d)
            path = os.path.join(root, *MESH, 'Atlas_Cockpit_SKM')
            put(os.path.join(root, 'cockpits.txt'), 'Atlas\t%s\t%s\n' % (path, root))
            out = os.path.join(d, 'out')
            self.assertEqual(run(root, out)[0], 'atlas             2 monitors,    0 MB')


if __name__ == '__main__':
    unittest.main()
