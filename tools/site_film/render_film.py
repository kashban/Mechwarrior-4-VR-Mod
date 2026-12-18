# The film for the scroll film at the top of site/film/, cut from an edit list (EDIT below): clips of
# recordings from the game and stills, each with a slow camera move (zoom and pan, sub-pixel), a
# crossfade from one shot to the next, written as an ordinary MP4 by ffmpeg. extract_frames.py then
# makes the page's frames out of it.
#
#   python tools/site_film/render_film.py --media D:/path/to/recordings      -> film.mp4 (not in git)
#   python tools/site_film/render_film.py --media ... --out my.mp4 --fps 30
#
# The recordings stay outside the repository (far too large); --media is the folder they are in.
# Beside the MP4 it writes <out>.marks.json: where in the film (0..1) the push through the canopy
# starts and ends. extract_frames.py copies that into frames.json, and the page lets the frame of 2002
# open up exactly there.
#
# Needs Pillow and ffmpeg / ffprobe on the PATH.
import argparse
import json
import os
import subprocess
import sys
from collections import deque
from itertools import pairwise

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SITE = os.path.join(ROOT, 'site')  # the stills' paths below are under site/

# One shot per entry:
#   'video': a recording in --media, 'in' / 'out' seconds of it, 'speed' (2: twice as fast), or
#   'still': a picture under site/, 'seconds' long.
#   'zoom', 'x', 'y': key frames [(t, value), ...] over the shot (t 0..1, eased between them); x / y is
#   the point of the picture (0..1) in the middle of the frame. zoom 1 shows the whole picture: a
#   recording in 4:3 sits between dark bars (the page covers them with the frame of 2002); a still
#   fills the frame.
#   'fade': seconds of crossfade into the shot (default FADE).
#   'cut': True joins the shot to the one before without a crossfade (the same recording going on).
#   'play': True: the page plays this shot by itself, in real time, instead of scrubbing it, and stops on
#   its last picture; scrolling on goes to the next shot.
#   'mark': names the shot's part of the film in the marks (here: the push through the canopy).
EDIT = [
    # 2002: the original MekPak 3.1c on a monitor, 4:3; mechs pass, then the walk down to the city gate
    {'video': 'Sequenz1und2.mkv', 'in': 2.0, 'out': 31.0, 'speed': 2.0},
    # standing at the gate; the camera pushes into the picture until it fills the screen
    {
        'video': 'Sequenz1und2.mkv',
        'in': 31.0,
        'out': 40.0,
        'speed': 2.0,
        'cut': True,
        'zoom': [(0, 1.0), (0.3, 1.0), (1, 1.5)],
        'x': [(0, 0.5), (0.3, 0.5), (1, 0.506)],
        'mark': 'push',
    },
    # today: the same place in the headset, standing at the same gate (the mod's recording, Ctrl+F5; one
    # eye, a 16:9 part of it, cut on the PC, steadied with vidstab). It starts as large as the old picture
    # ended, the towers of the gate lying on each other, and draws back until the cockpit is around you.
    {
        'video': 'web_film/vr_gate_atlas_s.mp4',
        'in': 1.0,
        'out': 8.4,
        'fade': 1.4,
        'zoom': [(0, 1.69), (0.18, 1.69), (1, 1.0)],
        'x': [(0, 0.628), (0.18, 0.628), (1, 0.5)],
        'y': [(0, 0.426), (0.18, 0.426), (1, 0.5)],
        'mark': 'gate',
    },
    # The same take goes on, but from here the page plays it by itself in real time ('play'): an Atlas comes
    # up the street, passes, and the head follows it. Scrubbed, a mech would hurry like in a silent film.
    # Rendered at half speed, which gives it twice the frames. It stops on its last picture.
    {
        'video': 'web_film/vr_gate_atlas_s.mp4',
        'in': 8.4,
        'out': 27.5,
        'speed': 0.5,
        'cut': True,
        'mark': 'atlas',
        'play': True,
    },
    # the end: Governor's Mansion, the flight of the mission's outro over the beach; scrolling on from the
    # Atlas starts it, and it plays by itself too
    # the outro is rendered at a quarter of its speed: twice the pictures of the take before, 24 a second
    {
        'video': 'web_film/vr_outro.mp4',
        'in': 9.0,
        'out': 17.0,
        'speed': 0.25,
        'fade': 1.6,
        'mark': 'end',
        'play': True,
    },
]
FADE = 0.45  # seconds of crossfade into a shot, unless the shot names its own 'fade'


def ease(t):
    """smooth start and end of each move"""
    return t * t * (3 - 2 * t)


def keyed(keys, t, default):
    """the value of key frames [(t, v), ...] at t, eased between neighbours"""
    if not keys:
        return default
    if t <= keys[0][0]:
        return keys[0][1]
    for (t0, v0), (t1, v1) in pairwise(keys):
        if t <= t1:
            return v0 + (v1 - v0) * ease((t - t0) / max(1e-9, t1 - t0))
    return keys[-1][1]


def place(pic, t, shot, w, h):
    """one frame of a shot at t (0..1): the picture scaled by the zoom around its moving centre"""
    pw, ph = pic.size
    zoom = keyed(shot.get('zoom'), t, 1.0)
    cx = keyed(shot.get('x'), t, 0.5) * pw
    cy = keyed(shot.get('y'), t, 0.5) * ph
    if 'still' in shot:  # a still fills the frame at zoom 1 (cover), and never shows its edge
        s = max(w / pw, h / ph) * zoom
        cx = min(max(cx, w / 2 / s), pw - w / 2 / s)
        cy = min(max(cy, h / 2 / s), ph - h / 2 / s)
    else:  # a recording is shown whole at zoom 1 (contain), with dark bars beside it
        s = min(w / pw, h / ph) * zoom
    data = (1 / s, 0, cx - w / 2 / s, 0, 1 / s, cy - h / 2 / s)
    return pic.transform((w, h), Image.AFFINE, data, Image.BICUBIC, fillcolor=(0, 0, 0))


