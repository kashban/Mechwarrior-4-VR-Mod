# Tests of tools/vr_screens.py on made-up packages (tests/packages.py; nothing of MechWarrior 5 or a mod needed).
#   python -m unittest discover -s tests
# MW4VR_VR_SCREENS names another file to test in its place (tests/mutate.py: a copy with one planted error).
import importlib.util, math, os, struct, sys, tempfile, unittest
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import packages as pk

SRC = os.environ.get('MW4VR_VR_SCREENS') or os.path.join(HERE, '..', 'tools', 'vr_screens.py')
spec = importlib.util.spec_from_file_location('vr_screens', SRC)
vr = importlib.util.module_from_spec(spec)
spec.loader.exec_module(vr)

S20, C20 = math.sin(math.radians(20)), math.cos(math.radians(20))
# a screen as the mod places one on a console: 47 cm ahead, 30 cm below the eye, leaning back by 20 degrees
CONSOLE = {'RelativeLocation': (18.0, -47.0, -30.0), 'RelativeRotation': (20.0, 90.0, 0.0), 'RelativeScale3D': (0.024, 0.024, 0.024)}


def said_into(lines):
    return lambda *a: lines.append(' '.join(str(x) for x in a))


class Reading(unittest.TestCase):
    def test_numbers_in_order(self):
        r = vr.Reader(struct.pack('<ihf', 7, 3, 1.5))
        self.assertEqual(r.take('<ih'), (7, 3))
        self.assertEqual(r.take('<f'), (1.5,))
        self.assertEqual(r.pos, 10)

    def test_a_read_beyond_the_end(self):
        r = vr.Reader(b'\1\2\3\4')
        self.assertEqual(r.take('<i'), (0x04030201,))  # up to the last byte: fine
        with self.assertRaises(ValueError):
            r.take('<B')
        with self.assertRaises(ValueError):
            vr.Reader(b'\1\2\3\4', -1).take('<B')

    def test_skip(self):
        r = vr.Reader(b'abcdef')
        r.skip(6)
        self.assertEqual(r.pos, 6)
        r.skip(0)
        with self.assertRaises(ValueError):
            r.skip(1)
        with self.assertRaises(ValueError):
            vr.Reader(b'abcdef').skip(-1)

    def test_text(self):
        r = vr.Reader(pk.text('Atlas') + pk.text('Jäger', wide=True) + struct.pack('<i', 0) + b'x')
        self.assertEqual(r.text(), 'Atlas')
        self.assertEqual(r.text(), 'Jäger')
        self.assertEqual(r.text(), '')
        self.assertEqual(r.take('<c'), (b'x',))

    def test_text_longer_than_the_file(self):
        with self.assertRaises(ValueError):
            vr.Reader(struct.pack('<i', 5) + b'abcd').text()
        with self.assertRaises(ValueError):
            vr.Reader(struct.pack('<i', -3) + b'abcde').text()
        self.assertEqual(vr.Reader(struct.pack('<i', 4) + b'abc\0').text(), 'abc')  # up to the last byte: fine
        self.assertEqual(vr.Reader(struct.pack('<i', -2) + b'a\0\0\0').text(), 'a')


