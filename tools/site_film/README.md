# Scroll film for the landing page (prototype: `site/film/`)

A one-page version of the landing page that opens with a film driven by scrolling: the video is cut into
still frames, and `site/film/film.js` draws the frame that belongs to the scroll position onto a canvas.
Below it, every section has one small effect of its own (words lit by scrolling, cards with a light that
follows the pointer, a before/after slider, counters, drifting video posters, a line-by-line system check,
magnetic buttons). The film opens inside a menu frame in the manner of the game's 2002 interface (steel, ochre trim, hazard stripes, glowing green type; CSS only, no game art), which opens up as the camera pushes through the canopy: the old game becomes the modern one. Plain HTML, CSS and JavaScript, nothing from third parties, works on GitHub Pages as it is.
English first, German for browsers that ask for German, and a button in the header to switch (remembered).

## Swapping in a real recording

Today the film is a placeholder made of screenshots (`render_placeholder.py`: slow zoom and pan over each
picture, crossfades). A recording from the game replaces it with one command, nothing else changes:

```
python tools/site_film/extract_frames.py gameplay.mp4 --start 12 --length 40
```

That is one ffmpeg call plus a small `frames.json` with the frame count:

```
ffmpeg -ss 12 -t 40 -i gameplay.mp4 -vf "fps=5,scale=1280:-2" -q:v 5 site/film/frames/f_%04d.jpg
```

(fps = number of frames / seconds used; the default is 200 frames.) Good sources: the gun camera's flat
video (Ctrl+F5, then the included tool), one eye of a VR180 recording, or a monitor capture. A calm camera
works best: the visitor scrubs through it, so fast cuts flicker. 200 frames at 1280 px are about 15 MB; the
page loads them coarse to fine, so scrubbing works before all have arrived.

The captions over the film are in `site/film/index.html` (`data-from` / `data-to`: the part of the scroll,
0 to 1, during which each one shows).

## Rebuilding the placeholder

```
python tools/site_film/render_placeholder.py --out film_placeholder.mp4
python tools/site_film/extract_frames.py film_placeholder.mp4
```

The shots (picture, length, zoom and pan) are the `SHOTS` list at the top of `render_placeholder.py`.

## Later, optionally: transitions from a local video model

Instead of crossfades, short generated clips can link two screenshots, made locally on a 16 GB card
(an RTX 5080 is enough) with an image-to-video model such as Wan 2.x or LTX-Video in ComfyUI, using
first-frame / last-frame conditioning. Each clip is just another MP4: put the clips and the real
recordings one after the other (`ffmpeg -f concat ...`) and run `extract_frames.py` on the result. No change to
the page. Generated frames should be marked as such on the page, and checked for invented details
(mechs, HUD elements) the mod does not have.
