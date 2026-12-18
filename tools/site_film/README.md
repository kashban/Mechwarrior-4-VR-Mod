# Scroll film for the landing page (`site/index.html`, its files in `site/film/`)

A one-page version of the landing page that opens with a film driven by scrolling: the video is cut into
still frames, and `site/film/film.js` draws the frame that belongs to the scroll position onto a canvas.
Below it, every section has one small effect of its own (words lit by scrolling, cards with a light that
follows the pointer, a before/after slider, counters, drifting video posters, a line-by-line system check,
magnetic buttons). The film opens inside a menu frame in the manner of the game's 2002 interface (steel, ochre trim, hazard stripes, glowing green type; CSS only, no game art), which opens up as the camera pushes through the canopy: the old game becomes the modern one. Plain HTML, CSS and JavaScript, nothing from third parties, works on GitHub Pages as it is.
English first, German for browsers that ask for German, and a button in the header to switch (remembered).

## Cutting the film

`render_film.py` cuts the film from an edit list (`EDIT` at its top): clips of recordings from the game
and stills, each with a slow zoom/pan, crossfades between them. The recordings stay outside the repository;
`--media` names the folder they are in.

```
python tools/site_film/render_film.py --media D:/path/to/recordings --out film.mp4
python tools/site_film/extract_frames.py film.mp4 --frames 575
```

Now: the original MekPak 3.1c on a monitor (4:3, `Sequenz1und2.mkv`), the camera pushing into it, then the
headset: clips from a VR recording (Ctrl+F5), left eye only. The recording is side by side, so each clip is cut
from it first, e.g. `ffmpeg -ss 180 -t 28 -i rec.mp4 -vf "crop=2576:1449:0:480,scale=1920:1080,fps=30" -an
-c:v libx264 -crf 17 web_film/vr_atlas.mp4` (crop values for a 5152x2682 recording). The shot marked
`'push'` is where the frame of 2002 opens: `render_film.py` writes its place into `film.mp4.marks.json`,
`extract_frames.py` copies it into `frames.json`, and the page follows it. The captions over the film are in
`site/index.html` (`data-from` / `data-to`, 0 to 1).

Shots with `'play': True` are not scrubbed: the page plays them by itself in real time once the visitor
reaches them (frames.json: `play`) and stops on their last picture; scrolling on goes to the next shot. So a
mech walks at its own pace however fast one scrolls. Here: the Atlas passing, and the outro.

For a finished video, without an edit list, one ffmpeg command is enough:

```
python tools/site_film/extract_frames.py gameplay.mp4 --start 12 --length 40
# = ffmpeg -ss 12 -t 40 -i gameplay.mp4 -vf "fps=5,scale=1280:-2" -q:v 5 site/film/frames/f_%04d.jpg  + frames.json
```

A calm picture matters more than anything else: the visitor scrubs through the film, at any speed. So: shots
in which the head and the mech stand still, real time or slower (never sped up in the headset), few shots,
long crossfades (`'fade'`), and where two shots show the same place, the same things lying on each other
(`'zoom'`, `'x'`, `'y'`; here the towers of the city gate in 2002 and today). What still shakes can be
steadied with ffmpeg's `vidstabdetect` / `vidstabtransform` before it goes into the edit list. 575 frames at
1280 px are about 49 MB; the page loads them coarse to fine, so scrubbing works before all have arrived.

## Later, optionally: transitions from a local video model

Instead of crossfades, short generated clips can link two screenshots, made locally on a 16 GB card
(an RTX 5080 is enough) with an image-to-video model such as Wan 2.x or LTX-Video in ComfyUI, using
first-frame / last-frame conditioning. Each clip is just another MP4: put the clips and the real
recordings one after the other (`ffmpeg -f concat ...`) and run `extract_frames.py` on the result. No change to
the page. Generated frames should be marked as such on the page, and checked for invented details
(mechs, HUD elements) the mod does not have.
