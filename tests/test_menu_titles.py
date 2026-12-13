# Tests of tools/menu_titles.py on made-up backdrops: the title's strip as cells, whether a title stands there,
# and the files written into a folder mw4vr_menu.
#   python -m unittest discover -s tests
import os
import sys
import tempfile
import unittest

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'tools'))
import menu_titles as mt

ORANGE, STEEL = (255, 128, 0), (40, 44, 48)
GREY_OF_ORANGE = (255 * 299 + 128 * 587 + 500) // 1000  # 151


def backdrop(size=(1920, 1440), title=None):
    """a dark backdrop; title: (x0, x1) of the strip's width, 0..1, painted in the titles' orange over its height"""
    im = Image.new('RGB', size, STEEL)
    if title:
        w, h = size
        x0, x1, y1 = int(w * mt.X0 + 0.5), int(w * mt.X1 + 0.5), int(h * mt.TOP + 0.5)
        a, b = x0 + int((x1 - x0) * title[0]), x0 + int((x1 - x0) * title[1])
        im.paste(ORANGE, (a, 0, b, y1))
    return im


class Strip(unittest.TestCase):
    def test_a_title_is_its_cells_and_is_seen(self):
        cells, has = mt.strip(backdrop(title=(0.0, 0.5)))
        self.assertTrue(has)
        self.assertEqual(len(cells), mt.W * mt.H)
        grey_of_steel = (40 * 299 + 44 * 587 + 48 * 114 + 500) // 1000
        for row in range(mt.H):  # the left half orange, the right half the backdrop's steel
            line = cells[row * mt.W : (row + 1) * mt.W]
            self.assertEqual(set(line[: mt.W // 2 - 1]), {GREY_OF_ORANGE})
            self.assertEqual(set(line[mt.W // 2 + 1 :]), {grey_of_steel})

    def test_no_title_where_there_is_no_orange(self):
        cells, has = mt.strip(backdrop())
        self.assertFalse(has)
        self.assertEqual(len(set(cells)), 1)

    def test_a_little_orange_is_no_title(self):
        self.assertFalse(mt.strip(backdrop(title=(0.0, 0.04)))[1])  # under a twentieth of the strip
        self.assertTrue(mt.strip(backdrop(title=(0.0, 0.06)))[1])

    def test_the_same_title_at_another_size_is_the_same_cells(self):
        a, _ = mt.strip(backdrop((3200, 2400), (0.25, 0.75)))
        b, _ = mt.strip(backdrop((1344, 1008), (0.25, 0.75)))
        self.assertLess(mt.apart(a, b), 2.0)  # (the edges of the orange fall into other pixels)
        c, _ = mt.strip(backdrop((1344, 1008), (0.0, 0.5)))
        self.assertGreater(mt.apart(a, c), 20.0)  # another title

    def test_a_picture_too_small(self):
        with self.assertRaises(ValueError):
            mt.strip(backdrop((120, 90)))

    def test_apart(self):
        self.assertEqual(mt.apart(bytes([0, 10, 20]), bytes([0, 10, 20])), 0)
        self.assertEqual(mt.apart(bytes([0, 10, 20]), bytes([3, 4, 20])), 3)


class Folder(unittest.TestCase):
    def test_titles_written_and_taken_away(self):
        with tempfile.TemporaryDirectory() as d:
            for name, title in (('a' * 16, (0.0, 0.5)), ('b' * 16, None), ('c' * 16, (0.5, 1.0)), ('d' * 16, (0.0, 0.5))):
                with open(os.path.join(d, name + '_sig.ppm'), 'wb') as f:
                    f.write(b'P6\n16 12\n255\n' + bytes(16 * 12 * 3))
                if name[0] != 'd':  # (d has its look, and no picture of its backdrop)
                    backdrop(title=title).save(os.path.join(d, name + '_s1.bmp'))
            for name in ('b' * 16, 'd' * 16):  # a title's file from before
                with open(os.path.join(d, name + '_sigt.pgm'), 'wb') as f:
                    f.write(b'old')
            said = []
            mt.main(['menu_titles.py', d], said.append)
            with open(os.path.join(d, 'a' * 16 + '_sigt.pgm'), 'rb') as f:
                data = f.read()
            self.assertTrue(data.startswith(b'P5\n48 3\n255\n'))
            self.assertEqual(len(data), len(b'P5\n48 3\n255\n') + 48 * 3)
            self.assertFalse(os.path.exists(os.path.join(d, 'b' * 16 + '_sigt.pgm')))  # no title: taken away
            self.assertTrue(os.path.exists(os.path.join(d, 'c' * 16 + '_sigt.pgm')))
            with open(os.path.join(d, 'd' * 16 + '_sigt.pgm'), 'rb') as f:
                self.assertEqual(f.read(), b'old')  # nothing to make it from: kept
            self.assertIn('a' * 16 + '  title written', said)
            self.assertIn('b' * 16 + '  no title', said)
            self.assertTrue(any(s.startswith('d' * 16 + '  no picture of its backdrop') and s.endswith('kept') for s in said))
            self.assertTrue(any(s.startswith('a' * 16 + '  shares its title with 0, the nearest other title') for s in said))
            self.assertEqual(said[-1], '4 screens, 2 with a title')

    def test_no_folder(self):
        with self.assertRaises(SystemExit):
            mt.main(['menu_titles.py', os.path.join(HERE, 'no such folder')])


if __name__ == '__main__':
    unittest.main()
