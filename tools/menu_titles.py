# The titles of the menus' screens, for the mod to know a screen by (mod/src/lab.cpp, labTitle).
#   python tools/menu_titles.py <the game's folder>\mw4vr_menu
# For every screen that has its look (<name>_sig.ppm) and its backdrop's picture (<name>_s1.bmp, written by the mod
# with [vr] menu_3d_dump=1) the strip at the top where the screen's name stands - "MP3.1 Mission View" - is written
# as <name>_sigt.pgm: 48 x 3 cells of grey. A screen without a title there (the hangar, a film, a screen dimmed
# under a dialog) gets none, and one it had is taken away.
# The strip, the cells and what counts as a title are the mod's own (LAB_TIT_* in lab.cpp): change both or neither.
import os
import sys

from PIL import Image

W, H = 48, 3  # the cells
TOP, X0, X1 = 0.036, 0.35, 0.65  # the strip: the top of the height, the middle of the width
ORANGE = 0.05  # this share of the strip in the titles' orange: a title stands there
WIDE = 960  # the picture is halved until it is narrower than this, as the mod reads it


def strip(im):
    """the title's strip of a backdrop's picture: (its W x H cells of grey as bytes, whether a title stands there)"""
    im = im.convert('RGB')
    while im.width >= WIDE:
        im = im.reduce(2)
    w, h = im.size
    x0, x1, y1 = int(w * X0 + 0.5), int(w * X1 + 0.5), int(h * TOP + 0.5)
    if x1 < x0 + W or y1 < H:
        raise ValueError('a picture of %d x %d is too small to read a title from' % im.size)
    px = im.crop((x0, 0, x1, y1)).load()
    sw, sh = x1 - x0, y1
    cells, orange = bytearray(), 0
    for cy in range(H):
        for cx in range(W):
            u0, u1 = cx * sw // W, (cx + 1) * sw // W
            v0, v1 = cy * sh // H, (cy + 1) * sh // H
            total = 0
            for y in range(v0, v1):
                for x in range(u0, u1):
                    r, g, b = px[x, y]
                    total += (r * 299 + g * 587 + b * 114 + 500) // 1000
                    orange += r > 170 and 60 < g < 190 and b < 90
            n = (u1 - u0) * (v1 - v0)
            cells.append((total + n // 2) // n)
    return bytes(cells), orange >= ORANGE * sw * sh


def apart(a, b):
    """how far two titles are apart: the mean of their cells' differences"""
    return sum(abs(x - y) for x, y in zip(a, b, strict=True)) / len(a)


def main(argv, log=print):
    if len(argv) != 2 or not os.path.isdir(argv[1]):
        sys.exit(__doc__ or 'python tools/menu_titles.py <the folder mw4vr_menu>')
    folder = argv[1]
    names = sorted(f[: -len('_sig.ppm')] for f in os.listdir(folder) if f.endswith('_sig.ppm'))
    titles = {}
    for name in names:
        out = os.path.join(folder, name + '_sigt.pgm')
        pic = os.path.join(folder, name + '_s1.bmp')
        if not os.path.exists(pic):
            log('%s  no picture of its backdrop (%s_s1.bmp): %s' % (name, name, 'kept' if os.path.exists(out) else '-'))
            continue
        with Image.open(pic) as im:
            cells, has = strip(im)
        if has:
            with open(out, 'wb') as f:
                f.write(b'P5\n%d %d\n255\n' % (W, H) + cells)
            titles[name] = cells
        elif os.path.exists(out):
            os.remove(out)
        log('%s  %s' % (name, 'title written' if has else 'no title'))
    # which screens share a title, and how near the nearest other title is: the mod's limits are 4 and 6.5
    for name, cells in titles.items():
        others = sorted((apart(cells, c), n) for n, c in titles.items() if n != name)
        same = [n for d, n in others if d <= 4.0]
        other = next(((d, n) for d, n in others if d > 4.0), None)
        log(
            '%s  shares its title with %d, the nearest other title %s'
            % (name, len(same), '%.1f off (%s)' % other if other else '-')
        )
    log('%d screens, %d with a title' % (len(names), len(titles)))


if __name__ == '__main__':
    main(sys.argv)
