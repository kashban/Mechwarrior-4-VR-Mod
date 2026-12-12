# Converts every cockpit exported by tools/export_cockpits.ps1 into a .mwc (and its .ini) for the mod.
#   python tools/convert_all.py <export root> <out folder> [max texture size] [--again] [mech ...]
# The list is <export root>/cockpits.txt (mech <tab> path of the glTF without its ending [<tab> the export root of
# that cockpit, for a mod's]). A cockpit whose
# .mwc is already there is left alone; delete the file to have it made again.
# A cockpit the MechWarrior 5 mod MechWarriorVR rebuilt (the export has it under <export root>/vr, with the mod's
# blueprints) is taken in that form: blank plates in place of painted instruments, and on them the screens the
# mod's blueprint places - each showing its part of the HUD. Where such a cockpit's .ini is there already (from
# the cockpit as the game has it: other monitors, or none), the new one is written beside it as <name>.ini.new:
# yours to take over or not.
# --again: the cockpits that are there already are made again as well (after MechWarriorVR or another mod was
# installed in MechWarrior 5). A cockpit's .ini stays yours while its monitors are the same as before; where they
# are others now, the .ini is written anew with the new monitors, your other values (the eye, the size, the places
# on the glass) are taken over into it, and the one you had is kept as <name>.ini.old.
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cockpit_convert as cc
import vr_screens as vr

VR = 'vr'  # the folder of the rebuilt cockpits in the export root
OWN = 'own'  # in it: the same cockpits exported from the mod's own files alone
SAVED = 'UmodelSaved'  # in it: the mod's blueprints, as UE Viewer saves packages


def materials(gltf):
    """the name of each primitive's material in the glTF file"""
    with open(gltf) as f:
        return cc.material_names(json.load(f))


def rebuilt(root, path, blueprints, log=print):
    """the cockpit at path (a glTF of the game's, without its ending) as MechWarriorVR rebuilt it: (glTF, its export
    root, monitors, roles - see vr_screens.monitors -, its materials' names), or None where the export has no such.
    The mesh is the one exported from the mod's own files (vr/own: surely the mod's, but its materials unnamed);
    the names are those of the same cockpit exported from the whole game folder (vr: named, but where another mod
    replaces the cockpit too it may be that one's mesh) - taken in the primitives' order, which the two share
    unless that other mod built the cockpit anew: then there are not as many, and the cockpit stays the game's"""
    try:
        rel = os.path.relpath(path, root)
    except ValueError:  # on another drive: not under the root
        return None
    blueprint = blueprints.get('/' + rel.replace(os.sep, '/').lower())
    named = os.path.join(root, VR, rel + '.gltf')
    gltf = os.path.join(root, VR, OWN, rel + '.gltf')
    if not blueprint or rel.startswith('..') or not os.path.exists(named) or not os.path.exists(gltf):
        return None
    try:
        names = materials(named)
        if len(names) != len(materials(gltf)):
            log('  another mod replaces this cockpit as well, with other parts: the cockpit as the game has it')
            return None
        found = vr.screens(blueprint, os.path.join(root, VR, SAVED), log)
    except (OSError, ValueError, KeyError, IndexError, TypeError) as e:
        log('  what MechWarriorVR made of this cockpit is not readable (%s): the cockpit as the game has it' % e)
        return None
    return (gltf, os.path.join(root, VR), *vr.monitors(found), names) if found else None


def monitor_lines(text):
    """the lines of a cockpit's .ini that say where its monitors are (see cockpit_convert.ini_text)"""
    return [line.strip() for line in text.split('\n') if line.startswith(';   ')]


def carried(old, new):
    """the text of a cockpit's new .ini with the values of the old one that do not name a monitor: where the new
    one has the key, the old value in its place; the others at the end"""
    kept = {}
    for line in old.split('\n'):
        key, eq, value = line.strip().partition('=')
        if eq and not key.startswith((';', '[', 'screen')):
            kept[key.strip()] = value.strip()
    lines = []
    for line in new.rstrip('\n').split('\n'):
        key = line.partition('=')[0].strip()
        lines.append('%s=%s' % (key, kept.pop(key)) if '=' in line and key in kept else line)
    lines += ['%s=%s' % kv for kv in kept.items()]
    return '\n'.join(lines) + '\n'


