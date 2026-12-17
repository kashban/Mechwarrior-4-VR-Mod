# Makes the frames of the scroll film in site/film/ out of any video: the placeholder from
# render_placeholder.py now, a recording from the game later (the gun camera's flat video, for instance).
# The page reads site/film/frames/frames.json and needs nothing else changed.
#
#   python tools/site_film/extract_frames.py gameplay.mp4
#   python tools/site_film/extract_frames.py gameplay.mp4 --frames 200 --width 1280 --start 12 --length 40
#
# What it runs is one ffmpeg command (here for a 40 s cut starting at 0:12, 200 frames, 1280 wide):
#   ffmpeg -ss 12 -t 40 -i gameplay.mp4 -vf "fps=5,scale=1280:-2" -q:v 5 site/film/frames/f_%04d.jpg
# plus frames.json with the count, so the page knows how many there are.
#
# Needs ffmpeg and ffprobe on the PATH.
import argparse
import glob
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, 'site', 'film', 'frames')


def duration(path):
    out = subprocess.run(
        ['ffprobe', '-v', 'error', '-show_entries', 'format=duration', '-of', 'csv=p=0', path],
        check=True,
        capture_output=True,
        text=True,
    ).stdout
    return float(out.strip())


def command(src, start, length, fps, width, quality):
    """the call of ffmpeg that writes the frames"""
    cmd = ['ffmpeg', '-y', '-loglevel', 'error', '-ss', '%g' % start]
    if length:
        cmd += ['-t', '%g' % length]
    cmd += ['-i', src, '-vf', 'fps=%.6f,scale=%d:-2' % (fps, width), '-q:v', '%d' % quality]
    return [*cmd, os.path.join(OUT, 'f_%04d.jpg')]


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('video')
    ap.add_argument('--frames', type=int, default=200, help='how many frames the page loads (default 200)')
    ap.add_argument('--width', type=int, default=1280)
    ap.add_argument('--quality', type=int, default=5, help="JPEG quality, ffmpeg's -q:v: 2 best .. 31 worst")
    ap.add_argument('--start', type=float, default=0.0, help='seconds into the video')
    ap.add_argument('--length', type=float, default=0.0, help='seconds to use (0: to the end)')
    a = ap.parse_args(argv)

    length = a.length or duration(a.video) - a.start
    fps = a.frames / length
    os.makedirs(OUT, exist_ok=True)
    for old in glob.glob(os.path.join(OUT, 'f_*.jpg')):
        os.remove(old)
    subprocess.run(command(a.video, a.start, a.length, fps, a.width, a.quality), check=True)

    count = len(glob.glob(os.path.join(OUT, 'f_*.jpg')))
    with open(os.path.join(OUT, 'frames.json'), 'w', encoding='utf-8') as f:
        man: dict[str, object] = {'count': count, 'pattern': 'f_{n}.jpg', 'digits': 4}
        marks = a.video + '.marks.json'  # from render_film.py: where the push through the canopy is
        if os.path.exists(marks) and not a.start and not a.length:
            with open(marks, encoding='utf-8') as m:
                marks_in = json.load(m)
            speed = marks_in.pop('play_speed', None)
            seconds = marks_in.pop('seconds', None)
            play = marks_in.pop('play', None)
            man['marks'] = marks_in
            if play and speed and seconds:  # the page plays this part by itself: from (0..1), frames a second
                man['play'] = {'from': play[0], 'rate': round(count / seconds / speed, 3)}
        json.dump(man, f)
        f.write('\n')
    size = sum(os.path.getsize(p) for p in glob.glob(os.path.join(OUT, 'f_*.jpg')))
    print('%d frames, %.1f MB in %s' % (count, size / 1e6, OUT))


if __name__ == '__main__':
    main(sys.argv[1:])
