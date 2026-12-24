# The monitors of a cockpit as the MechWarrior 5 mod "MechWarriorVR" places them, for cockpit_convert.py.
# That mod rebuilt the game's cockpits for the headset: blank framed plates where the painted instruments were,
# and on each plate a screen of its own - a component of the cockpit's blueprint that says where the screen
# stands, how it is turned, how large it is and what it shows (the map, the target, the weapons ...). This file
# reads those components out of the blueprints saved by tools/export_cockpits.ps1 (UE Viewer's -save: the cooked
# .uasset / .uexp of Unreal Engine 4.26) and makes a rectangle of each, which the converter writes as a monitor.
# Nothing of it is shipped: the blueprints are read from the player's own installation, as the cockpits are.
#   python tools/vr_screens.py <blueprint.uasset> <folder of the saved packages>     lists a cockpit's screens
import math
import os
import struct
import sys

import numpy as np

MAGIC = 0x9E2A83C1
EXPORT_SIZE = 104  # bytes of an export's entry in a 4.26 package
DEPTH_MAX = 8  # a default is looked for this many classes up
CM = 0.01
LIFT = 0.003  # metres a monitor stands before its place, towards its front: clear of the plate behind it
SIZE_MIN, SIZE_MAX = 0.03, 1.0  # metres: a screen outside these is none a pilot could read
MANAGER = 'VR_ScreenManager'  # what the screens hang on; it sits on the cockpit's mesh, unmoved
# a screen's class (lower case, without 'vr_') begins with ... -> the part of the game's HUD it shows here
# ('weaponsowner': the weapons and the own mech's damage on one screen - the weapons here, the damage on the glass)
PARTS = (
    ('lancecomms', 'lance'),
    ('map', 'radar'),
    ('target', 'target'),
    ('weapons', 'weapons'),
    ('owner', 'damage'),
)
# what an engine's own widget component has where neither the cockpit nor the mod's classes say otherwise
ENGINE = {
    'DrawSize': (500, 500),
    'RelativeLocation': (0.0, 0.0, 0.0),
    'RelativeRotation': (0.0, 0.0, 0.0),
    'RelativeScale3D': (1.0, 1.0, 1.0),
}


class Reader:
    """bytes read in order; a read beyond the end is a ValueError, as is a text of a senseless length"""

    def __init__(self, data, pos=0):
        self.data, self.pos = data, pos

    def take(self, fmt):
        size = struct.calcsize(fmt)
        if self.pos < 0 or self.pos + size > len(self.data):
            raise ValueError('the package ends early')
        values = struct.unpack_from(fmt, self.data, self.pos)
        self.pos += size
        return values

    def skip(self, count):
        if count < 0 or self.pos + count > len(self.data):
            raise ValueError('the package ends early')
        self.pos += count

    def text(self):
        (n,) = self.take('<i')
        wide = n != abs(n)  # a negative length: UTF-16, that many characters
        size = abs(n) * (1 + wide)
        if size > len(self.data) - self.pos:
            raise ValueError('the package ends early')
        raw = self.data[self.pos : self.pos + size]
        self.pos += size
        return raw.decode('utf-16-le' if wide else 'latin-1').rstrip('\0')