def again_ini(ini, before):
    """after a cockpit was made again: before is the text of the .ini it had, ini the file written new. -> True
    where the monitors are others than before (the new file stays, with the old one's other values; the old one
    is kept as .old), False where they are the same (the old file is back)"""
    with open(ini) as f:
        new = f.read()
    same = monitor_lines(before) == monitor_lines(new)
    if not same:
        with open(ini + '.old', 'w') as f:
            f.write(before)
    with open(ini, 'w') as f:
        f.write(before if same else carried(before, new))
    return not same


def main(argv):
    if len(argv) < 3:
        sys.exit(
            __doc__ or 'python tools/convert_all.py <export root> <out folder> [max texture size] [--again] [mech ...]'
        )
    root, out = argv[1], argv[2]
    again = '--again' in argv[3:]
    rest = [a for a in argv[3:] if a != '--again']
    tmax = int(rest.pop(0)) if rest and rest[0].isdigit() else cc.TMAX
    only = {m.lower() for m in rest}
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(root, 'cockpits.txt'), encoding='utf-8-sig') as f:
        rows = [line.rstrip('\n').split('\t') for line in f if '\t' in line]
    saved = os.path.join(root, VR, SAVED)
    blueprints = vr.index(saved) if os.path.isdir(saved) else {}
    done = failed = 0
    for mech, path, *own in rows:
        name = mech.lower()
        # (the name becomes a file's name in the out folder: a list made by hand could leave it)
        if not name or name in ('.', '..') or any(c in name for c in '\\/:*?"<>|') or '..' in name:
            failed += 1
            print('%-16s FAILED: not a file name' % name)
            continue
        target = os.path.join(out, name + '.mwc')
        if (only and name not in only) or (os.path.exists(target) and not again):
            continue
        said: list[str] = []

        def log(*a, said=said):
            said.append(' '.join(str(x) for x in a))

        ini = os.path.join(out, name + '.ini')
        had = os.path.exists(ini)
        # made again: what is there stands aside until the new one is written, and comes back if it is not
        aside = [file for file in (target, ini) if again and os.path.exists(file)]
        before = None
        if ini in aside:
            with open(ini) as f:
                before = f.read()
        for file in aside:
            os.replace(file, file + '.aside')
        try:
            mod = bool(own and own[0])  # a mod's cockpit: its own export root, and shaded by its vertex colours
            src, base, given, roles, names = path + '.gltf', own[0] if mod else root, None, None, None
            new = None if mod else rebuilt(root, path, blueprints, log)
            if new:
                src, base, given, roles, names = new
            cc.convert(src, base, target, tmax, log=log, shade=mod, given=given, roles=roles, names=names)
        except Exception as e:  # noqa: BLE001 - one cockpit that cannot be read does not stop the others
            failed += 1
            for file in (target, ini) if aside else (target,):
                if os.path.exists(file):
                    os.remove(file)
            for file in aside:
                os.replace(file + '.aside', file)
            print('%-16s FAILED: %s' % (name, e))
            continue
        for file in aside:
            os.remove(file + '.aside')
        done += 1
        note = ''
        if new:
            note = ', as MechWarriorVR rebuilt it'
        if before is not None:
            if again_ini(ini, before):
                note += ' (other monitors than before: your .ini is %s.ini.old, its other values taken over)' % name
        elif new and had:  # (its monitors are those of the cockpit before: other ones, numbered otherwise)
            places = [(float(m[0][:, 0].mean()), float(m[0][:, 2].mean()), m[5][0] * m[5][1]) for m in new[2]]
            with open(ini + '.new', 'w') as f:
                f.write(cc.ini_text(places, new[3]))
            note += ' (your .ini is kept: the monitors are in %s.ini.new)' % name
        screens = len([s for s in said if s.startswith('  screen ')])
        print('%-16s %2d monitors, %4d MB%s' % (name, screens, os.path.getsize(target) >> 20, note))
    print('%d converted, %d failed' % (done, failed))
    detail = os.path.join(out, cc.DETAIL_FILE)
    if not os.path.exists(
        detail
    ):  # what painted metal is drawn with: from the first export that has the game's pictures
        for r in [own[0] for _, _, *own in rows if own and own[0]] + [root]:
            im = cc.detail_map(r)
            if im:
                cc.write_detail(detail, im)
                print('painted metal: {} written'.format(cc.DETAIL_FILE))
                break


if __name__ == '__main__':
    main(sys.argv)