class Packages(unittest.TestCase):
    def pack(self):
        p = pk.Pack()
        home = p.package('/Game/A/B')
        cls = p.imp('Class', 'Thing', home)
        inner = p.imp('Thing', 'Default__Thing', cls)
        first = p.exp(cls, 'First', p.struct3('Where', 'Vector', (1, 2, 3)) + p.others() + p.point('Size', (4, 5)), inner)
        p.exp(first, 'Second', p.obj('Ref', -2) + p.name('Called', 'First') + p.struct3('Turn', 'Rotator', (6, 7, 8)), 0, first)
        return p

    def test_names_imports_exports(self):
        package = vr.Package(*self.pack().data())
        self.assertEqual(package.imports[:3], [('Package', '/Game/A/B', 0), ('Class', 'Thing', -1), ('Thing', 'Default__Thing', -2)])
        self.assertEqual([e['name'] for e in package.exports], ['First', 'Second'])
        self.assertEqual((package.exports[0]['kind'], package.exports[0]['template'], package.exports[0]['outer']), (-2, -3, 0))
        self.assertEqual((package.exports[1]['kind'], package.exports[1]['outer']), (1, 1))

    def test_custom_versions_are_passed_over(self):
        package = vr.Package(*self.pack().data(versions=2))
        self.assertEqual([e['name'] for e in package.exports], ['First', 'Second'])

    def test_values(self):
        package = vr.Package(*self.pack().data())
        self.assertEqual(package.props(package.exports[0]), {'Where': (1.0, 2.0, 3.0), 'Size': (4, 5)})
        self.assertEqual(package.props(package.exports[1]), {'Ref': -2, 'Called': 'First', 'Turn': (6.0, 7.0, 8.0)})

    def test_values_of_another_size_are_left_out(self):
        p = pk.Pack()
        odd = (p._tag('Where', 'StructProperty', 8, p.n('Vector') + b'\0' * 16) + b'\0' * 8
               + p._tag('Size', 'StructProperty', 12, p.n('IntPoint') + b'\0' * 16) + b'\0' * 12
               + p._tag('Ref', 'ObjectProperty', 8) + b'\0' * 8 + p._tag('Called', 'NameProperty', 4) + b'\0' * 4
               + p.point('Kept', (1, 2)))
        p.exp(0, 'Odd', odd)
        package = vr.Package(*p.data())
        self.assertEqual(package.props(package.exports[0]), {'Kept': (1, 2)})

    def test_a_numbered_name(self):
        p = pk.Pack()
        p.exp(0, 'Node')
        package = vr.Package(*p.data())
        at = p.names.index('Node')
        self.assertEqual(package.name(vr.Reader(struct.pack('<ii', at, 3))), 'Node_2')  # the number is one more
        self.assertEqual(package.name(vr.Reader(struct.pack('<ii', at, 1))), 'Node_0')
        self.assertEqual(package.name(vr.Reader(struct.pack('<ii', at, 0))), 'Node')

    def test_object_names(self):
        package = vr.Package(*self.pack().data())
        self.assertEqual([package.object_name(r) for r in (-3, -1, 1, 2)], ['Default__Thing', '/Game/A/B', 'First', 'Second'])
        self.assertEqual([package.object_name(r) for r in (0, 3, -4, 99, -99)], [''] * 5)

    def test_home(self):
        package = vr.Package(*self.pack().data())
        self.assertEqual([package.home(r) for r in (-3, -2, -1)], ['/Game/A/B'] * 3)
        self.assertEqual([package.home(r) for r in (0, 1, -4, -99)], [''] * 4)

    def test_home_of_what_is_in_no_package(self):
        p = pk.Pack()
        p.imp('Class', 'Loose')
        self.assertEqual(vr.Package(*p.data()).home(-1), '')

    def test_home_through_a_ring_ends(self):
        p = pk.Pack()
        p.imp('Class', 'A', -2)
        p.imp('Class', 'B', -1)
        self.assertEqual(vr.Package(*p.data()).home(-1), '')

    def test_home_as_deep_as_it_goes(self):
        p = pk.Pack()
        ref = p.package('/Game/Deep')
        for i in range(vr.DEPTH_MAX - 1):
            ref = p.imp('Class', 'L%d' % i, ref)
        package = vr.Package(*p.data())
        self.assertEqual(package.home(ref), '/Game/Deep')
        self.assertEqual(vr.DEPTH_MAX, 8)
        p.imp('Class', 'TooDeep', ref)
        self.assertEqual(vr.Package(*p.data()).home(ref - 1), '')

    def test_other_files(self):
        header, body = self.pack().data()
        with self.assertRaisesRegex(ValueError, '^not a package of Unreal Engine 4$'):
            vr.Package(*self.pack().data(magic=0x9E2A83C2))
        with self.assertRaises(ValueError):
            vr.Package(*self.pack().data(versions=-1))
        self.assertEqual(struct.unpack_from('<i', header, 41), (len(self.pack().names),))
        with self.assertRaises(ValueError):  # more names than the file holds
            vr.Package(header[:41] + struct.pack('<i', 1 << 30) + header[45:], body)
        with self.assertRaises(ValueError):
            vr.Package(header[:60], body)

    def test_a_name_the_package_has_not(self):
        p = self.pack()
        header, body = p.data()
        package = vr.Package(header, body)
        for index in (len(p.names), -1):
            with self.assertRaises(ValueError):
                package.name(vr.Reader(struct.pack('<ii', index, 0)))
        self.assertEqual(package.name(vr.Reader(struct.pack('<ii', len(p.names) - 1, 0))), p.names[-1])
        self.assertEqual(package.name(vr.Reader(struct.pack('<ii', 0, 0))), p.names[0])

    def test_an_export_outside_the_package(self):
        package = vr.Package(*self.pack().data())
        e = dict(package.exports[1])
        self.assertEqual(len(package.props(e)), 3)  # the last export ends where the file ends: fine
        for change in ({'size': e['size'] + 1}, {'offset': package.header_size - 1}, {'offset': e['offset'] + 1}):
            with self.assertRaisesRegex(ValueError, '^an export outside the package$', msg=change):
                package.props({**e, **change})
        with self.assertRaises(ValueError):
            package.props({**e, 'size': -1})
        first = package.exports[0]
        self.assertEqual(first['offset'], package.header_size)  # the first begins where the header ends: fine
        self.assertEqual(len(package.props(first)), 2)

    def test_files(self):
        with tempfile.TemporaryDirectory() as d:
            path = self.pack().write(os.path.join(d, 'sub', 'B.uasset'))
            self.assertEqual([e['name'] for e in vr.read_package(path).exports], ['First', 'Second'])
            with open(path, 'wb') as f:
                f.write(b'\xc1\x83\x2a\x9e' + b'\0' * 10)  # the right first bytes, then nothing a package has
            with self.assertRaises(ValueError):
                vr.read_package(path)
            with self.assertRaises(OSError):
                vr.read_package(os.path.join(d, 'none.uasset'))

    def test_a_text_that_is_none(self):
        p = pk.Pack()
        p.exp(0, 'Name')
        header, body = p.data()
        at = header.index(b'Name\0') - 4
        # a name of UTF-16 halves that make no character: no text, so no package
        broken = header[:at] + struct.pack('<i', -2) + b'\x00\xd8\x00\xd8' + header[at + 9:]
        with tempfile.TemporaryDirectory() as d:
            with open(os.path.join(d, 'a.uasset'), 'wb') as f:
                f.write(broken)
            with open(os.path.join(d, 'a.uexp'), 'wb') as f:
                f.write(body)
            with self.assertRaisesRegex(ValueError, '^not a package of Unreal Engine 4: '):
                vr.read_package(os.path.join(d, 'a.uasset'))


