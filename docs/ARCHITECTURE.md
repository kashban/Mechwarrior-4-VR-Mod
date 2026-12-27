# How the mod is built

For somebody who wants to read or change the code. What the mod does for a player is in the [README](../README.md).

## The situation

MechWarrior 4: Mercenaries is a 32-bit program from 2002. *MW4Engine DX11* (`mw4hook.dll`, another author's work)
replaces its renderer with a Direct3D 11 one. MW4VR is a third party in that process: a `d3d11.dll` in the game's
folder, loaded in place of the system's, that passes every call on to the real one and watches - and at some
points changes - what goes through.

```
MW4Mercs.exe ── mw4hook.dll ──► d3d11.dll (MW4VR) ──► the system's d3d11.dll
   the game       the renderer      this mod              Direct3D
                                        │
                                        └──► the OpenXR runtime (the headset)
```

Nothing of the game or of mw4hook is changed on disk. In memory the mod patches a few places of both (below).

## A frame

1. The game calls its camera (`CameraElement::Draw`). The mod has redirected that call (`cam.cpp`): it runs the
   camera twice, once for each eye, each time with the camera's matrix moved by that eye's pose in the headset.
   mw4hook culls, lights and draws the world from there, so everything follows the head.
   (With `[vr] replay_right=1` it runs the camera once, for the left eye, and repeats every draw of that
   pass for the right eye itself - `replay.cpp`; mw4hook's work for a pass is then done once a frame.)
2. While an eye's pass runs, the mod sees every draw (`draws.cpp`). Draws of the game's old
   "CPU path" (vertices already transformed: the cockpit) get a replacement shader, and where the game draws its
   cockpit the mod draws a cockpit mesh of its own instead (`mw5.cpp`).
3. After each pass the picture is copied to that eye's texture (`hud.cpp`, `eyeGrab`).
4. The game draws its HUD. The mod has replaced the render target for that pass with a transparent texture of
   its own (`hud.cpp`), so the eyes' pictures hold the world alone.
5. At `Present` (`vr.cpp`, `vrOnPresent`) the two eye textures go to the headset as a projection layer, and the
   HUD's texture as flat layers fixed to the mech: parts of it on the cockpit's monitors and glass, the cross-hair
   far ahead. Then the head's pose for the next frame is asked for.

## The files

Every part of the mod is a unit of its own in `mod/src`: `x.cpp`, and `x.h` with what the other units use of it -
types, the variables they share (`extern`), functions. What a unit keeps to itself is `static` in its `.cpp`.
`mod.h` includes the system's headers, `core.h` and every unit's header in the order in which they build on each
other; each unit includes `mod.h` and nothing else. (So a header is not meant to be included alone.)

The units share state through those variables: what the game has bound, which eye a pass is for, the head's pose.
All drawing happens on the game's one render thread, so that state is not locked; what other threads touch (the
log, the shaders' table, the contexts' table) has a mutex. With `[vr] world_turn` one more thread hands the frames
to the headset (`vr`): it has a graphics device of its own and never touches the game's - the game's thread fills
shared textures and tells the layers under one lock, which the thread holds from `xrBeginFrame` to `xrEndFrame`.
(The game's device must not be made safe for two threads: its context then no longer goes through the hooks.) The build optimises across the units at link time
(`/GL`, `/LTCG`), so a call between two of them costs what a call inside one file costs.

| Unit | What it holds |
|---|---|
| `main` | The DLL's entry points (`DllMain`, `D3D11CreateDevice` as the game calls it), which methods of a device and a context are hooked, the hooks of mw4hook's annotation labels, of the swap chain and of the mouse. |
| `base` | The ground the others stand on: the log, the real `d3d11.dll` and the exports passed through, the patching of vtable slots, what is known of every shader. |
| `state` | What the game has done so far, per device context: what is bound (shaders, constant buffers, render targets), which label it is inside. |
| `view` | The renderer's constant buffer 'View': the projection and the camera's axes read from it, which eye a frame is for; the capture of one frame for diagnosis. |
| `hooks` | The hooks of the device's and the context's methods, and what happens at `Present`. |
| `draws` | The draw calls, hooked in Direct3D's own code: the replacement shader for the CPU path, the HUD's wide pass, the pause sheet; the hooks of render targets and viewports. |
| `mw4hook_abi` | Everything known about the insides of `mw4hook.dll` and `MW4Mercs.exe`: addresses, offsets, shader hashes, label names (all in the header) - and the check that the builds are the known ones. A new build of either means changes here only. |
| `core.h` | The arithmetic and the decisions, free of Windows and the game: matrices, frustum planes, which part of the HUD goes where, what a cockpit file may hold. **The only part the tests can reach** - what can be decided without Direct3D belongs here. |
| `head` | The head's pose as a change of the camera. |
| `cam` | The camera hook: both eyes drawn in every frame. |
| `replay` | `[vr] replay_right=1`: the game draws the world for the left eye alone, and each draw of that pass is made a second time for the right eye - into twins of the pass's targets, with the constants that hold the eye's view worked out anew. `replay_right=2`: that, or the game drawing both eyes, whichever is faster where the battle is. |
| `mech` | Which mech's cockpit this is (a profile for each), the cockpit's sway with the mech's steps, whether the camera sits in the mech or looks at it from outside. |
| `hud` | The HUD pass drawn into a texture of our own; the eyes' textures. |
| `vr` | OpenXR: the session, the swap chains, the layers of a frame, the settings in `mw4vr.ini`, the hot keys for seat and sizes. |
| `mw5` | A cockpit mesh of our own (`.mwc`): loading, drawing, its monitors, the HUD's parts on its glass, the hot keys that place them. |
| `arms` | `[vr] arms=1`: the player's own mech beside the cockpit. Its parts are read once from the picture seen from outside (the parts' constant buffer and vertex buffers), kept in `mw4vr_arms\<mech>.mwa`, and those beside or above the seat are drawn with the cockpit; the arms go forth and back with the sway's steps, and an arm turns to a glance's side as the game turns it (read from the game's own mech, `mw4hook_abi.h`). The game's own mech is left out of the picture then: by the renderer where its interface can (`docs/mw4hook_api_20261218.md`), else by the mod. |
| `cross` | The cross-hair taken out of the HUD's picture by its colour, as a layer of its own; the box on a target found in it by its shape (`mark_move`; shaders in `mark_hlsl.h`) and handed to `world_turn`'s thread, which lays it over the eyes' pictures, turned with the world. |
| `mask` | The mask of each eye's picture, told by depth: what is the cockpit and how far the world is. With `world_turn` the thread in `vr` turns and shifts the world by it and leaves the cockpit. |
| `sway`, `note`, `help`, `shot` | The sway's values for its users, and the cockpit's place read where the game hands its cockpit to its renderer; a line of text in the headset; the page of keys (Ctrl+F1); pictures for diagnosis (Ctrl+F12). |
| `sound` | `[vr] sound_keep`: objects of the mod's in front of the game's DirectSound. The game ends when a call of DirectSound fails, and all of them do once the audio device is gone (a headset's, when Virtual Desktop ends the connection). They keep every sound's data and state, play on by the clock without a device, and make everything anew on Windows' default device. The game has opened its sound before the mod is loaded: the device, the primary buffer and the listener are taken over as the renderer makes its device; sounds in use by then keep the game's pointers, and DirectSound's methods for them lead to the mod's objects. |
| `rec` | A video of both eyes with the game's sound (Ctrl+F5): the frame's layers drawn side by side into a texture shared with a device of the video's own, where Media Foundation's writer hands it to the graphics card's HEVC encoder on a thread of its own; the sound from this process's loopback. No picture passes through the processor's memory, and the render thread never waits for the encoder. |
| `e2e` | The test mode for the end-to-end test: only with `MW4VR_E2E` set, plays a plan of keys and records every frame. |
| `perf` | For a performance run of that test: every frame's length and the time of its parts, and where the render thread is ([PERFORMANCE.md](PERFORMANCE.md)). |
| `eye_tl_vs.hlsl` / `.h` | The replacement vertex shader for the CPU path. |
| `vtidx.c` | The positions of methods in Direct3D's vtables, taken from the SDK's own C declarations. |
| `inset`, `between`, `pad`, `fast`, `water`, `acm` | For a headset of its own (below): the eyes drawn small with a sharp middle; a picture between two of the game's while the mech turns; the controllers as keys, mouse and joystick; a fast clock, a quiet message queue and a watchdog for a thread that sleeps too long; plain water; the cockpit's corner shade kept on disk. |
| `mod/dinput/dinput.cpp` | A second, small DLL: `dinput.dll` in front of the system's, which leaves out one class of devices that crashes the game on some PCs - and, for a headset of its own, can show the game the controllers' sticks as a joystick with eight buttons (`JOY1` to `JOY8` in `[controllers]`; `[input] controller_stick`). |

## On a headset of its own

The game, MW4Engine DX11 and the mod also run on a Quest 3 alone, in WinlatorXR (Wine, FEX and DXVK on Android),
whose 32-bit OpenXR runtime hands the eyes to the headset. That is a third way beside the PC's 2D and VR: everything
it needs is behind switches that are off as the mod comes, and `defaults/quest/mw4vr.ini` and `mw4hook.ini` hold
what is set there, each switch with a line on why. The processor is emulated and the headset's own app draws on the
same graphics chip, so most of these switches spend less of either: the eyes drawn at 800 lines with a sharper middle
(`inset`), the frame handed to the chip in pieces (`gpu_split`), a clock that does not call the system
(`fast_clock`), quality steps of its own (`steps=quest`, `PERFORMANCE.md`), plain water (`water_plain`), the sound
decoders kept loaded (`acm_cache`), the mod's compiled shaders and the shade reckoned for a cockpit kept in files
(`cache`, folder `mw4vr_cache`: a file's name is the sum of all it was made from, so none is ever out of date; the
folder may be deleted at any time). `turn_between` hands a
picture over between two of the game's while the mech turns, the world turned on by half a step; `host_renew` works
round a runtime that loses one of its images now and then. `menus_in_eyes` draws menus, films and
the loading into the eyes' pictures as well: the headset is in VR from the main menu on, not switched to it at each
mission's start. The headset's controllers are the game's keys, mouse and
joystick (`pad.cpp`); what each button does is told by a page of its own in place of the keys' (`padHelp`, made from
the settings in force; X and Y held).

`tools/setup/mw4vr_quest.ps1` (the setup's button "Quest...") copies the player's game with the mod to the headset
over adb and sets those settings there. In the headset's container `tools/quest/mw4vr_quest.cpp` (`mw4vr_quest.exe`)
puts a shortcut on its desktop that brings the graphics driver, DXVK and the rest along, and then starts the game:
it has Wine take `version.dll` and `dinput.dll` from the game's folder, names the runtime to the game
(`XR_RUNTIME_JSON`) and keeps what the game writes to the registry, which the app would lose when it ends the
container. `tools/quest/run.py` runs the end-to-end test there, unattended, with `mw4run.exe` in the container.

## How the mod gets between the calls

- **The proxy.** The DLL exports what `d3d11.dll` exports and loads the real one from the system folder by its full
  path. The device and context it hands back are the real ones.
- **Vtable hooks.** For the device and each context, slots of the vtable are replaced by the mod's functions
  (`hooks.cpp`, installed in `main.cpp`), which do their work and call the original.
- **Hot patches.** mw4hook rewrites some vtable slots itself, so for the draw calls the mod patches the first
  bytes of Direct3D's own functions instead (`HP_Draw` and its siblings).
- **Two patches in the game and mw4hook.** The camera's call (`cam.cpp`) and the clocks while the help page is up
  (`help.cpp`). Both check the bytes they expect before they write, and both are switched off for a build that is
  not the known one.

Every patch makes its bytes writable, writes, and puts the protection back.

## What comes from outside

Cockpit files (`mw4vr_cockpits\*.mwc`) may come from a stranger; settings (`*.ini`) are the user's. Neither is
trusted: sizes, counts and names are checked before they are used (`core.h`: `mcGroupBytes`, `mcScreen`,
`mcNameOk`). The mod opens no network connection and starts no process. Details: [security-check.md](security-check.md).

## Tools

| | |
|---|---|
| `tools/vr_screens.py` | Reads where the MechWarrior 5 mod MechWarriorVR places a cockpit's screens (target, map, weapons ...) out of that mod's blueprints - cooked Unreal Engine 4.26 packages from the player's own installation - and hands them to the converter as monitors. |
| `tools/cockpit_convert.py`, `convert_all.py` | A cockpit exported from MechWarrior 5 (glTF, by UE Viewer) becomes a `.mwc`. Nothing of MechWarrior 5 is in the repository or the package - the player converts their own copy. |
| `tools/setup` | The setup's window (PowerShell): installs the mod into the game's folder, exports and converts cockpits. |
| `tools/start` | Starts the game without the administrator prompt. |
| `tools/trees` | Card trees for mw4hook's terrain clutter, made from Poly Haven's plants (CC0). |
| `tools/ci` | The repository guard (nothing of MechWarrior 5, no private data) and the AI review. |
| `tools/e2e` | The end-to-end test's runner and judge (see Tests). |
| `tools/video` | `youtube3d.py`: a video of the mod (both eyes at full size) made into a VR180 video (or a flat 16:9 one with depth, or an ordinary one of one eye) with ffmpeg, and the boxes that mark an .mp4 as 3D. |
| `tools/security` | The security checks the pipeline runs. |
| `tools/package.ps1` | Puts the release package together. |
| `tools/pack_arms.ps1` | Packs a game folder's `mw4vr_arms\*.mwa` into `release\MW4VR-arms-<version>.zip`: a release's attachment, uploaded by hand - the files are the game's geometry and are not in the repository. |
| `tools/menu_titles.py` | Writes the title of each menu screen (`<name>_sigt.pgm`: the strip where the screen's name stands, as 48 x 3 cells of grey) from the backdrops the mod dumped (`[vr] menu_3d_dump=1`). The mod knows a screen by its title first, then by its look (`lab.cpp`, `labTitle`). `tools/pack_menus.ps1` packs them with the depth maps. |

## Tests

- `tests/core_test.cpp` tests `core.h`; `tests/test_*.py` the converter, the shaders (compiled with `fxc`), the
  guard and the check of mw4hook's build.
- `tests/mutate.py` plants errors into `core.h` and the converter and expects a test to fail for each
  (`tests/mutation_floor.json`: all at 100 %, and the floors only rise; `tools/vr_screens.py` is held the same way).
  The mutants of `core.h` share one build of the test program, which is run once for each (`--check` holds some of
  them against a build of their own); the converter's tests stop at the first failure.
- What needs the game, a headset or Direct3D is not reached by those. For that there is an end-to-end test
  (`tools/e2e/run.ps1`): it starts the game with `MW4VR_E2E` set to a plan, the mod (`e2e.cpp`) plays the plan's
  keys and writes a record of every frame, and `tools/e2e/judge.py` judges that record. It needs the game, the
  cockpits and an OpenXR runtime, so it runs on a developer's PC, unlocked, and not in the pipeline. The runtime is
  [OpenXR-Simulator](https://github.com/elliotttate/OpenXR-Simulator) (its x86 build, for this start alone;
  `-Simulator` or `MW4VR_SIMULATOR` says where it is), SteamVR without a headset (`-Runtime steamvr-null`: the
  cross-check before a release) or the headset (`-Runtime active`). Only the simulator gives pictures as the headset
  shows them, the HUD's layers included (`-Snaps`). Without `MW4VR_E2E` the test mode
  does nothing.

The pipeline is described in [PIPELINE.md](PIPELINE.md).