class Package:
    """a cooked package: its names, what it takes from other packages (imports) and what it holds (exports)"""

    def __init__(self, header, body):
        r = Reader(header)
        magic, _legacy, _ue3, _ue4, _licensee, versions = r.take('<Iiiiii')
        if magic != MAGIC:
            raise ValueError('not a package of Unreal Engine 4')
        r.skip(20 * versions)
        (self.header_size,) = r.take('<i')
        r.text()
        r.take('<I')
        name_count, name_offset, _texts, _texts_offset = r.take('<iiii')
        export_count, export_offset, import_count, import_offset = r.take('<iiii')
        # (a count or a place that is none: the reading ends at the file's end, with a ValueError)
        self.body = body
        r.pos = name_offset
        self.names: list[str] = []
        for _ in range(name_count):
            self.names.append(r.text())
            r.skip(4)
        r.pos = import_offset
        self.imports: list[tuple[str, str, int]] = []  # (class, name, outer)
        for _ in range(import_count):
            r.skip(8)
            kind = self.name(r)
            (outer,) = r.take('<i')
            self.imports.append((kind, self.name(r), outer))
        r.pos = export_offset
        self.exports: list[dict] = []  # {kind, outer, template, name, size, offset}
        for _ in range(export_count):
            kind, _super, template, outer = r.take('<iiii')
            name = self.name(r)
            r.take('<I')
            size, offset = r.take('<qq')
            r.skip(EXPORT_SIZE - 44)
            self.exports.append(
                {'kind': kind, 'outer': outer, 'template': template, 'name': name, 'size': size, 'offset': offset}
            )

    def name(self, r):
        index, number = r.take('<ii')
        if not 0 <= index < len(self.names):
            raise ValueError('a name the package has not')
        return self.names[index] + ('_%d' % (number - 1) if number else '')

    def object_name(self, ref):
        """the name of what ref points at (an import below 0, an export above); '' for none or a senseless one"""
        if ref < 0 and -ref <= len(self.imports):
            return self.imports[-ref - 1][1]
        if 0 < ref <= len(self.exports):
            return self.exports[ref - 1]['name']
        return ''

    def home(self, ref):
        """the package an import comes from ('/Game/...'); '' for anything else"""
        for _ in range(DEPTH_MAX):
            if not (ref < 0 and -ref <= len(self.imports)):
                return ''
            kind, name, outer = self.imports[-ref - 1]
            if outer == 0:
                return name if kind == 'Package' else ''
            ref = outer
        return ''

    def props(self, export):
        """the export's own values: {name: value}. Vectors, rotators and points as tuples, a reference as its
        number, a name as text; values of other kinds are left out"""
        start = export['offset'] - self.header_size
        if start < 0 or start + export['size'] > len(self.body):
            raise ValueError('an export outside the package')
        r = Reader(self.body[start : start + export['size']])
        found: dict = {}
        while True:
            name = self.name(r)
            if name == 'None':
                return found
            kind = self.name(r)
            size, _index = r.take('<ii')
            struct_name = ''
            if kind == 'StructProperty':
                struct_name = self.name(r)
                r.skip(16)
            elif kind == 'BoolProperty':
                r.skip(1)
            elif kind in ('ByteProperty', 'EnumProperty', 'ArrayProperty', 'SetProperty'):
                r.skip(8)
            elif kind == 'MapProperty':
                r.skip(16)
            (guid,) = r.take('<B')
            r.skip(16 if guid else 0)
            value = Reader(r.data, r.pos)
            r.skip(size)
            if struct_name in ('Vector', 'Rotator') and size == 12:
                found[name] = value.take('<fff')
            elif struct_name == 'IntPoint' and size == 8:
                found[name] = value.take('<ii')
            elif kind == 'ObjectProperty' and size == 4:
                found[name] = value.take('<i')[0]
            elif kind == 'NameProperty' and size == 8:
                found[name] = self.name(value)


def read_package(path):
    """the package at path (.uasset, its .uexp beside it); ValueError for a file that is none"""
    with open(path, 'rb') as f:
        header = f.read()
    with open(os.path.splitext(path)[0] + '.uexp', 'rb') as f:
        body = f.read()
    try:
        return Package(header, body)
    except UnicodeDecodeError as e:  # (a text that is none; what ends early says so itself)
        raise ValueError('not a package of Unreal Engine 4: %s' % e) from e


def package_file(saved, home):
    """the file of the package home ('/Game/A/B') under the folder saved; None for a name that would leave it"""
    parts = [p for p in home.split('/') if p]
    if not parts or any(p in ('.', '..') or any(c in p for c in '\\:*?"<>|') for p in parts):
        return None
    return os.path.join(saved, *parts) + '.uasset'


def class_values(package, export, saved, depth=0):
    """the values an object takes from its class and that class's parents - the mod's, whose packages lie under
    saved; the engine's own classes are not there, and the search ends"""
    home = package.home(export['template'])
    path = package_file(saved, home) if home else None
    if depth >= DEPTH_MAX or not path or not os.path.exists(path):
        return {}
    parent = read_package(path)
    name = package.object_name(export['template'])
    for e in parent.exports:
        if e['name'] == name:
            return {**class_values(parent, e, saved, depth + 1), **parent.props(e)}
    return {}


def part_of(kind):
    """the part of the HUD a screen of the class kind shows; None for one that shows nothing of it"""
    k = kind.lower().removeprefix('vr_')
    for begins, part in PARTS:
        if k.startswith(begins):
            return part
    return None