class Files(unittest.TestCase):
    def test_package_file(self):
        self.assertEqual(vr.package_file('s', '/Game/A/B'), os.path.join('s', 'Game', 'A', 'B') + '.uasset')
        self.assertEqual(vr.package_file('s', 'Game//B/'), os.path.join('s', 'Game', 'B') + '.uasset')

    def test_names_that_would_leave_the_folder(self):
        for home in ('', '/', '/Game/../B', '/Game/./B', '/Game/C:/B', 'A\\B', '/Game/A*', '/Game/A?', '/G"', '/<', '/>', '/a|b'):
            self.assertIsNone(vr.package_file('s', home), home)


class Defaults(unittest.TestCase):
    def test_class_then_its_parent(self):
        with tempfile.TemporaryDirectory() as d:
            pk.screen_class(d, 'VR_ScreenComponent', {'DrawSize': (600, 600), 'RelativeScale3D': (0.0255,) * 3}, parent=None)
            pk.screen_class(d, 'VR_MapScreenComponent', {'DrawSize': (384, 384)})
            path = pk.cockpit(os.path.join(d, 'Atlas_Cockpit.uasset'), [('VR_MapScreenComponent', {}, 'VR_ScreenManager')])
            package = vr.read_package(path)
            got = vr.class_values(package, package.exports[2], d)
            self.assertEqual(got['DrawSize'], (384, 384))
            np.testing.assert_allclose(got['RelativeScale3D'], (0.0255,) * 3)
            self.assertEqual(vr.class_values(package, package.exports[2], d, vr.DEPTH_MAX), {})
            self.assertEqual(set(vr.class_values(package, package.exports[2], d, vr.DEPTH_MAX - 1)), {'DrawSize'})

    def test_as_many_classes_up_as_the_limit(self):
        with tempfile.TemporaryDirectory() as d:
            for k in range(vr.DEPTH_MAX + 1):  # each class with a value of its own; the last has the engine's class above it
                pk.screen_class(d, 'C%d' % k, {'K%d' % k: (k, 0, 0)}, parent='C%d' % (k + 1) if k < vr.DEPTH_MAX else None)
            path = pk.cockpit(os.path.join(d, 'Atlas_Cockpit.uasset'), [('C0', {}, 'VR_ScreenManager')])
            package = vr.read_package(path)
            self.assertEqual(sorted(vr.class_values(package, package.exports[2], d)), ['K%d' % k for k in range(vr.DEPTH_MAX)])

    def test_without_the_class_files(self):
        with tempfile.TemporaryDirectory() as d:
            path = pk.cockpit(os.path.join(d, 'Atlas_Cockpit.uasset'), [('VR_MapScreenComponent', {}, 'VR_ScreenManager')])
            package = vr.read_package(path)
            self.assertEqual(vr.class_values(package, package.exports[2], d), {})
            self.assertEqual(vr.class_values(package, package.exports[0], d), {})  # an object without a class of its own

    def test_a_class_file_without_the_object(self):
        with tempfile.TemporaryDirectory() as d:
            pk.screen_class(d, 'VR_OtherComponent', {'DrawSize': (1, 1)})
            os.replace(os.path.join(d, 'Game', 'MechWarriorVR', 'Screens', 'VR_OtherComponent.uasset'),
                       os.path.join(d, 'Game', 'MechWarriorVR', 'Screens', 'VR_MapScreenComponent.uasset'))
            os.replace(os.path.join(d, 'Game', 'MechWarriorVR', 'Screens', 'VR_OtherComponent.uexp'),
                       os.path.join(d, 'Game', 'MechWarriorVR', 'Screens', 'VR_MapScreenComponent.uexp'))
            path = pk.cockpit(os.path.join(d, 'Atlas_Cockpit.uasset'), [('VR_MapScreenComponent', {}, 'VR_ScreenManager')])
            package = vr.read_package(path)
            self.assertEqual(vr.class_values(package, package.exports[2], d), {})


