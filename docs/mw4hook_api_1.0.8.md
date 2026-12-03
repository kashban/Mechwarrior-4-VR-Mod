# The prototype against MW4Engine DX11 v1.0.8

Does the prototype on this branch (`mod/src/api.cpp`, written against a preview build of the renderer's
interface) fit the interface as it ships in MW4Engine DX11 v1.0.8, build `20261125_d0cbae4`?

**Short answer: yes. It fits by static comparison, and the rebased build passed the end-to-end run on v1.0.8.** The interface table and the frame
information in v1.0.8 have exactly the sizes and the layout of the SDK header the prototype is built with. No
code has to change for the binary interface. What is missing for a switch lies elsewhere: the header is not in
the repository, it has not been seen in a headset, and a few
things the mod shows today have no counterpart in the interface.

How this was found: the release's `mw4hook.dll` was inspected statically (exports, strings, disassembly of
`MW4Hook_GetApi`, of the table's functions and of the code that loads `mw4vr.dll`); then the build was run
in the game without a headset ("The run on v1.0.8" below).

## What the prototype expects

- **Loading:** the mod stays the `d3d11.dll` proxy. Before the game's device is made it looks for
  `MW4Hook_GetApi` in the loaded `mw4hook.dll` and asks for version 1 (`apiProbe`). Once the device exists it
  registers one phase callback (`apiRegister`). It does not ship an `mw4vr.dll` and exports neither
  `MW4Hook_Connect` nor `MW4VR_Connect`.
- **Version:** `MW4HOOK_API_VERSION` 1. The table must be at least 0x30 bytes (up to `SetFarDistance`), with
  `SetPhaseCallback` and `SetEyes` set. `SetFarDistance` and the fields appended to `MW4FrameInfo` (`mission`,
  `cockpitView`, `cockpitPoseValid`, `cockpitToWorld`, sun and ambient) are used when the sizes say they exist.
- **Calls used:** `SetPhaseCallback`, `SetEyes`, `SetFarDistance` (else `SetFogCull`), `SetHudTarget`,
  `SetCockpitVisible`. Not used: `SetWaterReflection`, `GetFrameInfo`, `SetCullFrustum`, `SetRenderSize`.
- **Phases handled:** `FRAME_BEGIN`, `WORLD_DONE`, `EYE_DONE`, `SMALL_CAMERA_BEGIN`, `HUD_DONE`,
  `BEFORE_PRESENT`. Ignored: `HUD_BEGIN`, `SMALL_CAMERA_DONE`.
- **Switch:** `[vr] api` in `mw4vr.ini`, 1 unless 0. With the interface in use the mod installs no hook of
  Direct3D and patches nothing.

## What v1.0.8 has

| | Preview build (20 Nov) | v1.0.8 (25 Nov) | SDK header on this branch |
| --- | --- | --- | --- |
| Exports | `MW4Hook_GetApi`, `MW4Hook_Version` | the same | `MW4Hook_GetApi` |
| `MW4Hook_GetApi(v)` | the table for `v == 1`, else `NULL` | the same | version 1 |
| Table: `version`, `size` | 1, 0x30 | 1, **0x34** | 1, 0x34 |
| Table: `build` | `mw4hook-api-1 Nov 20 2026 …` | `mw4hook-api-1 Nov 25 2026 10:49:23` | – |
| `SetFarDistance` | not there (the table ends before it) | **there** | declared |
| `SetCullFrustum`, `SetRenderSize` | `NULL` | `NULL` | "reserved, check for NULL" |
| `MW4FrameInfo.size` | 0x14C (ends before `mission`) | **0x1B4** | 0x1B4 |
| Highest phase passed | – | 7 (`SMALL_CAMERA_DONE`) | 7 |

The sizes of the header were checked with the compiler (x86): `sizeof(MW4HookApi)` 0x34,
`sizeof(MW4FrameInfo)` 0x1B4, `mission` at 0x14C, `SetFarDistance` at 0x30. Three places in v1.0.8's code
confirm the layout beyond the sizes: `SetFogCull` reads the field at 0x3C (`fogCullSafe`), `SetFarDistance`
compares against the field at 0x2C (`nearDistance`), and the loader writes device and context to 0xD8 and 0xDC
(`device`, `context`) before it calls a client.

So v1.0.8 is the *extended* interface (the answers to questions 2 to 7 of the first letter to its author), still
under version 1. The preview DLL kept beside the game is the first interface; the prototype handles both.

### Two ways to connect

v1.0.8 offers the same two ways the SDK header describes:

1. **A client that is already loaded** (the mod's way): it calls `MW4Hook_GetApi(1)` and `SetPhaseCallback`.
   `SetPhaseCallback` is taken outside a frame, on the render thread (or before one is known), and only while
   no legacy client is connected.
2. **`mw4vr.dll` next to the game's executable**, loaded by the renderer once the device exists
   (`LoadLibraryExW`, altered search path). If it exports `MW4Hook_Connect`, that is called with the table and
   must return 1 *and* have registered a callback. Otherwise `MW4VR_Connect(1, device, callbacks)` is called –
   the legacy ABI of `vr.h` with two callbacks, `beginFrame` and `endFrame`.

The renderer skips way 2 when a callback is already registered. With the mod as the proxy, an `mw4vr.dll` is
therefore neither needed nor loaded.

### No setting

`mw4hook_readme.txt` and `mw4hook.ini` of v1.0.8 do not mention VR, the interface or `mw4vr.dll`; against
v1.0.7 the readme gained only a paragraph on Windows' compatibility settings. The DLL holds no ini key for it
either. The interface is always there; the presence of a client is the switch.

`MW4Hook_Version()` returns `"mw4hook 0.6"` – not the release's number. The table's `build` string is the one
to log.

## Build and tests on this branch

- `mod\build.bat`: builds `d3d11.dll` and `dinput.dll`; one warning (C4003 in `hooks.cpp`, too few
  arguments for the macro `DEFERRED_HOOK`).
- `tests\core_test.bat`: 1109 checks, 0 failed (1199 after the rebase onto `main`).

## The run on v1.0.8

The rebased build was installed beside v1.0.8 and run with `tools\e2e
un.ps1` (SteamVR's null driver, no
headset, a Mad Cat on Eaton - Merc Alley, 62 s of battle, eyes of 3200 x 3200):

- The mod connects: `api: mw4hook's interface, version 1, build 'mw4hook-api-1 Nov 25 2026 10:49:23'`, the
  host takes a far distance, the callback is registered, no hook of Direct3D.
- **26 checks, 0 failed**: both eyes in every battle frame (46 to 52 pictures a second with the null driver),
  never black, the same scene; our cockpit within the first frame, steady while the head turns, swaying with
  the steps (the pose comes from the interface); firing; the view from outside without our cockpit and back;
  the paused battle's menu as one screen with nothing of the HUD under it; the options' screen and back; our
  cockpit switched off and on.
- **Video (Ctrl+F5) with the interface:** 24.7 s recorded across walking, the view from outside, the paused
  menu and the options' screen - 6400 x 3200, HEVC with the game's sound, 1138 pictures, none left out. Frames
  looked at: both eyes with cockpit and HUD, the menu, the options' screen. 42 pictures a second while it ran.
- Told by the interface in the run: mission `eaton01_mercalley`, sun and ambient, fog 130..910 m with
  `fogCullSafe` 0 (the far distance of ours is what cuts).

Two things about the test itself, not the mod:

- v1.0.8 draws the paused battle's menu larger. The plan's click on "OPTIONS" hit "EXIT MISSION"; the default
  in `run.ps1` is moved (0.459 to 0.42 of the picture's height).
- With SteamVR's own windows (and an overlay tool started with it) in front, the game stood still after its
  first frame and no key reached it. `run.ps1` now keeps the game's window in front while it waits.

## Against v11.98: what the interface's way lacked, and what is closed

The branch is rebased onto `main` at v11.98 (two small conflicts). Every key and setting of v11.98 was traced
through the code for whether the interface's way reaches it; fourteen points were found. Twelve are closed or
turned out to be none (2026-11-30, runs on MW4Engine DX11 v1.0.8):

| # | Point | Now |
|---|---|---|
| 1 | `fov_scale` did nothing | the eyes' tangents times it, for the renderer, the layer and our cockpit alike |
| 2 | the lance orders menu, just opened, showed far ahead for some frames | held as on the mod's own way |
| 3 | the torso mark was raised only with monitors | raised with the game's cockpit too |
| 4 | `load_hold=0` not read; no fade; a world that never says "complete" stayed dark | `mcHoldStep` as on the mod's own way: dark at most 4 s, then the picture comes up in half a second |
| 5 | `menu_scale` did nothing | the paused menu's size against the fixed one (1.5 = as before); 0 leaves the menu over the HUD |
| 6 | the zoom window was not cut out of the monitors' picture | the small cameras' windows are told to `hudCamRect` |
| 7 | the game's cockpit after Ctrl+F11 | no gap: the renderer resets the setting each frame; the run shows the game's cockpit |
| 8 | the whole view zoomed (`zoom_scale`) | not there on v1.0.8: its zoom is a window in the HUD's picture, the camera's projection stays. The HUD's span is kept at the widest projection in case a host narrows it |
| 9 | `tracking=0`, `hud_layer=0` did nothing | the fixed screen (each eye's picture on a screen before that eye, the whole HUD on it); the whole HUD far ahead, going with the head |
| 10 | `water_both_eyes` not read | `SetWaterReflection` each frame, by the setting; the renderer takes it |
| 11 | a mech without a named profile had none | a profile is made by the mech's name; 15 of the 19 unnamed default profiles got their names (matched by signature with a played set) |
| 12 | "the cockpit stays on a look up out of a low one" (v11.98) | no gap: in the Raven, looking 60 degrees up, `cockpitView` stays and ours is drawn |

What was seen: the end-to-end run (26 checks, 0 failed); a video's pictures of the fixed screen, of
`hud_layer=0` with `fov_scale=0.8`, of the paused menu with `menu_scale=0`, of the zoom window (the game's zoom
key - on a German keyboard the key labelled Y, which the test plan must name). Also mended on the way: a video of the fixed screen was black
(`rec.cpp` did not look from the seat's reference with the interface).

Not seen: the fade after the hold; the lance menu's first frames; a monitor with the zoom window over its part;
the water mirrored in the right eye (no water in view on the map tried); a new profile being made (the game's
folder here holds 64 profiles, the most there can be). With `hud_layer=0` and monitors on, the monitors still
show their parts - the HUD's picture shows them a second time.

Still open - both need the renderer's author:

- **The size of the game's own cockpit** (`cockpit_scale` on a mech without a cockpit of ours, question 8).
- **Reading the mech's arms from the view from outside** (question 13). Arm files that exist are drawn.

Different from v11.98, on purpose or by the interface's nature: while the page of keys is up the game runs at a
twentieth of its speed instead of standing; `render_height` is the side of an eye's square picture on the mod's own way, and the eyes' pictures here are
as sharp as that (0: 2600; see "The eyes' view" below);
`double_draw`, `replay_right`, `mech_reproject`, `cam_*`, `hud_extra_width`, `cockpit_range_m` and the diagnosis
keys Ctrl+F6, Ctrl+F9, Ctrl+Shift+F11 have nothing to act on. The settings tool still lists them.

## The first flight in the headset (2026-11-30)

Played on Jungle - Light (Raven) and Eaton - Merc Alley (Mad Cat), Quest 3 over Virtual Desktop at 120 Hz,
3200 x 3200 an eye: everything worked. Two complaints: fewer pictures a second than v11.98, and in fast turns the
picture trails - "the eyes do not turn together". The log of that flight: 48 to 55 pictures a second in the
jungle (a video was being made all the while), 70 to 90 on Merc Alley.

What was found since:

- **Both eyes of a frame are drawn from one camera state.** A test run with the mech turning (`api: eyes in
  step?` in the log of a test run): the eyes' view axes are at most 0.03 degrees apart while the view turns up to
  2.8 degrees a frame. Both go to the headset in one `xrEndFrame`.
- **The eyes' pictures themselves do not trail.** Single pictures of the flight's video in a fast turn are sharp
  in both eyes. What is seen in the headset comes from showing each picture for two or three of the headset's
  120 refreshes while the mech turns - the runtime can make up for the head's movement, not for the mech's.
- **At this picture size the graphics card is the limit, on both ways.** mw4hook's own clock
  (`[d3d11] gpu_profile=1`), SteamVR's null driver:

  | | the interface | v11.97 |
  |---|---|---|
  | Jungle - Light, Raven: the card's time for a frame | 20.6 ms (eyes 10.5 + 8.8) | 22.9 ms |
  | ... pictures a second | 46.5 | 40.7 |
  | Merc Alley, Mad Cat: the card's time for a frame | 12.4 ms (eyes 5.8 + 4.5, the HUD 1.4) | 13.1 ms (the HUD 0.8) |
  | ... pictures a second | 82.8 | 76.1 |

  With the interface the render thread waits for the card 61 to 63 % of its time. The dearest parts of an eye in
  the jungle: lighting with SSGI 5.5 ms, the geometry 2 to 3.7 ms, SSAO 0.8 ms.
- Not explained: with Virtual Desktop as the runtime (the headset lying still) the interface was 2 to 13 %
  slower than v11.97 (the table below), with SteamVR's null driver it is 9 to 14 % faster. v11.97 spends 8 to
  16 ms of a frame in its own work at `Present` under the null driver - a wait that Virtual Desktop does not
  cause. The two runtimes cannot be compared with each other; which of the two the headset sees needs runs with
  the headset connected.
- A lead on the mod's side: the HUD's picture is 3900 x 3900 with the interface (three times the window's), and
  it is copied four times a frame (kept for the frame's end, for the monitors, for the paused menu, into the
  headset's image).

## Timings against v11.97

Measured on 2026-11-30 as in [PERFORMANCE.md](PERFORMANCE.md#measuring) (`run.ps1 -Runtime active -Perf -Map <n>
-Seconds 35 -Keys "8:W:25"`): MW4Engine DX11 v1.0.8, Virtual Desktop's OpenXR at 120 Hz, 3200 x 3200 pixels an
eye, a Mad Cat walking, the same `mw4vr.ini` (`replay_right=2`) for both. The headset was connected but not on a
head, so no frame waited for it (`xrWaitFrame` 0.0 ms): the numbers are what each way costs, not what a headset
shows. Two rounds, the two builds in turn on each map; the mean of both rounds:

| Map | v11.97, its own way | | the interface | | |
|---|---|---|---|---|---|
| | pictures a second | a frame (ms) | pictures a second | a frame (ms) | |
| 33 Tharkad - Resupply | 83.9 | 11.92 | 82.2 | 12.18 | -2 % |
| 2 Eaton - Bandit Hideaway | 50.3 | 19.88 | 53.3 | 18.77 | +6 % |
| 13 New Exford - Storm Patrol | 50.3 | 19.92 | 47.4 | 21.13 | -6 % |
| 1 Eaton - Governor's Mansion | 71.4 | 14.02 | 65.3 | 15.33 | -9 % |
| 16 Styk - Reinforcement | 69.7 | 14.36 | 63.7 | 15.71 | -9 % |
| 24 Hesperus II - 'Mech Works | 93.7 | 10.67 | 90.3 | 11.08 | -4 % |
| 48 Jungle - Heavy | 61.4 | 16.28 | 56.2 | 17.80 | -8 % |
| 0 Eaton - Merc Alley | 93.0 | 10.76 | 81.3 | 12.30 | -13 % |

- With the interface a frame is 0.3 to 1.5 ms longer on seven of the eight maps and 1.1 ms shorter on one. The
  two rounds of a map and build differ by 0.5 ms at most, so only Tharkad's difference lies within that.
- The slowest frames (95th percentile) lie 1.2 to 2.5 ms above the mean either way; neither stutters more.
- The mod's own work at the frame's end is the same (0.65 to 0.9 ms). Its hooks of the draw calls (0.8 ms, 1.6 ms
  on Bandit Hideaway) are gone with the interface; what the renderer needs to draw both eyes itself is more than
  that on most maps.
- Not known: where the interface's time goes. The parts `perf.cpp` records there (an eye's time from the frame's
  begin to `EYE_DONE`) do not add up to the frame (on Bandit Hideaway they are longer than it), and the system's
  `Present` is not timed without the Direct3D hooks. That wants mw4hook's own clocks (`[observer] timing=1`,
  `[d3d11] gpu_profile=1`) or a mended record.
- Not measured: with the headset on a head (frames paced at 90 or 120 Hz), other mechs, a battle with enemies,
  Concourse Pro (not startable by code).

## Not verified

- A headset: every run used SteamVR's null driver. Nothing was looked at through lenses - sizes, distances,
  comfort, the frame rate at the headset's rhythm.
- A video begun in a menu before a battle (the flat screen), and where the video's red light lies under the
  paused menu or the page of keys.
- Other mechs, a mission's start and end.
- The table's entries were matched to their names by position, with the three checks above; those the mod
  calls behaved as named in the run.

## What is missing for a switch

1. **Done since (2026-12-02): a description of the interface of the mod's own**, `mod/src/mw4hook_api.h` - the
   fields in their order, the functions' order in the table, the numbers; the notes are ours. Checked field by
   field against the renderer's header (sizes and offsets, 32 bit) and by assertions in the file; the branch
   builds from a fresh clone. Before: the SDK header was not in the repository. `mod/include/mw4/` is excluded locally; a fresh clone and the
   pipeline could not build this branch. The v1.0.8 archive contains no header and no SDK document either – only
   the binary interface. Question 1 (may the header be committed?) decides this. Without a yes: a header of our
   own, written from the published layout.
2. **Done since: the branch is rebased onto `main` (v11.97).** The 22 commits before its old merge with
   `main` became one; the ten after it follow. Conflicts were small (the header list, the version line, the
   page of keys' declarations, the list of shader compiles). It builds, and the tests pass (core: 1199 checks;
   Python: 150 tests). Not looked at: whether what `main` gained since behaves with the interface. Video
   recording (`rec.cpp`) is wired to the interface since (`vrApiEnd`, the key in `apiFrameEnd`) and records.
3. **A look through a headset.** (The end-to-end run without a headset and the timings against v11.97 are
   done, above: the interface is 2 to 13 % slower on seven of eight maps. Where its time goes is not known.)
4. **What the interface does not give** (the mod still helps itself, or the feature is gone):
   - the player's mech by name – still read from the game's memory (question 12);
   - the mech's own arms and weapon pods – captured through the Direct3D hooks, which do not exist beside the
     interface (question 13);
   - the paused battle's menu without the HUD under it – subtracted from the last battle frame (question 11);
   - whether the cockpit lies in a shadow – guessed from the eye's picture (question 10);
   - a size of its own for the game's cockpit on mechs without a replacement mesh (question 8);
   - video recording, the whole page of keys and the lance orders menu were written for the mod's own way
     after this branch left `main`; all three are untried there.
5. **A fallback:** an older renderer (v1.0.7 and before) has no `MW4Hook_GetApi`. Either the mod's own way
   stays in the DLL for those, or the mod requires v1.0.8 and shows the game flat otherwise.

## What the mod can drop with the interface

Once the interface is the only way (no fallback to the mod's own):

- **Everything pinned to one build:** the check of the PE time stamp and image size, the fixed offsets with
  their guard instructions (fog, picture size, output window, cursor mapping, the water reflection's byte), the
  overwritten frustum planes – `mw4hook_abi.h` and its test.
- **The right eye by replay:** recording the left eye's draws and repeating them with shader constants
  rewritten by name, the instance records, the clutter's view buffer; the second way (the game drawing both
  eyes) with it. The hot-patched draw slots of the immediate context go too.
- **The label tricks:** frame phases, "the map is complete", "made once a frame" and the tonemap's place read
  from the beginnings of annotation labels.
- **Shaders known by hash:** the replaced screen-space vertex shader, the small camera's backdrop.
- **The HUD cut out of the frame**, with its special cases for the pause menu's sheet and wide hint boxes: the
  HUD arrives as a picture of its own.
- **The mod's own fog cull** in the camera element: `SetFarDistance` takes the same distance.

What stays: OpenXR (`vr.cpp`), the cockpit and arms of our own (`mw5.cpp`, drawn in `WORLD_DONE`), sway, the
page of keys, the test run's record, input (`dinput.dll`), and `api.cpp`.

## Open questions for the author

1. May `hook_api.h` and `vr.h` be committed to the mod's public repository, unchanged and with your notice?
   (The v1.0.8 archive has no header; where is the SDK meant to be fetched from?)
2. Is version 1 as shipped in v1.0.8 frozen – later additions only appended, announced by `size`?
3. Is the proxy calling `MW4Hook_GetApi` a supported way to connect for good, or should a client move to
   `mw4vr.dll` with `MW4Hook_Connect`? The mod needs the proxy only for its own way.
4. `SetCullFrustum` and `SetRenderSize` are `NULL` in v1.0.8 – planned, or dropped?
5. Still open from the first letter: 8 (cockpit scale), 9 (one traversal for both eyes), 10 (shadow
   at the cockpit), 11 (pause menu without the HUD), 12 (the mech's name), 13 (the own mech from the seat).

## Next steps

1. Ask question 1; meanwhile decide between the author's header and one of our own.
2. Done: video recording wired into `vrApiEnd`, and the end-to-end run on v1.0.8.
3. Play it in the headset. The performance runs against v11.97 are done; next there: find where the
   interface's frame spends the extra time (mw4hook's own clocks), and mend `perf.cpp`'s parts for it.
4. Decide the fallback (point 5) and what happens to the features of point 4.
5. Only then: a pull request that makes the interface the default on v1.0.8, and a second one that removes
   the mod's own way if no fallback is kept.

## Against v11.98 with the headset connected (2026-12-01)

Virtual Desktop's runtime, the headset connected and lying still, eyes of 3200 x 3200, 35 s of walking, each run
twice in turn (the two rounds agree within 1 %). Frames a second, and the graphics card's time for a frame by
mw4hook's own clock (`[d3d11] gpu_profile=1`):

| | interface | v11.98 | |
|---|---|---|---|
| Jungle - Light, Raven | 48.3 / 48.2 | 52.7 / 52.1 | -8 % |
| ... the graphics card | 19.5 ms | 17.7 ms | +1.8 ms |
| Merc Alley, Mad Cat | 79.0 / 78.7 | 90.3 / 89.8 | -12 % |
| ... the graphics card | 13.4 ms | 10.9 ms | +2.5 ms |

So the first flight's impression holds: through the interface the mod is slower than v11.98. The runs through
SteamVR's null driver said the opposite, and are no measure for this comparison.

Where the graphics card's time goes (Merc Alley, both eyes together):

| | interface | v11.98 | |
|---|---|---|---|
| SSAO | 1.78 ms | 1.07 ms | +0.71 |
| SSGI: sector visibility, temporal | 2.87 ms | 2.34 ms | +0.53 |
| lighting resolve | 2.25 ms | 2.05 ms | +0.20 |
| the cockpit and what else the mod draws in the eyes | 1.22 ms | 1.18 ms | +0.04 |
| the HUD | 1.05 ms | 0.38 ms | +0.67 |

- The HUD was ours: its target was the next whole multiple of the window's size, 3900 x 3900, against v11.98's
  3264 x 3200. It is as high as an eye's picture now (3200 x 3200): 0.50 ms on Merc Alley, 0.39 ms in the
  jungle. The frame rate gains about 1 % (48.8 and 79.5 a second).
- The rest lies in the renderer's own passes over the eyes' pictures (SSAO, SSGI, the lighting, the bloom): the
  same passes over the same 3200 x 3200 cost a quarter more. The cause is the eyes' view, and it was ours:

### The eyes' view: narrower here, so the same pixels were finer and dearer

v11.98 draws each eye's picture symmetric - the wider side of each axis to both sides (vr.cpp: "symmetric per
eye"), for a Quest 3 the tangents 2.752 x 2.856. On the interface the picture spans the headset's own view,
2.215 x 2.394 (tangents left -1.376, right 0.839, up 0.966, down -1.428). At 3200 x 3200 both, the interface's
picture was 24 % finer a degree across and 19 % up and down: sharper than v11.98, and every pixel of it lies in
what the headset shows, where v11.98's outer fifth is mostly sky and cockpit that the passes leave early.
(The game camera's projection is not the cause: 0.829 on both ways, the eyes' own 0.835.)

The eyes' pictures are now as much smaller as their view is narrower (core.h: mcEyeSide; vr.cpp: vrApiEyeSize):
2576 x 2682 at `render_height=3200`, a third fewer pixels, as sharp as v11.98's. They are made anew once, with
the first poses - the headset's view is not known before. The HUD's target keeps `render_height`.

Measured the same evening, Virtual Desktop, the headset connected (it paced at 90 a second by then):

| | interface, 2576 x 2682 | v11.98, 3200 x 3200 | |
|---|---|---|---|
| Jungle - Light, Raven | 67.4 a second | 54.3 | +24 % |
| ... the graphics card | 14.1 ms | 17.1 ms | -18 % |
| Merc Alley, Mad Cat | 89.2 a second (the headset's 90: it waits 5.8 ms a frame) | 81.0 | |
| ... the graphics card | 9.6 ms | 12.5 ms | -23 % |

The judged test run through Virtual Desktop passes with the smaller pictures (24 checks). Not seen in the
headset yet: whether the picture is as sharp as v11.98's to the eye. Who wants the sharper picture of before
sets `render_height` a quarter higher (4000) and pays what it cost.

## v11.101 taken over: the picture carried on (`world_turn`) on the interface (2026-12-02)

v11.99 to v11.101 were made on the mod's own way ([PERFORMANCE.md](PERFORMANCE.md), "Below the headset's rate"):
`render_height=auto`, `half_rate`, and `world_turn` with the cockpit's mask - a thread of the mod's own that ends
a frame every display period and draws each eye's picture anew, the world turned and shifted with the mech. This
branch has all of it now, and the interface's way uses it:

| | The mod's own way | Here |
|---|---|---|
| The camera's turn and way between two frames | the game's camera matrix, read by the camera hook | `mainCamera.view` at `FRAME_BEGIN` |
| The cockpit's mask and the world's distance | the pass's depth buffer, found by the hooks | `depth` / `depthSrv` at `WORLD_DONE`, after our cockpit is drawn |
| The eyes' pictures | copied into the shared textures at `Present`, under the lock | the renderer draws straight into them, a whole frame long and not under the lock: a fourth set of textures, so that one is always free |
| When the graphics card is done with a frame | the game waits for it at `Present` (an event query) | a fence shared by both devices (Direct3D 11.4) tells the thread; the game is held back only while two frames wait |
| `render_height=auto` | the game renders at the runtime's height | the eyes' pictures are the runtime's recommended size as it is (not made smaller for the view again) |
| `half_rate` | | the same measurement and switch |

What moves in the views from outside is told another way here: not by the game's shader constants (only the hooks
see them) but by the renderer's own motion of the picture (`motion` at `WORLD_DONE`). Where a pixel went another
way than the camera's own step takes a point that stands at its depth - more than 3 pixels of a picture 2576 wide
off - it has moved and stays as it was drawn; the rest of the world is turned and shifted. For every pixel, not a
disc about an object's origin. Measured in the third person (the mask read back, `[debug] level=1`): the mech
standing, nothing of the picture counts as moved (0.0 %); the mech walking and turning, 0.5 to 1.2 % - the mech.
Not seen in the headset; what a moving thing uncovers behind it is not looked at.

**What moves is carried on by its own way** (`[vr] world_move=1`, 2026-12-02; the laptop, RTX 4070, Virtual
Desktop at 90 Hz and 2688 lines). Until here a thing that moves stayed as it was drawn from outside, and from the
seat it was carried on as if it stood: other mechs, vehicles and helicopters doubled as they crossed the view.
A first try on the mod's own way (branch `trial/object-motion`) told each moving object by a disc about its
origin and failed in the headset - the parts' discs overlapped. Here the renderer's motion tells every pixel:

- The game's side (`mask.cpp`, `ps_mv`): for each eye a picture half as large, 16 bit floats - a pixel's own
  way, which is the renderer's motion less what the camera's own step makes of a point that stands at its depth
  (more than 1 pixel of a picture 2576 wide, else nothing), and a 1 beside it. The cockpit and the arms are
  left out. It goes to the thread in a shared texture beside the mask's.
- The thread makes smaller copies of it once a frame (each half the one before: the ways times their share,
  summed), and for every pixel of the picture shown looks where its picture was drawn - turned and shifted as
  the world is, and if a moving thing was drawn there, that thing's way times the time since further back. The
  way is the mean of what moves about the place (a copy a quarter as large), not the one pixel's; and such a
  pixel is taken whole, not mixed from its neighbours - with each pixel's own way and mixed, the mech the camera
  follows stood soft in the third person (seen in the headset).
- Where nothing moved but something moves near by (the copy a sixteenth as large), the thing's front may have
  come here: tried with the mean way there, taken if the place found is of a moving thing.
- Whether a pixel is taken whole or mixed from its neighbours goes by how far it has gone from its place (less
  than half a pixel: whole; a pixel and a half: mixed), for the world's pixels too - not by whether it counts
  as moving. At a mission's end, the camera flying about the mech that stands, the mech flickered (seen in the
  headset, 2026-12-03): its pixels were now just above the mark for moving and now below, and taken now whole and
  now mixed.
- A pixel of the half picture moves if any of the four it covers does, or one beside them (the mean way of
  those). With one of the four asked alone, the rim of the mech the camera follows fell through where that one
  was the ground behind it, and stayed where it was drawn while the mech went on: a thin line beside its arms in
  every picture carried on, a flicker at its edges (seen in the headset and in its recording, 2026-12-03).
- The mask's distance for the world is the nearest of a pixel and the eight about it. The picture's edges are
  smoothed and the depth's are not, so a thing's rim is mixed into a pixel whose depth is the ground's behind;
  shifted by that, the rim of a mech that stands stayed back as the camera flew about it at a mission's end - a
  thin line along its edge (the headset's recording, 2026-12-03). Not seen at a mission's end since.
- What moves is what goes more than a pixel a frame and faster than 0.75 m a second across the view, in the
  world; from there to 1.5 m a second a growing share of its way is carried on, above that all of it. (One
  limit of 1.5 at first: a mech that turns stands in the world about the place it turns on, and had a hole
  there - a shoulder, an arm not carried on for some frames, its edge flickering beside what was; the same on
  an artillery vehicle in the headset's recording. `world_move=2` colours what is too slow as well, by its
  share of the lower limit - white above 2/3, magenta above 1/3, cyan above 1/6 - and showed the hole as rings
  and the plants near the ground at a quarter to three quarters of a metre a second, the boughs below an
  eighth. With the share the rings run from red through yellow and green into a small spot not carried on;
  some of the fastest plants are carried on by under two pixels. Four recorded runs, 2026-12-03; not yet
  looked at in the headset.) The renderer tells the wind in the plants as motion too: a bough right before the camera goes many
  pixels a frame and a third of a metre a second. Carried on by that swaying, the trees jumped and the plants
  about a mech flickered (seen in the headset at 3072 x 3264 an eye and 20 pictures a second, 2026-12-03;
  `world_move=2` colours what is carried on, and showed boughs and ferns coloured with the mech standing).
  With the mark by speed nothing of them is coloured (one recorded run, the mech standing in a tree).
- A thing's way is the mean of what moves about it at about its own distance (within 4 %), not a smaller
  copy's of the ways: where a mech's leg passes before the other, each took a part of the other's way.
- A moving thing is looked for by its own distance all the way, beginning at a place of it: where the pixel's
  picture came from as the world's, the pixel's own place, or what the mean way near by points to. Looked for by
  the distance of whatever lay at the place tried - as the world is - the mech the camera follows doubled again
  from outside (seen in the headset, 2026-12-03): with the camera going across the view the world behind the
  mech is shifted far less than the mech, and the search ended beside it. Not reproduced in a recording (the
  test's views and a head turned by the plan showed no doubling before the change either); after it the
  recordings are as clean as before, the game's rate the same.
- Where a thing has gone on from, the picture beside it stands in.

Measured in recordings of the headset (a Mad Cat walking and turning by a plan, the headset lying): from the
seat the world stands still in 8 % of the frames, in the third person in 12 % and the mech's jump from frame to
frame is 3.0 px (4.6 as the game draws it); the game makes 30 to 37 pictures a second with it as without; what
moves was carried on in 880 to 900 of 900 periods. In the headset: helicopters no longer double. The soft mech
mended, by a recording the next morning (the Laplacian's variance over the mech's part of the picture, a mean of
800 frames): 119 with each pixel's own way and mixed, 165 with the mean way and whole pixels, 144 with what moves
left as it was drawn; the frames one by one show the mech crisp and whole. Not seen in the headset by an eye yet.
Not done: a moving thing slower than that pixel a frame counts as standing; what is drawn without depth
or through glass has no motion of its own.

The mech's arms are in the mask since (their place in the picture with the view's axis where the headset has it;
tested against the depth the renderer tells). `[debug] level=1` tells every 600 frames what the left eye's mask
holds: in a Mad Cat looking ahead 43 to 66 % cockpit and no arm - its pods lie behind the seat -, the head turned
140 degrees to the right 3.2 % right arm, to the left 0.7 % left arm. Not seen in the headset.

Measured through Virtual Desktop at 90 Hz (Quest 3, RTX 5080, Jungle - Light, a Raven walking and turning by a
plan, `[debug] level=1`, one run each):

| `render_height` | `world_turn=0` | `world_turn=1` | `world_turn=2` (the thread alone) | `world_turn=1`, `cockpit_mask=0` |
|---|---|---|---|---|
| 3200, the game waiting for the card after each frame | 70.6 pictures a second | 57.3 | 58.3 | 58.3 |
| 3200, with the fence | | **65.5** | | |
| 4000, waiting | 50.5 | 39.8 | | |

- The thread ends 87 to 90 frames a second; the world's jump from one display period to the next while the mech
  turns is 0.02 to 0.11 degrees with the turn and 0.47 to 0.90 without (the `turn:` line); the mask is there in
  every frame, the cockpit's step and the camera's way are known.
- Waiting for the card it cost a fifth of the game's rate here, and that was the hand-over itself - the thread
  alone cost as much, the mask and the turned pictures nothing to speak of. The mod's own way lost a tenth on the
  same map and machine (56.6 to 51.6, `api=0`).
- Where it went: not the thread's copies (without the HUD's, without the eyes', without both: 57.8 to 58.3), not
  its priority on the card (57.6) - the game's wait for the card to be done with the frame before (without it,
  the frames called done at once: 65.7, the picture 24 ms old and not 38). The renderer's own clock said the same:
  18.2 ms of the card a frame against 14.7, the difference spread over its large passes.
- So the thread is told by a fence, and the game no longer waits to find out: 65.5 pictures a second, a
  fourteenth below `world_turn=0`; every picture shown one or two periods, none left out, 33 ms from a frame's
  start to the headset. (Not held back at all, the third frame took the second one's place before the card was
  done with it - 190 of 660 frames in ten seconds never shown; so the game waits while two frames wait.) The mod's
  own way gains nothing by the fence (50.9) and keeps its query.
- With the wait for the graphics card at the frame's beginning - the first try - it was 33.9 at 4000: the card
  stood idle while the game made the next frame.
- The judged test run through Virtual Desktop with `world_turn` on: 24 of 24, with the fence too.
- **Where a frame's time goes, and a wrong table mended** (2026-12-02, 120 Hz, the game at 55 pictures a second):
  the performance run's table told 10 ms for the left eye, the sampler a fifth of its samples there. The sampler
  was right. The camera hook of the mod's own way was installed beside the interface (`vrReadIni` installed it
  whenever `source_camera` is on) and timed the game's whole camera pass as the left eye's, on top of the
  interface's own times. It is not installed there any more - nothing of the mod's own way runs beside the
  interface now, as the SDK asks -, and the judged run still passes 24 of 24. Table and samples agree since:

  | Part of a frame of 18.0 ms | ms | Samples' share of the time |
  |---|---|---|
  | The left eye, with what both eyes share (`FRAME_BEGIN` to its `EYE_DONE`) | 4.1 | 22 % |
  | The right eye | 2.3 | 13 % |
  | Our work in the callbacks, the wait for the headset | 0.9, 0.3 | |
  | The renderer beside the eyes (HUD, small cameras, `Present`, the game's own work) | 10.5 | 65 % together |

  Of the time beside the eyes 84 % is the render thread waiting in `ntdll.dll` (three quarters at one place):
  the processor's part of a frame is some 7 ms, the rest it waits. What it waits in: the renderer's `Present`.
  The sampler keeps the top of the thread's stack with a sample since, and names who called a wait
  (`mw4vr_perf_samples.txt`): 69 % of the time beside the eyes, 7 ms a frame, is `ZwWaitForSingleObject` under
  `WaitForSingleObject`, called by the system's `d3d11.dll` inside the swap chain's `Present` (`dxgi.dll`), which
  `mw4hook.dll` calls - Direct3D holding the game until the graphics card has caught up. The game is bound by
  the card here, not by the processor. (Next after it: 2 % waiting for the lock of world_turn's thread.)
  The renderer already lets one frame at most queue for the card (`GetMaximumFrameLatency` tells 1): set to 1
  again nothing changes (58.8 pictures a second, 36 ms from a frame's start to the headset), with 2 the picture
  is 49 ms old at the same rate. So there is no setting of the mod's for it.
  `[debug] level=1` logs every 600th frame's phases with their times.
- Not seen in the headset by an eye yet. And in the test's run the mod's own way (`api=0`, this branch and v11.101
  as released alike) turned nothing on: no mask in any frame, the camera's way never known - not looked into.