def axes(pitch, yaw, roll):
    """the engine's rotation (degrees) as the three axes it turns x, y and z into"""
    p, y, r = math.radians(pitch), math.radians(yaw), math.radians(roll)
    cp, sp, cy, sy, cr, sr = math.cos(p), math.sin(p), math.cos(y), math.sin(y), math.cos(r), math.sin(r)
    return (
        np.array([cp * cy, cp * sy, sp]),
        np.array([sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp]),
        np.array([-(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp]),
    )


def to_view(v):
    """the engine's axes in the cockpit's mesh (x right, y back, z up for the pilot) -> the mod's (x right, y up,
    z forward)"""
    return np.array([v[0], v[2], -v[1]])


def rectangle(values):
    """a screen's values -> (centre, right, up, front, width, height): metres in the mod's space; right and up as
    the pilot before it sees them. A widget lies in its component's y-z plane and is read from the +x side, so its
    picture's right is the component's -y"""
    front, side, top = axes(*values['RelativeRotation'])
    scale = values['RelativeScale3D']
    width = values['DrawSize'][0] * abs(scale[1]) * CM
    height = values['DrawSize'][1] * abs(scale[2]) * CM
    front = to_view(front)
    centre = to_view(values['RelativeLocation']) * CM + front * LIFT
    return centre, -to_view(side), to_view(top), front, width, height


def screens(blueprint, saved, log=print):
    """the screens of the cockpit's blueprint, in the order of the file: [(part or None, centre, right, up, front,
    width, height)] (see rectangle). saved: the folder the mod's packages were saved into, for the classes'
    defaults. A screen that hangs on something else than the cockpit's mesh, or of a senseless place or size, is
    left out and told"""
    package = read_package(blueprint)
    hangs_on = {}  # export number of a component -> what its node hangs it on
    for e in package.exports:
        if package.object_name(e['kind']) == 'SCS_Node':
            node = package.props(e)
            hangs_on[node.get('ComponentTemplate')] = node.get('ParentComponentOrVariableName')
    found = []
    for number, e in enumerate(package.exports, 1):
        kind = package.object_name(e['kind'])
        if 'Screen' not in kind or not kind.endswith('Component_C'):
            continue
        if hangs_on.get(number) != MANAGER:
            log('  %s: not on the cockpit itself, left out' % e['name'])
            continue
        values = {**ENGINE, **class_values(package, e, saved), **package.props(e)}
        r = rectangle(values)
        numbers = [*r[0], r[4], r[5]]
        if not all(math.isfinite(v) for v in numbers):
            log('  %s: no place in a cockpit, left out' % e['name'])
            continue
        if not (SIZE_MIN <= r[4] <= SIZE_MAX and SIZE_MIN <= r[5] <= SIZE_MAX):
            log('  %s: %.0f x %.0f cm is no monitor, left out' % (e['name'], 100 * r[4], 100 * r[5]))
            continue
        found.append((part_of(kind), *r))
    return found


def monitors(found):
    """screens (see there) -> (the monitors as cockpit_convert.py writes them, left to right: [(positions, normals,
    uv, indices, width / height, (width, height))]; {part: monitor} for the parts shown, the first screen of a part
    keeping it)"""
    made: list = []
    roles: dict[str, int] = {}
    for part, centre, right, up, front, width, height in sorted(found, key=lambda s: s[1][0]):
        a, b = right * (width / 2), up * (height / 2)
        positions = np.array([centre - a + b, centre + a + b, centre + a - b, centre - a - b], np.float32)
        normals = np.tile(front.astype(np.float32), (4, 1))
        uv = np.array([[0, 0], [1, 0], [1, 1], [0, 1]], np.float32)
        indices = np.array([0, 1, 2, 0, 2, 3], np.uint32)
        if part is not None and part not in roles:
            roles[part] = len(made)
        made.append((positions, normals, uv, indices, width / height, (float(width), float(height))))
    return made, roles


def mesh_of(package):
    """the package of the cockpit's mesh the blueprint names, as the game knows it ('/Game/...'); '' without one.
    A mod's replacement for a file of the game is named '/ModOverride/<mod>/...' in the mod's own packages"""
    for e in package.exports:
        if e['name'] == 'CockpitSkeleton' and 'SkeletalMesh' in (values := package.props(e)):
            home = package.home(values['SkeletalMesh'])
            parts = home.split('/')
            if len(parts) > 3 and parts[1] == 'ModOverride':
                home = '/Game/' + '/'.join(parts[3:])
            return home
    return ''


def index(saved, log=print):
    """the cockpit blueprints under saved: {the mesh's package, lower case ('/game/...'): the blueprint's file}. Of
    several blueprints with one mesh (a variant of a mech in the same cockpit) the one named as the mesh counts"""
    found: dict[str, str] = {}
    for folder, folders, files in os.walk(saved):
        folders.sort()  # (the same order on every machine)
        for f in sorted(files):
            if not f.lower().endswith('_cockpit.uasset'):
                continue
            path = os.path.join(folder, f)
            try:
                mesh = mesh_of(read_package(path)).lower()
            except (OSError, ValueError) as e:
                log('  %s: not readable (%s)' % (f, e))
                continue
            own = mesh.endswith('/' + f.lower()[: -len('.uasset')] + '_skm')
            if mesh and (own or mesh not in found):
                found[mesh] = path
    return found


def main(argv, log=print):
    if len(argv) < 3:
        sys.exit('python vr_screens.py <blueprint.uasset> <folder of the saved packages>')
    for part, centre, _right, _up, front, width, height in screens(argv[1], argv[2], log):
        x, y, z = (float(v) for v in centre)
        log(
            '%-8s %5.1f x %5.1f cm, %+.2f m right %+.2f up %+.2f ahead, turned to the eye %.2f'
            % (part or 'dark', 100 * width, 100 * height, x, y, z, float(front @ -centre / np.linalg.norm(centre)))
        )


if __name__ == '__main__':
    main(sys.argv)