class Geometry(unittest.TestCase):
    def test_parts(self):
        names = {'VR_LanceCommsScreenComponent_C': 'lance', 'VR_MapScreenComponent_C': 'radar', 'VR_TargetScreenComponent_C': 'target',
                 'VR_TargetScreenLoadoutBelowComponent_C': 'target', 'VR_TargetScreenLoadoutSidesComponent_C': 'target',
                 'VR_WeaponsScreenComponent_C': 'weapons', 'VR_WeaponsOwnerScreenComponent_C': 'weapons',
                 'VR_OwnerScreenComponent_C': 'damage', 'vr_ownerscreencomponent_c': 'damage', 'OwnerScreenComponent_C': 'damage',
                 'VR_ObjectivesScreenComponent_C': None, 'VR_ScreenComponent_C': None, 'VR_MyMapScreenComponent_C': None}
        for kind, part in names.items():
            self.assertEqual(vr.part_of(kind), part, kind)

    def test_axes(self):
        for turn, want in (((0, 0, 0), ((1, 0, 0), (0, 1, 0), (0, 0, 1))),
                           ((0, 90, 0), ((0, 1, 0), (-1, 0, 0), (0, 0, 1))),  # yaw: x turns to y
                           ((90, 0, 0), ((0, 0, 1), (0, 1, 0), (-1, 0, 0))),  # pitch: x turns up
                           ((0, 0, 90), ((1, 0, 0), (0, 0, -1), (0, 1, 0))),  # roll: z turns to y
                           ((20, 90, 0), ((0, C20, S20), (-1, 0, 0), (0, -S20, C20))),
                           ((30, 40, 50), ((0.663414, 0.556670, 0.5), (-0.119764, 0.738606, -0.663414), (-0.738606, 0.380236, 0.556670)))):
            np.testing.assert_allclose(vr.axes(*turn), want, atol=1e-6, err_msg=str(turn))

    def test_to_view(self):
        np.testing.assert_array_equal(vr.to_view((1, 2, 3)), (1, 3, -2))

    def test_rectangle(self):
        centre, right, up, front, width, height = vr.rectangle({**CONSOLE, 'DrawSize': (600, 300)})
        np.testing.assert_allclose(front, (0, S20, -C20), atol=1e-6)  # towards the pilot, and up
        np.testing.assert_allclose(right, (1, 0, 0), atol=1e-6)
        np.testing.assert_allclose(up, (0, C20, S20), atol=1e-6)
        np.testing.assert_allclose(centre, np.array([0.18, -0.30, 0.47]) + vr.LIFT * front, atol=1e-6)
        self.assertAlmostEqual(width, 0.144)
        self.assertAlmostEqual(height, 0.072)
        self.assertEqual(vr.LIFT, 0.003)

    def test_rectangle_with_a_scale_of_its_own_each_way(self):
        _, _, _, _, width, height = vr.rectangle({**CONSOLE, 'DrawSize': (100, 100), 'RelativeScale3D': (9.0, -0.02, 0.05)})
        self.assertAlmostEqual(width, 0.02)
        self.assertAlmostEqual(height, 0.05)


