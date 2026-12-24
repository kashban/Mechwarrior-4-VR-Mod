# Made-up packages of Unreal Engine 4.26 (cooked: .uasset + .uexp) for the tests of tools/vr_screens.py - the
# few parts of the format that file reads, written from scratch (no file of MechWarrior 5 or of a mod is needed).
import os, struct


def text(s, wide=False):
    if wide:
        return struct.pack('<i', -(len(s) + 1)) + (s + '\0').encode('utf-16-le')
    return struct.pack('<i', len(s) + 1) + s.encode('latin-1') + b'\0'


class Pack:
    """a package under construction: names, imports and exports are added, write() puts the two files"""

    def __init__(self):
        self.names, self.imports, self.exports = [], [], []

    def n(self, name, number=0):
        """the 8 bytes of a name (added to the table at its first use)"""
        if name not in self.names:
            self.names.append(name)
        return struct.pack('<ii', self.names.index(name), number)

    def imp(self, kind, name, outer=0):
        """-> the import's reference (below 0)"""
        self.imports.append(self.n('/Script/CoreUObject') + self.n(kind) + struct.pack('<i', outer) + self.n(name))
        return -len(self.imports)

    def package(self, home):
        return self.imp('Package', home)

    def exp(self, kind, name, values=b'', template=0, outer=0):
        """-> the export's reference (above 0); values: its properties (see the functions below), without the end"""
        self.n(name)
        self.exports.append((kind, name, values + self.n('None'), template, outer))
        return len(self.exports)

    # properties
    def _tag(self, name, kind, size, extra=b''):
        return self.n(name) + self.n(kind) + struct.pack('<ii', size, 0) + extra + b'\0'

    def struct3(self, name, kind, v):
        return self._tag(name, 'StructProperty', 12, self.n(kind) + b'\0' * 16) + struct.pack('<fff', *v)

    def point(self, name, v):
        return self._tag(name, 'StructProperty', 8, self.n('IntPoint') + b'\0' * 16) + struct.pack('<ii', *v)

    def obj(self, name, ref):
        return self._tag(name, 'ObjectProperty', 4) + struct.pack('<i', ref)

    def name(self, name, value):
        return self._tag(name, 'NameProperty', 8) + self.n(value)

    def others(self):
        """properties of the kinds that are passed over, one of each (a wrong step over any of them loses what follows)"""
        guid = self.n('Other') + self.n('FloatProperty') + struct.pack('<ii', 4, 0) + b'\1' + b'\7' * 16 + struct.pack('<f', 2.5)
        return (self._tag('Flag', 'BoolProperty', 0, b'\1') + self._tag('Mode', 'EnumProperty', 8, self.n('EMode')) + self.n('EMode::A')
                + self._tag('Byte', 'ByteProperty', 1, self.n('None')) + b'\5'
                + self._tag('List', 'ArrayProperty', 8, self.n('IntProperty')) + struct.pack('<ii', 1, 7)
                + self._tag('Set', 'SetProperty', 8, self.n('IntProperty')) + struct.pack('<ii', 0, 0)
                + self._tag('Map', 'MapProperty', 8, self.n('NameProperty') + self.n('IntProperty')) + struct.pack('<ii', 0, 0)
                + self._tag('Guid', 'StructProperty', 16, self.n('Guid') + b'\0' * 16) + b'\3' * 16
                + self._tag('Text', 'StrProperty', 6) + text('a')
                + guid)

    def data(self, versions=0, magic=0x9E2A83C1):
        """-> (the .uasset's bytes, the .uexp's)"""
        body, entries = b'', []
        for kind, name, values, template, outer in self.exports:
            entries.append((kind, name, len(values), len(body), template, outer))
            body += values
        head = struct.pack('<Iiiiii', magic, -7, 864, 0, 0, versions) + b'\0' * (20 * versions)
        fixed = len(head) + 4 + len(text('None')) + 4 + 32
        names = b''.join(text(s, wide=not s.isascii()) + b'\0' * 4 for s in self.names)
        imports = b''.join(self.imports)
        size = fixed + len(names) + len(imports) + 104 * len(entries)
        exports = b''
        for kind, name, length, offset, template, outer in entries:
            exports += (struct.pack('<iiii', kind, 0, template, outer) + self.n(name) + struct.pack('<I', 0)
                        + struct.pack('<qq', length, size + offset) + b'\0' * 60)
        head += struct.pack('<i', size) + text('None') + struct.pack('<I', 0)
        head += struct.pack('<iiii', len(self.names), fixed, 0, 0)
        head += struct.pack('<iiii', len(entries), fixed + len(names) + len(imports), len(self.imports), fixed + len(names))
        return head + names + imports + exports, body

    def write(self, path):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        header, body = self.data()
        with open(path, 'wb') as f:
            f.write(header)
        with open(os.path.splitext(path)[0] + '.uexp', 'wb') as f:
            f.write(body)
        return path


SCREENS = '/Game/MechWarriorVR/Screens/'


def screen_class(saved, name, values=None, parent='VR_ScreenComponent'):
    """the package of a screen class under saved: its defaults as values {property: tuple}, its parent class's
    defaults behind them (None: the engine's own class, which no file holds)"""
    p = Pack()
    template = p.imp('WidgetComponent', 'Default__WidgetComponent', p.package('/Script/UMG'))
    if parent:
        template = p.imp(parent + '_C', 'Default__%s_C' % parent, p.package(SCREENS + parent))
    kind = p.exp(0, name + '_C')
    p.exp(kind, 'Default__%s_C' % name, put(p, values or {}), template)
    return p.write(os.path.join(saved, 'Game', 'MechWarriorVR', 'Screens', name + '.uasset'))


def put(p, values):
    out = b''
    for k, v in values.items():
        if k == 'DrawSize':
            out += p.point(k, v)
        else:
            out += p.struct3(k, 'Rotator' if k == 'RelativeRotation' else 'Vector', v)
    return out


def cockpit(path, screens, mesh='/ModOverride/MechWarriorVR_Cockpits/Objects/Mechs/Atlas/Model/Cockpit/Atlas_Cockpit_SKM'):
    """a cockpit's blueprint at path. screens: [(class name, values, what it hangs on)]; mesh: the package of its
    mesh (None: a blueprint without one)"""
    p = Pack()
    node = p.imp('Class', 'SCS_Node', p.package('/Script/Engine'))
    own = p.exp(0, os.path.basename(path)[:-len('.uasset')] + '_C')
    skeleton = p.others()
    if mesh:
        skeleton += p.obj('SkeletalMesh', p.imp('SkeletalMesh', mesh.rsplit('/', 1)[-1], p.package(mesh)))
    p.exp(p.imp('Class', 'SkeletalMeshComponent', p.package('/Script/Engine')), 'CockpitSkeleton', skeleton)
    for i, (name, values, hangs_on) in enumerate(screens):
        home = p.package(SCREENS + name)
        kind = p.imp('BlueprintGeneratedClass', name + '_C', home)
        template = p.imp(name + '_C', 'Default__%s_C' % name, home)
        made = p.exp(kind, '%s_%d_GEN_VARIABLE' % (name, i), p.others() + put(p, values), template, own)
        if hangs_on is not None:
            p.exp(node, 'SCS_Node_%d' % i, p.obj('ComponentTemplate', made) + p.name('ParentComponentOrVariableName', hangs_on))
    return p.write(path)