def probe(path):
    out = subprocess.run(
        [
            'ffprobe',
            '-v',
            'error',
            '-select_streams',
            'v:0',
            '-show_entries',
            'stream=width,height',
            '-of',
            'json',
            path,
        ],
        check=True,
        capture_output=True,
        text=True,
    ).stdout
    s = json.loads(out)['streams'][0]
    return int(s['width']), int(s['height'])


def decode(src, t_in, t_out, speed, fps, h):
    """the call of ffmpeg that reads a part of a recording as raw RGB frames, h pixels high"""
    vf = 'setpts=PTS/%g,fps=%d,scale=-2:%d' % (speed, fps, h)
    cmd = ['ffmpeg', '-loglevel', 'error', '-ss', '%g' % t_in, '-t', '%g' % (t_out - t_in), '-i', src]
    return [*cmd, '-vf', vf, '-an', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-']


def shot_length(shot, fps):
    if 'still' in shot:
        return round(shot['seconds'] * fps)
    return round((shot['out'] - shot['in']) / shot.get('speed', 1.0) * fps)


def shot_frames(shot, media, w, h, fps):
    """the frames of one shot, as pictures of w x h"""
    n = shot_length(shot, fps)
    if 'still' in shot:
        pic = Image.open(os.path.join(SITE, shot['still'])).convert('RGB')
        for i in range(n):
            yield place(pic, i / max(1, n - 1), shot, w, h)
        return
    src = os.path.join(media, shot['video'])
    vw, vh = probe(src)
    dh = h if vw * h <= vh * w else round(w * vh / vw)
    dw = 2 * round(vw * dh / vh / 2)
    size = dw * dh * 3
    cmd = decode(src, shot['in'], shot['out'], shot.get('speed', 1.0), fps, dh)
    with subprocess.Popen(cmd, stdout=subprocess.PIPE) as p:
        assert p.stdout is not None
        i = 0
        last = None
        while i < n:
            raw = p.stdout.read(size)
            if len(raw) < size:
                break
            last = Image.frombytes('RGB', (dw, dh), raw)
            yield place(last, i / max(1, n - 1), shot, w, h)
            i += 1
        p.stdout.close()
        while last is not None and i < n:  # a recording a frame short: hold its last picture
            yield place(last, i / max(1, n - 1), shot, w, h)
            i += 1


def frames(media, w, h, fps, marks, plays):
    """all frames of the film; each shot crossfades into the next. marks: filled with frame numbers"""
    pos = 0
    tail: deque[Image.Image] = deque()  # the last frames of the shot before, to blend into the next one
    for k, shot in enumerate(EDIT):
        start = pos - len(tail)
        n = shot_length(shot, fps)
        if 'mark' in shot:
            marks[shot['mark']] = (start, start + n)
        nxt = EDIT[k + 1] if k + 1 < len(EDIT) else None
        hold = round(nxt.get('fade', FADE) * fps) if nxt is not None and not nxt.get('cut') else 0
        fade = len(tail)
        if shot.get('play'):  # from its first frame (the crossfade into it too) to where the next one fades in
            plays.append((start, start + n - hold, shot.get('speed', 1.0)))
        held: deque[Image.Image] = deque()
        for i, img in enumerate(shot_frames(shot, media, w, h, fps)):
            if tail:
                img = Image.blend(tail.popleft(), img, ease((i + 1) / (fade + 1)))
            if i >= n - hold:
                held.append(img)  # kept for the crossfade into the next shot
                continue
            yield img
        tail = held
        pos = start + n
    yield from tail


def command(dst, w, h, fps):
    """the call of ffmpeg that takes raw RGB frames on its input and writes an MP4"""
    cmd = ['ffmpeg', '-y', '-loglevel', 'error', '-f', 'rawvideo', '-pix_fmt', 'rgb24']
    cmd += ['-s', '%dx%d' % (w, h), '-r', '%d' % fps, '-i', '-']
    return [*cmd, '-c:v', 'libx264', '-crf', '16', '-pix_fmt', 'yuv420p', dst]


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--media', required=True, help='the folder with the recordings named in EDIT')
    ap.add_argument('--out', default=os.path.join(ROOT, 'film.mp4'))
    ap.add_argument('--width', type=int, default=1920)
    ap.add_argument('--height', type=int, default=1080)
    ap.add_argument('--fps', type=int, default=30)
    a = ap.parse_args(argv)
    marks: dict[str, tuple[int, int]] = {}
    plays: list[tuple[int, int, float]] = []
    count = 0
    with subprocess.Popen(command(a.out, a.width, a.height, a.fps), stdin=subprocess.PIPE) as p:
        assert p.stdin is not None
        for img in frames(a.media, a.width, a.height, a.fps, marks, plays):
            p.stdin.write(img.tobytes())
            count += 1
        p.stdin.close()
    with open(a.out + '.marks.json', 'w', encoding='utf-8') as f:
        out: dict[str, object] = {k: [round(s / count, 4), round(e / count, 4)] for k, (s, e) in marks.items()}
        if plays:  # the parts the page plays by itself: from, to (0..1) and the speed they were rendered at
            out['play'] = [[round(s / count, 4), round(e / count, 4), v] for s, e, v in plays]
            out['seconds'] = round(count / a.fps, 3)
        json.dump(out, f)
        f.write('\n')
    print('%s: %d frames, %.1f s, marks %s' % (a.out, count, count / a.fps, marks))


if __name__ == '__main__':
    main(sys.argv[1:])