class Screens(unittest.TestCase):
    def blueprint(self, d, screens):
        pk.screen_class(d, 'VR_ScreenComponent', {'DrawSize': (600, 600), 'RelativeRotation': (0.0, 90.0, 0.0),
                                                   'RelativeScale3D': (0.0255,) * 3}, parent=None)
        for name in {s[0] for s in screens}:
            pk.screen_class(d, name, {'DrawSize': (384, 384)} if 'Map' in name else {})
        return pk.cockpit(os.path.join(d, 'Atlas_Cockpit.uasset'), screens)

    def test_a_cockpit(self):
        with tempfile.TemporaryDirectory() as d:
            path = self.blueprint(d, [('VR_MapScreenComponent', CONSOLE, 'VR_ScreenManager'),
                                      ('VR_ObjectivesScreenComponent', {'RelativeLocation': (-40.0, -45.0, -20.0), 'DrawSize': (500, 600)}, 'VR_ScreenManager'),
                                      ('VR_OwnerScreenComponent', {'RelativeLocation': (0.0, -30.0, -40.0)}, 'VR_ScreenManager')])
            said = []
            found = vr.screens(path, d, said_into(said))
            self.assertEqual([s[0] for s in found], ['radar', None, 'damage'])
            self.assertEqual(said, [])
            # the cockpit's own values before the class's, those before its parent's
            np.testing.assert_allclose([s[5] for s in found], [3.84 * 0.024, 5 * 0.0255, 6 * 0.0255])
            np.testing.assert_allclose([s[6] for s in found], [3.84 * 0.024, 6 * 0.0255, 6 * 0.0255])
            np.testing.assert_allclose(found[1][4], (0, 0, -1), atol=1e-6)  # the parent class's turn: upright, to the pilot
            np.testing.assert_allclose(found[1][1], (-0.40, -0.20, 0.45 - vr.LIFT), atol=1e-6)
            np.testing.assert_allclose(found[0][4], (0, S20, -C20), atol=1e-6)

    def test_without_the_class_files_the_engines_values(self):
        with tempfile.TemporaryDirectory() as d:
            path = pk.cockpit(os.path.join(d, 'A_Cockpit.uasset'), [('VR_MapScreenComponent', {'RelativeScale3D': (0.01,) * 3}, 'VR_ScreenManager')])
            (found,) = vr.screens(path, d, said_into([]))
            np.testing.assert_allclose(found[1], (vr.LIFT, 0, 0), atol=1e-7)
            np.testing.assert_allclose(found[4], (1, 0, 0), atol=1e-7)
            np.testing.assert_allclose(found[5:], (0.05, 0.05))  # 500 points, each a hundredth of a centimetre
            self.assertEqual(vr.ENGINE, {'DrawSize': (500, 500), 'RelativeLocation': (0.0, 0.0, 0.0), 'RelativeRotation': (0.0, 0.0, 0.0),
                                         'RelativeScale3D': (1.0, 1.0, 1.0)})

    def left_out(self, values, hangs_on='VR_ScreenManager', name='VR_MapScreenComponent'):
        with tempfile.TemporaryDirectory() as d:
            path = self.blueprint(d, [(name, {**CONSOLE, **values}, hangs_on), ('VR_OwnerScreenComponent', CONSOLE, 'VR_ScreenManager')])
            said = []
            found = vr.screens(path, d, said_into(said))
            self.assertEqual(found[-1][0], 'damage')
            return len(found) == 1, said

    def test_on_something_else_than_the_cockpit(self):
        self.assertEqual(self.left_out({}, 'VR_CameraRoot'), (True, ['  VR_MapScreenComponent_0_GEN_VARIABLE: not on the cockpit itself, left out']))
        self.assertEqual(self.left_out({}, None)[0], True)  # no node names it at all
        self.assertEqual(self.left_out({}), (False, []))

    def test_what_is_no_screen_class(self):
        with tempfile.TemporaryDirectory() as d:
            path = self.blueprint(d, [('VR_MapScreenWidget', CONSOLE, 'VR_ScreenManager'), ('VR_MapComponent', CONSOLE, 'VR_ScreenManager'),
                                      ('VR_ScreenManager', CONSOLE, 'VR_ScreenManager')])
            said = []
            self.assertEqual(vr.screens(path, d, said_into(said)), [])
            self.assertEqual(said, [])

    def test_sizes(self):
        cm = lambda w, h: {'DrawSize': (int(round(w * 100)), int(round(h * 100))), 'RelativeScale3D': (0.01,) * 3}
        self.assertEqual(self.left_out(cm(2.9, 10)), (True, ['  VR_MapScreenComponent_0_GEN_VARIABLE: 3 x 10 cm is no monitor, left out']))
        self.assertEqual(self.left_out(cm(10, 2.9))[0], True)
        self.assertEqual(self.left_out(cm(100.5, 10))[0], True)
        self.assertEqual(self.left_out(cm(10, 100.5))[0], True)
        self.assertEqual((vr.SIZE_MIN, vr.SIZE_MAX), (0.03, 1.0))
        # exactly the limits (3 and 100 points of a centimetre each): monitors still
        whole = {'RelativeScale3D': (1.0, 1.0, 1.0)}
        self.assertEqual(self.left_out({'DrawSize': (3, 100), **whole}), (False, []))
        self.assertEqual(self.left_out({'DrawSize': (100, 3), **whole}), (False, []))

    def test_places(self):
        far = ['  VR_MapScreenComponent_0_GEN_VARIABLE: no place in a cockpit, left out']
        nan, inf = float('nan'), float('inf')
        for values in ({'RelativeLocation': (nan, 0.0, 0.0)}, {'RelativeLocation': (0.0, inf, 0.0)}, {'RelativeLocation': (0.0, 0.0, nan)},
                       {'RelativeScale3D': (1.0, nan, 0.024)}, {'RelativeScale3D': (1.0, 0.024, inf)}, {'RelativeRotation': (nan, 0.0, 0.0)}):
            self.assertEqual(self.left_out(values), (True, far), values)


