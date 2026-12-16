# The placeholder film for the scroll film at the top of site/film/: a slow camera move over each still
# (zoom and pan, sub-pixel), with a crossfade from one to the next, written as an ordinary MP4 by ffmpeg.
# It only stands in until a real recording from the game exists; extract_frames.py then makes the page's
# frames out of either one the same way.
#
#   python tools/site_film/render_placeholder.py                      -> film_placeholder.mp4 (not in git)
#   python tools/site_film/render_placeholder.py --out my.mp4 --fps 24
#
# Needs Pillow and ffmpeg on the PATH.
import argparse
import os
import subprocess
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SITE = os.path.join(ROOT, 'site')  # the pictures' paths below are under site/

# (picture, seconds, zoom from, zoom to, centre x from, centre x to, centre y from, centre y to)
# centre in parts of the picture (0..1). The first shots are the game on a monitor; the camera then
# pushes into the windscreen of the flat cockpit and comes out in the headset.
SHOTS = [
    ('film/img/monitor_flat.jpg', 2.0, 1.00, 1.10, 0.50, 0.50, 0.55, 0.55),
    ('film/img/monitor_street.jpg', 2.0, 1.00, 1.15, 0.50, 0.50, 0.55, 0.52),
    ('film/img/monitor_cockpit.jpg', 2.2, 1.05, 2.20, 0.50, 0.52, 0.50, 0.48),
    ('film/img/vr_road_1.jpg', 2.4, 1.30, 1.05, 0.50, 0.48, 0.62, 0.60),
    ('film/img/vr_road_5.jpg', 2.0, 1.10, 1.25, 0.46, 0.56, 0.55, 0.55),
    ('film/img/vr_road_2.jpg', 2.0, 1.20, 1.05, 0.55, 0.45, 0.55, 0.53),
    ('img/mw4vr_01.jpg', 2.2, 1.00, 1.18, 0.45, 0.55, 0.50, 0.50),
    ('img/mw4vr_09.jpg', 2.0, 1.15, 1.00, 0.50, 0.50, 0.55, 0.50),
    ('img/mw4vr_02.jpg', 2.2, 1.00, 1.20, 0.55, 0.60, 0.50, 0.48),
    ('img/mw4vr_03.jpg', 2.6, 1.20, 1.00, 0.52, 0.50, 0.48, 0.50),
]
FADE = 0.45  # seconds of crossfade between two shots


def lerp(a, b, t):
    return a + (b - a) * t


def ease(t):
    """smooth start and end of each move"""
    return t * t * (3 - 2 * t)


def frame_of(pic, t, shot, w, h):
    """one frame of a shot at t (0..1): the picture cropped around the moving centre, scaled to w x h"""
    _, _, z0, z1, x0, x1, y0, y1 = shot
    e = ease(t)
    zoom = lerp(z0, z1, e)
    pw, ph = pic.size
    # the largest w:h window that fits the picture, made smaller by the zoom
    cw = min(pw, ph * w / h) / zoom
    ch = cw * h / w
    cx = min(max(lerp(x0, x1, e) * pw, cw / 2), pw - cw / 2)
    cy = min(max(lerp(y0, y1, e) * ph, ch / 2), ph - ch / 2)
    box = (cx - cw / 2, cy - ch / 2, cx + cw / 2, cy + ch / 2)
    return pic.resize((w, h), Image.BICUBIC, box=box)


def frames(w, h, fps):
    pics = [Image.open(os.path.join(SITE, s[0])).convert('RGB') for s in SHOTS]
    lengths = [round(s[1] * fps) for s in SHOTS]
    fade = round(FADE * fps)
    starts = []
    pos = 0
    for n in lengths:
        starts.append(pos)
        pos += n - fade
    total = pos + fade
    for f in range(total):
        active = [i for i, s in enumerate(starts) if s <= f < s + lengths[i]]
        layers = [frame_of(pics[i], (f - starts[i]) / max(1, lengths[i] - 1), SHOTS[i], w, h) for i in active]
        img = layers[0]
        if len(layers) > 1:
            i = active[1]
            a = (f - starts[i] + 1) / (fade + 1)
            img = Image.blend(layers[0], layers[1], ease(a))
        yield img


def command(dst, w, h, fps):
    """the call of ffmpeg that takes raw RGB frames on its input and writes an MP4"""
    cmd = ['ffmpeg', '-y', '-loglevel', 'error', '-f', 'rawvideo', '-pix_fmt', 'rgb24']
    cmd += ['-s', '%dx%d' % (w, h), '-r', '%d' % fps, '-i', '-']
    return [*cmd, '-c:v', 'libx264', '-crf', '16', '-pix_fmt', 'yuv420p', dst]


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--out', default=os.path.join(ROOT, 'film_placeholder.mp4'))
    ap.add_argument('--width', type=int, default=1920)
    ap.add_argument('--height', type=int, default=1080)
    ap.add_argument('--fps', type=int, default=30)
    a = ap.parse_args(argv)
    with subprocess.Popen(command(a.out, a.width, a.height, a.fps), stdin=subprocess.PIPE) as p:
        assert p.stdin is not None
        for img in frames(a.width, a.height, a.fps):
            p.stdin.write(img.tobytes())
        p.stdin.close()
    print(a.out)


if __name__ == '__main__':
    main(sys.argv[1:])