class Monitors(unittest.TestCase):
    def found(self):
        up, front = np.array([0, C20, S20]), np.array([0, S20, -C20])
        right = np.array([1.0, 0, 0])
        return [('weapons', np.array([0.2, -0.3, 0.5]), right, up, front, 0.16, 0.08),
                ('radar', np.array([0.0, -0.3, 0.5]), right, up, front, 0.15, 0.15),
                (None, np.array([-0.4, -0.3, 0.4]), right, up, front, 0.10, 0.20),
                ('weapons', np.array([-0.2, -0.3, 0.5]), right, up, front, 0.14, 0.14)]

    def test_left_to_right_with_their_parts(self):
        made, roles = vr.monitors(self.found())
        np.testing.assert_allclose([m[0][:, 0].mean() for m in made], [-0.4, -0.2, 0.0, 0.2], atol=1e-6)
        self.assertEqual(roles, {'weapons': 1, 'radar': 2})  # of two with one part the first (further left) keeps it

    def test_a_monitor(self):
        made, _ = vr.monitors(self.found())
        P, N, UV, I, aspect, size = made[3]
        # the corners: top left, top right, bottom right, bottom left - as the pilot sees them
        np.testing.assert_allclose(P, [[0.12, -0.3 + 0.04 * C20, 0.5 + 0.04 * S20], [0.28, -0.3 + 0.04 * C20, 0.5 + 0.04 * S20],
                                       [0.28, -0.3 - 0.04 * C20, 0.5 - 0.04 * S20], [0.12, -0.3 - 0.04 * C20, 0.5 - 0.04 * S20]], atol=1e-6)
        np.testing.assert_allclose(N, [[0, S20, -C20]] * 4, atol=1e-6)
        np.testing.assert_array_equal(UV, [[0, 0], [1, 0], [1, 1], [0, 1]])
        np.testing.assert_array_equal(I, [0, 1, 2, 0, 2, 3])
        self.assertEqual((P.dtype, N.dtype, UV.dtype, I.dtype), (np.float32, np.float32, np.float32, np.uint32))
        self.assertAlmostEqual(aspect, 2.0)
        self.assertEqual(size, (0.16, 0.08))
        self.assertEqual([type(v) for v in size], [float, float])

    def test_none(self):
        self.assertEqual(vr.monitors([]), ([], {}))


class Index(unittest.TestCase):
    def test_mesh_of(self):
        with tempfile.TemporaryDirectory() as d:
            for mesh, want in (('/ModOverride/MechWarriorVR_Cockpits/Objects/Mechs/Atlas/Model/Cockpit/Atlas_Cockpit_SKM',
                                '/Game/Objects/Mechs/Atlas/Model/Cockpit/Atlas_Cockpit_SKM'),
                               ('/ModOverride/Other/A_SKM', '/Game/A_SKM'), ('/Game/MechWarriorVR/Example/B_SKM', '/Game/MechWarriorVR/Example/B_SKM'),
                               ('/ModOverride/Short', '/ModOverride/Short'), ('/Mods/X/Y/C_SKM', '/Mods/X/Y/C_SKM'), (None, '')):
                path = pk.cockpit(os.path.join(d, 'A_Cockpit.uasset'), [], mesh)
                self.assertEqual(vr.mesh_of(vr.read_package(path)), want)

    def test_a_blueprint_without_the_cockpits_mesh_component(self):
        p = pk.Pack()
        p.exp(0, 'Other', p.obj('SkeletalMesh', p.imp('SkeletalMesh', 'A_SKM', p.package('/Game/A_SKM'))))
        self.assertEqual(vr.mesh_of(vr.Package(*p.data())), '')

    def test_index(self):
        with tempfile.TemporaryDirectory() as d:
            atlas = '/ModOverride/MechWarriorVR_Cockpits/Objects/Mechs/Atlas/Model/Cockpit/Atlas_Cockpit_SKM'
            crab = '/ModOverride/MechWarriorVR_Cockpits/Objects/Mechs/Crab/Model/Cockpit/Crab_Cockpit_SKM'
            # (AtlasII, in the Atlas's cockpit, comes first in the walk and second: the Atlas's own blueprint counts both times)
            first = pk.cockpit(os.path.join(d, 'A', 'AtlasII_Cockpit.uasset'), [], atlas)
            own = pk.cockpit(os.path.join(d, 'B', 'Atlas_Cockpit.uasset'), [], atlas)
            pk.cockpit(os.path.join(d, 'C', 'AtlasIII_Cockpit.uasset'), [], atlas)
            crab_a = pk.cockpit(os.path.join(d, 'D', 'KingCrab_Cockpit.uasset'), [], crab)
            pk.cockpit(os.path.join(d, 'E', 'OtherCrab_Cockpit.uasset'), [], crab)
            pk.cockpit(os.path.join(d, 'F', 'None_Cockpit.uasset'), [], None)
            pk.cockpit(os.path.join(d, 'G', 'Atlas_Pilot.uasset'), [], '/Game/Pilot_SKM')
            # a file that is none, named as the mesh of the blueprint read before it: not taken for that one's
            zeus = pk.cockpit(os.path.join(d, 'G', 'Y_Cockpit.uasset'), [], '/Game/Zeus_Cockpit_SKM')
            with open(os.path.join(d, 'G', 'Zeus_Cockpit.uasset'), 'wb') as f:
                f.write(b'no package')
            with open(os.path.join(d, 'G', 'Zeus_Cockpit.uexp'), 'wb') as f:
                f.write(b'')
            said = []
            got = vr.index(d, said_into(said))
            self.assertEqual(got, {'/game/objects/mechs/atlas/model/cockpit/atlas_cockpit_skm': own,
                                   '/game/objects/mechs/crab/model/cockpit/crab_cockpit_skm': crab_a, '/game/zeus_cockpit_skm': zeus})
            self.assertEqual(len(said), 1)
            self.assertTrue(said[0].startswith('  Zeus_Cockpit.uasset: not readable ('), said)
            self.assertNotEqual(first, own)

    def test_the_mesh_named_as_the_blueprint_to_its_end(self):
        with tempfile.TemporaryDirectory() as d:
            first = pk.cockpit(os.path.join(d, 'A', 'First_Cockpit.uasset'), [], '/Game/BigAtlas_Cockpit_SKM')
            pk.cockpit(os.path.join(d, 'B', 'Atlas_Cockpit.uasset'), [], '/Game/BigAtlas_Cockpit_SKM')  # only ends alike
            self.assertEqual(vr.index(d), {'/game/bigatlas_cockpit_skm': first})

    def test_folders_in_the_order_of_their_names(self):
        with tempfile.TemporaryDirectory() as d:
            for folder in ('b', 'c', 'a'):
                pk.cockpit(os.path.join(d, folder, 'X_Cockpit.uasset'), [], '/Game/M_SKM')
            self.assertEqual(vr.index(d), {'/game/m_skm': os.path.join(d, 'a', 'X_Cockpit.uasset')})

    def test_index_takes_upper_case_endings(self):
        with tempfile.TemporaryDirectory() as d:
            path = pk.cockpit(os.path.join(d, 'Atlas_Cockpit.uasset'), [], '/Game/Atlas_Cockpit_SKM')
            os.replace(path, os.path.join(d, 'ATLAS_COCKPIT.UASSET'))
            self.assertEqual(list(vr.index(d)), ['/game/atlas_cockpit_skm'])


class CommandLine(unittest.TestCase):
    def test_lists_the_screens(self):
        with tempfile.TemporaryDirectory() as d:
            path = pk.cockpit(os.path.join(d, 'A_Cockpit.uasset'), [
                ('VR_MapScreenComponent', {**CONSOLE, 'DrawSize': (600, 300)}, 'VR_ScreenManager'),
                ('VR_ObjectivesScreenComponent', {**CONSOLE, 'DrawSize': (600, 600)}, 'VR_ScreenManager')])
            said = []
            vr.main(['vr_screens.py', path, d], said_into(said))
            self.assertEqual(said, ['radar     14.4 x   7.2 cm, +0.18 m right -0.30 up +0.47 ahead, turned to the eye 0.93',
                                    'dark      14.4 x  14.4 cm, +0.18 m right -0.30 up +0.47 ahead, turned to the eye 0.93'])

    def test_usage(self):
        for argv in (['vr_screens.py'], ['vr_screens.py', 'a']):
            with self.assertRaises(SystemExit) as e:
                vr.main(argv)
            self.assertIn('vr_screens.py <blueprint.uasset>', str(e.exception))


if __name__ == '__main__':
    unittest.main()
