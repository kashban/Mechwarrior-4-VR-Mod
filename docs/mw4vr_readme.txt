MW4VR - MechWarrior 4: Mercenaries in VR
=========================================
(Deutsche Fassung weiter unten.)

Plays MechWarrior 4: Mercenaries in a VR headset: real stereo, head tracking inside the cockpit, a HUD
with depth. Single player only.


WHAT YOU NEED
-------------
- MechWarrior 4: Mercenaries with MekTek MekPak 3.1c
- MW4Engine DX11 (mw4hook.dll) v1.0.9, build 20261230_6c8fbb3. v1.0.8 works too, without what its interface
  lacks (a mission's first picture that waits for its textures, the game going on behind other windows).
  From v1.0.8 on the renderer draws both eyes itself, through its interface for MW4VR. With an older build MW4VR draws its own,
  older way and parts of it switch themselves off (mw4vr.log tells, lines beginning "api:" and "abi:").
- A VR headset with a 32-bit OpenXR runtime. Tested with a Quest 3 over Virtual Desktop (VDXR) and over
  SteamVR (the Steam Link app in the headset). Meta Quest Link's own runtime does not work: see below.
- A fast graphics card: every frame is drawn twice.

Where to get them:
  MW4Engine DX11         https://www.moddb.com/mods/mw4-mercenaries-dx11-renderer-overhaul   (v1.0.9)
  MechWarrior 5: Mercenaries, for its cockpits only (optional):
      Epic Games Store   https://store.epicgames.com/p/mechwarrior-5
      Steam              https://store.steampowered.com/app/784080


INSTALL
-------
The easy way: unpack the package anywhere and start MW4VR_Setup.cmd. Its window asks for the game's
folder and does the steps below; it can also install the trees and export and convert your
MechWarrior 5 cockpits. Settings you already have are kept.

A newer version: unpack its package and start MW4VR_Setup.cmd again - the button reads "Update". The
program files are replaced; your settings stay and only get what is new (new keys in mw4vr.ini, new
mechs, cockpit settings you have not changed).

By hand:
1. In mw4hook.ini set:
       antihack=0
       fov=130
       vsync=0
       taa=0
       mode=windowed
       resolution=1300x1300      (any square size; MW4VR renders at its own, see render_height:
                                 by default the resolution set in Virtual Desktop or SteamVR)
2. Copy the files of the package's "game" folder into the game's folder.
3. Connect the headset, then start the game with mw4vr_start.cmd.
4. In the cockpit: sit as you will play and press Ctrl+Home.

antihack=0 means: do not play online with this mod.

To remove MW4VR delete d3d11.dll and dinput.dll from the game's folder.


THE FILES
---------
d3d11.dll              the mod
mw4vr.ini              its settings, a comment at each key; most are read again while the game runs
dinput.dll             cures the game dying or hanging at start-up on PCs with certain USB devices
                       (it leaves "other HID devices" out of the game's device list). Not needed if you
                       never had that trouble.
mw4vr_start.cmd/.ps1   start the game without the administrator prompt
mw4vr_settings.cmd     a window for the settings in mw4vr.ini and the quality (also: "Settings..." in the setup)
mw4vr_benchmark.ps1    the benchmark that finds the best quality (started by the settings window and the setup)
mw4vr_look.ps1         the look of these windows
mw4vr_cockpit_map.ini  which MechWarrior 5 cockpit each mech gets (only with converted cockpits)
mw4vr_mechs.ini        written by the mod: what it remembers for each mech
mw4vr.log              written by the mod: what it did; send it along when you report a fault


KEYS (in a battle)
------------------
  Ctrl+F1                      all keys as a page in the headset; the game waits until you close it
                               (Ctrl+F1 again or Esc; its size: help_size in mw4vr.ini)

View and seat
  Ctrl+Home                    recentre the view
  Ctrl+Up / Down               seat forward / back
  Ctrl+Right / Left            seat higher / lower
  Ctrl+Ins / Del               the cockpit's size (with Shift: the world's)
  Ctrl+F10                     this cockpit fits: remember it for this mech
  Ctrl+PgUp / PgDn / End       cross-hair and target marks farther / nearer / far

The HUD's parts: 1 radar, 2 target, 3 damage, 4 lance list, 5 weapons, 6 top strip
  Ctrl+Alt+1..6                put that part where you look
  Ctrl+Alt+Shift+1..6          choose a part, then with Ctrl+Alt+Shift held:
      arrows                   move it
      PgUp / PgDn              larger / smaller
      Ins / Del                farther / nearer
      0                        hide it
  Ctrl+Alt+Shift+8             all parts together (the game's cockpits, the view from outside):
                               then arrows, PgUp / PgDn, Ins / Del change them all at once
  Ctrl+Alt+7                   all parts back to their automatic places
  The part the keys change has a yellow frame for some seconds.

Other
  Ctrl+F2                      calm leaves and grass (temporal_aa) on / off; with Shift: smooth edges
                               (edge_aa) on / off
  Ctrl+F3 / F4                 the calmed picture less / more sharpened (temporal_aa_sharpen); with Shift:
                               calmer and softer / sharper and more flicker (temporal_aa_share).
                               Each press is saved to mw4vr.ini and its values are shown for two seconds
  Ctrl+F12                     a picture of both eyes into mw4vr_shots\
  Ctrl+F5                      a video of both eyes with the game's sound into mw4vr_videos\:
                               begin / end
  Ctrl+F6                      the game's own frames a second in the picture on / off (show_fps in mw4vr.ini).
                               Virtual Desktop and the like count the mod's in-between pictures too and
                               always show the headset's full rate
  Ctrl+F7                      benchmark: finds the best quality your computer is fast enough for and sets it.
                               Stand still for about 50 seconds; again: end it early. Run it again after a
                               change outside the game (resolution, refresh rate, a laptop's power plan).
                               Also: "Find the best quality" in the settings window, "Benchmark..." in the
                               setup - the game then starts into a battle by itself
  Ctrl+F8                      the renderer's quality, the next step: Max, High, Medium, Low and, if you had
                               set something else, your own settings. It stays for the next start. Slow
                               picture: try High first (no SSGI, the water's mirror image in half size)
  Ctrl+Shift+F8                measure what the renderer's settings cost on your computer: stand still for about
                               3 minutes, the table is in mw4vr.log ("cost:"); again: end it early.
                               Your settings are put back afterwards

Videos
  Ctrl+F5 begins a video of what the headset shows, Ctrl+F5 again ends it: both eyes side by side
  (left | right) at the size they are rendered at (5200 x 2600 with render_height=2600), with the HUD
  and the game's sound, as mw4vr_videos\mw4vr_<date>_<time>.mp4 (HEVC, AAC). A high beep and a red
  light beside the cross-hair (in the headset only) say that it runs.
  - A video that still runs when you leave the game is ended and saved first. Only a game that
    crashes or is killed while a video runs leaves a file that does not play.
  - It needs a graphics card with an HEVC encoder (tested with NVIDIA). mw4vr.log says why a video
    did not begin.
  - A .json beside the video holds its sizes and each eye's field of view, for cutting or
    reprojecting it later. For YouTube's 3D the project's tools/video/youtube3d.py
    makes a VR180 video of it (each eye on half a sphere, marked as 3D in the .mp4), with
    --fit flat an ordinary 16:9 video of one eye.
  - Sharper: render_height=3840 gives a video of 7680 x 3840 - and 2.2 times the pixels to render.
  - mw4vr.ini: rec_fps, rec_bitrate_mbps, rec_hud, rec_audio, rec_light.

The seat, the sizes and the parts' places are remembered - the seat and sizes for each mech, the seat apart for
the game's cockpit and for a MechWarrior 5 one. Seen from outside (the third-person view) the HUD's parts have
places of their own, the same for every mech; what you move out there leaves the cockpits alone.
Esc in a battle: the game's menu is one flat screen straight ahead (its size: menu_scale in mw4vr.ini).


MECHWARRIOR 5 COCKPITS (optional)
---------------------------------
If you own MechWarrior 5: Mercenaries you can sit in its cockpits. No MechWarrior 5 file is part of
this package, and none may be passed on: you convert your own copy. You need UE Viewer (umodel),
Python 3 with numpy and Pillow, and about 6 GB of disk space. From the package's "cockpit_tools":

1. Put umodel into a folder "umodel" beside the scripts, then export the cockpits (about 2 GB):
       powershell -File export_cockpits.ps1 -Paks <...\MW5Mercs\Content\Paks>
2. Convert them (about 4 GB):
       python convert_all.py mw5export <the game's folder>\mw4vr_cockpits
3. In mw4vr.ini: mw5_on=1 and mw5_cockpit=<a cockpit's name> (used where nothing else is chosen).

Every mech has a cockpit to start with (mw4vr_cockpit_map.ini): its own where MechWarrior 5 has it,
otherwise one with a similar face. At the start of a battle the mod shows the mech's and the cockpit's
name.

MechWarriorVR: with that MechWarrior 5 mod installed (and the mods ticked in the setup, see below), the
game's cockpits are taken as it rebuilt them for the headset - blank framed plates where the painted
instruments were, and on them real monitors for target, map, weapons, your mech's damage and the lance,
each showing that part of the HUD. If the mod is not found in the mods folder, the setup says so. A
cockpit converted before stays as it is - until you run the setup again with "Convert again the cockpits
that are there already" ticked. Whenever a cockpit is converted, its .ini stays as it is while it names
the monitors the cockpit has; where it names others or none, the .ini is written anew with the cockpit's
monitors, its other values (the eye, the size, the places on the glass) are taken over, and the one that
was there is kept as <name>.ini.old.

Cockpits of MechWarrior 5 mods: the setup can export those too ("Also the cockpits of the MechWarrior 5
mods installed there"; by hand: export_cockpits.ps1 -Mods <...\MW5Mercs\Mods>). They are often plainer
than the game's own - painted in one colour a part, without pictures. MechWarrior 5 draws such painted
metal with patches, worn paint and gloss of its own; the mod does the like ([vr] mw5_paint=0..1 how
strongly, 0: plain colours; mw5_paint_wear=0..1 how much paint is worn off). Cockpits converted before
v11.42 lack the mark for it: delete their .mwc and run the setup again. Even so they stay coarse beside
the game's own, so mw4vr_cockpit_map.ini names none of them: choose one with Ctrl+Alt+F11, or write it
into that file. A line there may name several cockpits, the best first (kodiak=kodiak,atlas): the first
there is a file of is used.

The mech's own arms ([vr] arms, on by default; arms=0: off): from the seat the game draws nothing of your mech,
so beside a cockpit with side windows the arms' weapons fire out of thin air. The mod
reads the mech's parts the first time you look at it from outside (V; stand still, torso ahead),
keeps them in mw4vr_arms\<mech>.mwa and draws the arms, weapon pods and a gun on the roof from then
on. The arms go forth and back with the steps (arms_swing, metres). With the glance keys the arm of
that side turns out as the game turns it (arms_turn=0: not) and the game aims there: in the headset
world and cockpit stay as they are - you look there yourself - and the cross-hair lies to that side;
on the monitor the view turns in the cockpit. They do not recoil. The files of all MekPak 3.1c mechs are a download of their own,
MW4VR-arms.zip:
  https://github.com/kashban/Mechwarrior-4-VR-Mod/releases/download/build-data-arms-1/MW4VR-arms.zip
Put it beside the unpacked package and the setup installs what you do not have yet, or copy its
.mwa files into mw4vr_arms\ yourself.

The menus in depth ([vr] menu_3d, on by default; menu_3d=0: flat): outside a battle the game's menus
are drawn as a relief - frames, buttons and the hangar behind them at their own distances. That
needs a depth map for each screen, in mw4vr_menu\ in the game's folder; a screen without one is
shown flat. The maps are a download of their own, MW4VR-menus.zip:
  https://github.com/kashban/Mechwarrior-4-VR-Mod/releases/download/build-data-menus-3/MW4VR-menus.zip
Put it beside the unpacked package and the setup installs what you do not have yet, or copy its
files into mw4vr_menu\ yourself. They are made from MekPak 3.1c in English.

  Ctrl+F11                     the cockpits on / off
  Ctrl+Alt+F11 (Shift: back)   the next cockpit; remembered for the mech you sit in
  Ctrl+Alt+arrows              your eye's place in the cockpit
  Ctrl+Alt+PgUp / PgDn         the cockpit's size
  Ctrl+Alt+1..5                looking at a monitor: it shows that part of the HUD
  Ctrl+Alt+0                   the monitor you look at goes dark
  Ctrl+Alt+9                   this cockpit's monitors off / on (off: all of the HUD floats)
  Ctrl+Alt+Shift+9             the chosen part leaves its monitor and floats
  A chosen part on a monitor:  Ctrl+Alt+Shift + arrows move what the monitor shows, PgUp / PgDn
                               nearer / more, Ins / Del longer / shorter (for long weapon lists),
                               Home / End turn the picture by 5 degrees left / right (a monitor
                               that hangs askew or is no rectangle; screen_<n>_turn in its .ini)

The clan cockpits have monitors; in the others the HUD's parts float in the cockpit's windows.


ON THE MONITOR, WITHOUT A HEADSET (a trial)
-------------------------------------------
MW4VR can also put a MechWarrior 5 cockpit into the game's normal picture: no headset, no OpenXR. It
needs MW4Engine DX11 v1.0.8 or later and converted MechWarrior 5 cockpits (above).

In the setup tick "Play on the monitor, without a headset". By hand: [vr] enabled=2 in mw4vr.ini, and
in mw4hook.ini antihack=0, fov=100 and taa=0 - the window, its size and vsync stay your own. Start the
game as ever, or with mw4vr_start.cmd.

Both by turns: the setup's second tick ("... and in the headset whenever one is connected"), by hand
[vr] enabled=3. At each start MW4VR looks for a headset and plays there if it finds one, else on the
monitor. mw4hook.ini then holds the monitor's settings with vsync=0. Its window's kind ([display] mode)
MW4VR sets itself: borderless, the whole screen, on the monitor; windowed in the headset. Where it had
to change it the game starts anew once, by itself (auto_display=0 in mw4vr.ini: not).

- The HUD: the cockpit's monitors show radar, target, damage and weapons; compass, mission texts,
  cross-hair and target marks stay in the picture. In a cockpit without monitors and seen from outside
  the HUD is the game's own. The radar has its monitor to itself: heat and coolant, and the speed, which
  stand far beside it in a wide picture, are two parts of their own beside the cross-hair. On the monitor they stay
  with the cross-hair and do not sway with the cockpit; in the headset they lie on the cockpit's glass. They have no
  key of their own: Ctrl+Alt+Shift+1 chooses the radar, pressed again its heat, again its speed - the
  one framed is moved like any part, and Ctrl+Alt+1 puts it where you look, also onto a monitor.
- The game's keys work as ever: a glance to the side turns the cockpit, the zoom window opens in the
  middle, Esc shows the game's menu.
- The field of view is fov in mw4hook.ini. At 16:9 a cockpit's monitors are all in the picture from
  about 90 degrees on; 100 shows more of the world.
- The head sits 0.3 m behind and 0.1 m below the headset's seat, so that the dashboard is in the
  picture: flat_seat in mw4vr.ini (metres right, up, back).
- What a cockpit shows on its glass instead of on monitors lies there on the monitor too, 1.5 times as
  wide and 4 degrees higher than in the headset: flat_glass in mw4vr.ini (read again while the game runs).
  Heat and speed stand another 1.5 degrees higher, clear of the weapon groups: its third number.

Not there yet: MW4VR's notes and its page of keys (Ctrl+F1), the menus in depth, a seat of its own for
each cockpit (the one above was set in the Timber Wolf's). MW4VR's keys for the seat and the HUD's
parts are not tested on the monitor.


TREES (optional, if the package has a "trees" folder)
-----------------------------------------------------
Fourteen kinds of trees and shrubs for MW4Engine's terrain clutter, made from Poly Haven's plant
models (CC0). Copy the folder "Content" from "trees" over the game's and add the text of
clutter_trees.txt to the end of Content\Clutter\clutter.txt. Too many for your PC: set a kind's
"enabled = 0" or lower its density there.


ON A QUEST 3 WITHOUT A PC (A TRIAL)
-----------------------------------
The game, MW4Engine DX11 and MW4VR also run on the headset alone, in WinlatorXR, a free app that runs Windows programs.
Around 35 to 40 pictures a second, less in big fights; the picture is coarser than from a PC.
1. The game runs on the PC with MW4Engine DX11. Cockpits and arms you want there too: install them on the PC first.
2. Headset in developer mode, WinlatorXR installed on it, cable in.
3. MW4VR_Setup.cmd, "Quest...", "Copy to the headset". It needs adb.exe (Android's SDK Platform-Tools).
   The terrain's HD pictures are left out: with them every battle takes minutes to load there.
4. In the headset: the window's button "What to do in the headset" says it.
Controllers: keep X and Y held for a second in a battle and two pages tell what every button does (the game waits, any
button goes on).
Quality there: in a battle press X and Y together (the HUD mode), then the left trigger for the next step (Max, High,
Medium, Low: how sharp the picture is) or the left grip for the benchmark, which finds the best step in 50 seconds -
stand still for it. The left stick pressed shows the pictures a second. X and Y again end the mode.
Copying again brings only what is new. Pilots and settings on the headset stay (a tick sets the settings anew).

TOO FEW PICTURES A SECOND
-------------------------
The game draws every picture twice, so a battle with many trees and enemies is heavy; how heavy
depends on your PC. What helps, strongest first:
- The streaming quality of your headset's software (Virtual Desktop: "VR Graphics Quality") sets the
  size of the pictures. Tested on Medium; go lower on a weaker PC.
- clutter_density in mw4hook.ini: 1.0 = all the grass and trees, 0.5 = half, 0 = none. Read again
  when the file is saved, so you can try it during a battle.
- Fewer enemies and smaller maps in the instant action's settings.
A cable or a good 5/6 GHz WiFi link to the PC: short freezes are mostly the network, not the game.


IF SOMETHING IS WRONG
---------------------
Nothing in the headset        Is the OpenXR runtime 32-bit capable and active? mw4vr.log tells what
                              failed. enabled=1 in mw4vr.ini?
The window stops responding at the start, with Meta Quest Link     mw4vr.log ends with "vr: runtime
                              ...Oculus... loaded": Meta's 32-bit runtime dies in its own code. Use
                              SteamVR instead - the Steam Link app in the headset, and in SteamVR's
                              settings: OpenXR, set SteamVR as the OpenXR runtime - or Virtual Desktop.
The picture is one frame late or smeared      taa=0 in mw4hook.ini.
Edges crawl or flicker as the head moves      edge_aa=1 in mw4vr.ini smooths them, temporal_aa=1 calms leaves,
                              grass and what is thinner than a pixel (both on as the mod comes). Too soft:
                              a larger temporal_aa_sharpen (1) or temporal_aa_share (0.2), or temporal_aa=0.
Edges double as the mech turns                The game makes fewer pictures than the headset shows, and
                              world_turn is 0 in mw4vr.ini (a file from v11.99 or v11.100 has that):
                              set world_turn=1 - the mod carries the picture on between the game's
                              frames. Or a lower quality in the headset's software (the mod renders
                              at its resolution).
No picture, or a worse one, since v11.101     world_turn=0 in mw4vr.ini: the frames go to the headset as
                              before. (world_turn was tried with Virtual Desktop and SteamVR -
                              please report which headset and software it fails with.)
Other mechs or vehicles tear or smear         world_move=0 in mw4vr.ini: what moves by its own is no
                              longer carried on between the game's frames (it doubles as it crosses
                              the view instead).
The box on a target looks wrong or broken     mark_move=0 in mw4vr.ini: it is shown with the HUD again (and
                              jumps after its target as the mech turns, at a low frame rate).
A fault that came with v12                    [vr] api=0 in mw4vr.ini: MW4VR draws its own way, as up to
                              v11.101, not through MW4Engine's interface (no world_move then) -
                              please report what it mends.
The water's reflections flicker               water_reflection=0.3 and water_reflection_scale=0.5 in
                              mw4hook.ini (the mirrored scene is drawn without anti-aliasing).
Things vanish at the picture's edge           fov=130 in mw4hook.ini.
The game ends when the headset sleeps         Fixed: the game goes on when its audio device goes (sound_keep=1 in
                              mw4vr.ini, on as the mod comes) and plays on when there is one again.
The game dies at start-up     Is the mod's dinput.dll in the game's folder?
Windows asks for administrator rights         Start with mw4vr_start.cmd, not the exe.
The cockpit is too large or small, you sit wrong      Ctrl+Ins / Del and Ctrl+arrows, then Ctrl+F10.
A new build of MW4Engine      Parts of MW4VR switch themselves off until MW4VR is updated.

Known limits: no motion controllers; with the arrow keys' side view the mech's own hull can cut into a
MechWarrior 5 cockpit (not where the mod has the mech's arms: there the game's mech is left out).


SHARE YOUR SETTINGS, REPORT FAULTS
----------------------------------
Each mech wants its seat, sizes and HUD places set once - and there are more than a hundred mechs.
If you have set some up well, please share them, so the next version ships them for everyone:
  mw4vr_mechs.ini                  seat, sizes and the HUD's places for each mech (the game's own cockpits
                                   and MechWarrior 5 ones)
  mw4vr_cockpits\<cockpit>.ini     a MechWarrior 5 cockpit's eye place, size, monitors, parts on its glass
Only these .ini files - never the .mwc cockpit files: those are MechWarrior 5 content.

Send them, and report faults or ask for features, as an issue on GitHub:
  https://github.com/kashban/Mechwarrior-4-VR-Mod/issues
For a fault please attach mw4vr.log and say which mech, map and headset.


THANKS AND LICENCE
------------------
MW4Engine DX11 (mw4hook.dll) is the work of its author; MW4VR only builds on it. MechWarrior is a
trademark of Microsoft; the game and MekPak belong to their owners. Trees: Poly Haven (CC0).
MW4VR: Copyright (c) 2026 Kashban, PolyForm Noncommercial License 1.0.0 (see LICENSE) - free for any
noncommercial use. Source and new versions: https://github.com/kashban/Mechwarrior-4-VR-Mod



=========================================
MW4VR - MechWarrior 4: Mercenaries in VR
=========================================

MechWarrior 4: Mercenaries im VR-Headset: echtes Stereo, Kopfbewegung im Cockpit, HUD mit Tiefe.
Nur Einzelspieler.


VORAUSSETZUNGEN
---------------
- MechWarrior 4: Mercenaries mit MekTek MekPak 3.1c
- MW4Engine DX11 (mw4hook.dll) v1.0.9, Build 20261230_6c8fbb3. v1.0.8 geht auch, ohne das, was dessen Schnittstelle
  fehlt (Missionsstart, der auf die Texturen wartet; das Spiel läuft hinter anderen Fenstern weiter).
  Ab v1.0.8 zeichnet der Renderer beide Augen selbst, über seine Schnittstelle für MW4VR. Bei einem älteren Build zeichnet
  MW4VR auf seine eigene, ältere Art, und Teile schalten sich selbst ab (steht in mw4vr.log, Zeilen
  mit "api:" und "abi:").
- VR-Headset mit 32-Bit-OpenXR-Laufzeit. Getestet mit Quest 3 über Virtual Desktop (VDXR) und über
  SteamVR (Steam Link App im Headset). Die eigene Laufzeit von Meta Quest Link geht nicht: siehe unten.
- Schnelle Grafikkarte: jedes Bild wird zweimal gezeichnet.

Bezugsquellen:
  MW4Engine DX11         https://www.moddb.com/mods/mw4-mercenaries-dx11-renderer-overhaul   (v1.0.9)
  MechWarrior 5: Mercenaries, nur für dessen Cockpits (optional):
      Epic Games Store   https://store.epicgames.com/p/mechwarrior-5
      Steam              https://store.steampowered.com/app/784080


INSTALLATION
------------
Der einfache Weg: Paket irgendwo entpacken und MW4VR_Setup.cmd starten. Das Fenster fragt nach dem
Spielordner und erledigt die Schritte unten; es kann auch die Bäume installieren und deine
MechWarrior-5-Cockpits exportieren und umwandeln. Vorhandene Einstellungen bleiben erhalten.

Eine neuere Version: ihr Paket entpacken und MW4VR_Setup.cmd erneut starten - der Knopf heißt dann
"Update". Die Programmdateien werden ersetzt; deine Einstellungen bleiben und bekommen nur, was neu ist
(neue Schlüssel in mw4vr.ini, neue Mechs, Cockpit-Einstellungen, die du nicht geändert hast).

Von Hand:
1. In mw4hook.ini eintragen:
       antihack=0
       fov=130
       vsync=0
       taa=0
       mode=windowed
       resolution=1300x1300      (beliebige quadratische Größe; MW4VR rendert in eigener Größe,
                                  siehe render_height: ohne Angabe die in Virtual Desktop
                                  oder SteamVR eingestellte Auflösung)
2. Dateien aus dem Ordner "game" des Pakets in den Spielordner kopieren.
3. Headset verbinden, dann das Spiel mit mw4vr_start.cmd starten.
4. Im Cockpit: so hinsetzen, wie du spielst, und Strg+Pos1 drücken.

antihack=0 heißt: mit diesem Mod nicht online spielen.

Entfernen: d3d11.dll und dinput.dll aus dem Spielordner löschen.


DIE DATEIEN
-----------
d3d11.dll              der Mod
mw4vr.ini              Einstellungen, Kommentar an jedem Schlüssel; die meisten werden im laufenden
                       Spiel neu gelesen
dinput.dll             behebt Abstürze und Hänger beim Spielstart auf PCs mit bestimmten USB-Geräten
                       (lässt "sonstige HID-Geräte" aus der Geräteliste des Spiels). Unnötig, wenn du
                       das Problem nie hattest.
mw4vr_start.cmd/.ps1   startet das Spiel ohne Administrator-Abfrage
mw4vr_settings.cmd     ein Fenster für die Einstellungen der mw4vr.ini und die Qualität (auch: "Settings..." im
                       Setup)
mw4vr_benchmark.ps1    der Benchmark für die beste Qualität (gestartet vom Einstellungsfenster und vom Setup)
mw4vr_look.ps1         das Aussehen dieser Fenster
mw4vr_cockpit_map.ini  welches MechWarrior-5-Cockpit jeder Mech bekommt (nur mit umgewandelten Cockpits)
mw4vr_mechs.ini        schreibt der Mod: was er sich je Mech merkt
mw4vr.log              schreibt der Mod: was er getan hat; bei Fehlermeldungen mitschicken


TASTEN (im Gefecht)       Strg = Ctrl, Pos1 = Home, Bild auf/ab = PgUp/PgDn, Einfg/Entf = Ins/Del
------------------
  Strg+F1                      alle Tasten als Seite im Headset (englisch); das Spiel wartet, bis du sie schließt
                               (nochmals Strg+F1 oder Esc; ihre Größe: help_size in mw4vr.ini)

Blick und Sitz
  Strg+Pos1                    Blick neu ausrichten
  Strg+Hoch / Runter           Sitz vor / zurück
  Strg+Rechts / Links          Sitz höher / tiefer
  Strg+Einfg / Entf            Größe des Cockpits (mit Umschalt: der Welt)
  Strg+F10                     dieses Cockpit passt: für diesen Mech merken
  Strg+Bild auf / ab / Ende    Fadenkreuz und Zielmarken weiter weg / näher / fern

Teile des HUD: 1 Radar, 2 Ziel, 3 Schaden, 4 Lanzenliste, 5 Waffen, 6 Kopfleiste
  Strg+Alt+1..6                Teil dorthin setzen, wo du hinsiehst
  Strg+Alt+Umschalt+1..6       Teil wählen, dann mit gehaltenem Strg+Alt+Umschalt:
      Pfeile                   verschieben
      Bild auf / ab            größer / kleiner
      Einfg / Entf             weiter weg / näher
      0                        ausblenden
  Strg+Alt+Umschalt+8          alle Teile gemeinsam (Cockpits des Spiels, Außenansicht):
                               dann ändern Pfeile, Bild auf / ab, Einfg / Entf alle zugleich
  Strg+Alt+7                   alle Teile zurück an ihre automatischen Plätze
  Der Teil, den die Tasten gerade ändern, hat einige Sekunden einen gelben Rahmen.

Sonstiges
  Strg+F2                      Laub und Gras beruhigen (temporal_aa) an / aus; mit Umschalt: Kanten
                               glätten (edge_aa) an / aus
  Strg+F3 / F4                 das beruhigte Bild weniger / mehr schärfen (temporal_aa_sharpen); mit
                               Umschalt: ruhiger und weicher / schärfer und mehr Flimmern
                               (temporal_aa_share). Jeder Druck wird in mw4vr.ini gespeichert, die Werte
                               stehen zwei Sekunden im Bild
  Strg+F12                     Bild beider Augen nach mw4vr_shots\
  Strg+F5                      Video beider Augen mit dem Ton des Spiels nach mw4vr_videos\:
                               Anfang / Ende
  Strg+F6                      die echten Bilder pro Sekunde des Spiels im Bild an / aus (show_fps in
                               mw4vr.ini). Virtual Desktop und andere zählen die Zwischenbilder der Mod mit
                               und zeigen immer die volle Rate des Headsets
  Strg+F7                      Benchmark: findet die beste Qualität, für die dein Rechner schnell genug ist,
                               und stellt sie ein. Etwa 50 Sekunden still stehen; nochmal: vorzeitig beenden.
                               Nach Änderungen außerhalb des Spiels wiederholen (Auflösung, Bildrate,
                               Energieplan des Laptops). Auch: "Find the best quality" im
                               Einstellungsfenster, "Benchmark..." im Setup - das Spiel startet dann von
                               selbst in ein Gefecht
  Strg+F8                      Qualität des Renderers, die nächste Stufe: Max, High, Medium, Low und, falls du
                               etwas anderes eingestellt hattest, deine eigenen Einstellungen. Bleibt für
                               den nächsten Start. Bild zu langsam: zuerst High versuchen (ohne SSGI, die
                               Spiegelung im Wasser in halber Größe)
  Strg+Umschalt+F8             messen, was die Einstellungen des Renderers auf deinem Rechner kosten: etwa
                               3 Minuten still stehen, die Tabelle steht in mw4vr.log ("cost:"); nochmal:
                               vorzeitig beenden. Deine Einstellungen sind danach wieder wie vorher

Videos
  Strg+F5 beginnt ein Video dessen, was das Headset zeigt, Strg+F5 beendet es: beide Augen nebeneinander
  (links | rechts) in der Größe, in der sie gerendert werden (5200 x 2600 bei render_height=2600), mit HUD
  und dem Ton des Spiels, als mw4vr_videos\mw4vr_<Datum>_<Zeit>.mp4 (HEVC, AAC). Ein hoher Ton und ein
  rotes Licht neben dem Fadenkreuz (nur im Headset) zeigen, dass es läuft.
  - Ein Video, das beim Verlassen des Spiels noch läuft, wird vorher beendet und gespeichert. Nur wenn das
    Spiel abstürzt oder abgeschossen wird, bleibt eine Datei, die sich nicht abspielen lässt.
  - Es braucht eine Grafikkarte mit HEVC-Encoder (getestet mit NVIDIA). mw4vr.log sagt, warum ein Video
    nicht begann.
  - Eine .json neben dem Video nennt Größen und das Sichtfeld jedes Auges, für späteres Zuschneiden oder
    Entzerren. Für YouTube-3D macht das Skript tools/video/youtube3d.py des Projekts ein VR180-Video daraus
    (jedes Auge auf einer Halbkugel, in der .mp4 als 3D markiert), mit --fit flat ein gewöhnliches
    16:9-Video eines Auges.
  - Schärfer: render_height=3840 ergibt ein Video von 7680 x 3840 - und 2,2-mal so viele Pixel zu rendern.
  - mw4vr.ini: rec_fps, rec_bitrate_mbps, rec_hud, rec_audio, rec_light.

Sitz, Größen und Plätze der Teile werden gemerkt - Sitz und Größen je Mech, der Sitz getrennt für das Cockpit
des Spiels und für ein MechWarrior-5-Cockpit. Von außen gesehen (Außenansicht) haben die HUD-Teile eigene
Plätze, für alle Mechs dieselben; was du dort verschiebst, lässt die Cockpits unberührt.
Esc im Gefecht: das Menü des Spiels ist ein flacher Schirm geradeaus (Größe: menu_scale in mw4vr.ini).


MECHWARRIOR-5-COCKPITS (optional)
---------------------------------
Wer MechWarrior 5: Mercenaries besitzt, kann in dessen Cockpits sitzen. Das Paket enthält keine
MechWarrior-5-Datei, und keine darf weitergegeben werden: du wandelst deine eigene Kopie um. Nötig:
UE Viewer (umodel), Python 3 mit numpy und Pillow, etwa 6 GB Plattenplatz. Aus "cockpit_tools":

1. umodel in einen Ordner "umodel" neben die Skripte legen, dann Cockpits exportieren (ca. 2 GB):
       powershell -File export_cockpits.ps1 -Paks <...\MW5Mercs\Content\Paks>
2. Umwandeln (ca. 4 GB):
       python convert_all.py mw5export <Spielordner>\mw4vr_cockpits
3. In mw4vr.ini: mw5_on=1 und mw5_cockpit=<Name eines Cockpits> (gilt, wo nichts anderes gewählt ist).

Jeder Mech hat ein Cockpit vorab (mw4vr_cockpit_map.ini): sein eigenes, wo MechWarrior 5 es hat,
sonst eines mit ähnlichem Gesicht. Bei Gefechtsbeginn zeigt der Mod Mech- und Cockpit-Namen.

MechWarriorVR: Ist dieses MechWarrior-5-Mod installiert (und im Setup der Haken bei den Mods gesetzt,
siehe unten), werden die Cockpits des Spiels so genommen, wie es sie für das Headset umgebaut hat -
leere gerahmte Platten statt gemalter Instrumente, darauf echte Monitore für Ziel, Karte, Waffen,
Schaden des eigenen Mechs und Lanze, jeder mit seinem Teil des HUD. Wird das Mod im Mods-Ordner nicht
gefunden, sagt das Setup das. Ein früher umgewandeltes Cockpit bleibt, wie es ist - bis du das Setup noch
einmal mit dem Haken "Convert again the cockpits that are there already" laufen lässt. Wann immer ein
Cockpit umgewandelt wird, bleibt seine .ini, wie sie ist, solange sie die Monitore nennt, die das Cockpit
hat; nennt sie andere oder keine, wird die .ini mit den Monitoren des Cockpits neu geschrieben, ihre
übrigen Werte (Auge, Größe, Plätze auf dem Glas) werden übernommen, und die bisherige bleibt als
<name>.ini.old erhalten.

Cockpits aus MechWarrior-5-Mods: Das Setup kann auch die exportieren ("Also the cockpits of the
MechWarrior 5 mods installed there"; von Hand: export_cockpits.ps1 -Mods <...\MW5Mercs\Mods>). Sie sind
oft schlichter als die des Spiels - je Teil einfarbig lackiert, ohne Bilder. MechWarrior 5 zeichnet
solches lackiertes Metall mit eigenen Flecken, abgenutztem Lack und Glanz; der Mod macht es ähnlich
([vr] mw5_paint=0..1 wie stark, 0: reine Farben; mw5_paint_wear=0..1 wie viel Lack abgenutzt ist).
Vor v11.42 umgewandelten Cockpits fehlt die Markierung dafür: ihre .mwc löschen und das Setup noch
einmal starten. Auch so bleiben sie grob neben denen des Spiels, darum nennt mw4vr_cockpit_map.ini
keines davon: mit Strg+Alt+F11 wählen oder in die Datei eintragen. Eine Zeile dort darf mehrere
Cockpits nennen, das beste zuerst (kodiak=kodiak,atlas): benutzt wird das erste, für das es eine
Datei gibt.

Die eigenen Arme des Mechs ([vr] arms, ab Werk an; arms=0: aus): Vom Sitz aus zeichnet das Spiel nichts vom
eigenen Mech, neben einem Cockpit mit Seitenfenstern feuern die Armwaffen darum aus der Luft.
Der Mod liest die Teile des Mechs beim ersten Blick von außen (V; stehen bleiben, Torso nach
vorn), legt sie in mw4vr_arms\<mech>.mwa ab und zeichnet von da an Arme, Waffengondeln und eine
Kanone auf dem Dach. Die Arme schwingen mit den Schritten (arms_swing, Meter). Bei den
Seitenblick-Tasten schwenkt der Arm dieser Seite aus, wie das Spiel ihn dreht (arms_turn=0: nicht),
und das Spiel zielt dorthin: im Headset bleiben Welt und Cockpit stehen - du schaust selbst hin - und
das Fadenkreuz liegt auf dieser Seite; am Monitor dreht sich der Blick im Cockpit.
Rückstoß haben sie keinen. Die Dateien aller Mechs des MekPak 3.1c sind ein
eigener Download, MW4VR-arms.zip:
  https://github.com/kashban/Mechwarrior-4-VR-Mod/releases/download/build-data-arms-1/MW4VR-arms.zip
Neben das entpackte Paket legen, dann spielt das Setup ein, was noch fehlt - oder die .mwa-Dateien
selbst nach mw4vr_arms\ kopieren.

Die Menüs in Tiefe ([vr] menu_3d, ab Werk an; menu_3d=0: flach): Außerhalb eines Gefechts werden die
Menüs des Spiels als Relief gezeichnet - Rahmen, Knöpfe und der Hangar dahinter in ihren eigenen
Abständen. Dafür braucht jeder Schirm eine Tiefenkarte in mw4vr_menu\ im Spielordner; ein Schirm
ohne Karte bleibt flach. Die Karten sind ein eigener Download, MW4VR-menus.zip:
  https://github.com/kashban/Mechwarrior-4-VR-Mod/releases/download/build-data-menus-3/MW4VR-menus.zip
Neben das entpackte Paket legen, dann spielt das Setup ein, was noch fehlt - oder die Dateien
selbst nach mw4vr_menu\ kopieren. Sie sind für das MekPak 3.1c in Englisch gemacht.

  Strg+F11                     Cockpits an / aus
  Strg+Alt+F11 (Umschalt: zurück)   nächstes Cockpit; für den Mech gemerkt, in dem du sitzt
  Strg+Alt+Pfeile              Platz deines Auges im Cockpit
  Strg+Alt+Bild auf / ab       Größe des Cockpits
  Strg+Alt+1..5                mit Blick auf einen Monitor: er zeigt diesen Teil des HUD
  Strg+Alt+0                   der angesehene Monitor wird dunkel
  Strg+Alt+9                   Monitore dieses Cockpits aus / an (aus: das ganze HUD schwebt)
  Strg+Alt+Umschalt+9          der gewählte Teil verlässt seinen Monitor und schwebt
  Gewählter Teil auf Monitor:  Strg+Alt+Umschalt + Pfeile verschieben den gezeigten Ausschnitt,
                               Bild auf / ab näher / mehr, Einfg / Entf länger / kürzer (für lange
                               Waffenlisten), Pos1 / Ende drehen das Bild um 5 Grad nach links /
                               rechts (schief hängender oder nicht rechteckiger Monitor;
                               screen_<n>_turn in seiner .ini)

Die Clan-Cockpits haben Monitore; in den anderen schweben die Teile des HUD in den Cockpitfenstern.


AM BILDSCHIRM, OHNE HEADSET (ein Versuch)
-----------------------------------------
MW4VR kann ein MechWarrior-5-Cockpit auch ins normale Bild des Spiels setzen: ohne Headset, ohne
OpenXR. Nötig sind MW4Engine DX11 v1.0.8 oder neuer und umgewandelte MechWarrior-5-Cockpits (oben).

Im Setup den Haken "Play on the monitor, without a headset" setzen. Von Hand: [vr] enabled=2 in
mw4vr.ini, und in mw4hook.ini antihack=0, fov=100 und taa=0 - Fenster, Auflösung und vsync bleiben
deine eigenen. Das Spiel wie gewohnt starten, oder mit mw4vr_start.cmd.

Beides im Wechsel: der zweite Haken im Setup ("... and in the headset whenever one is connected"), von
Hand [vr] enabled=3. Bei jedem Start sucht MW4VR ein Headset und spielt dort, wenn es eins findet,
sonst am Bildschirm. In mw4hook.ini stehen dann die Werte für den Bildschirm mit vsync=0. Die Art des
Fensters ([display] mode) stellt MW4VR selbst: borderless, der ganze Bildschirm, am Bildschirm; windowed
im Headset. Musste es sie ändern, startet das Spiel einmal von selbst neu (auto_display=0 in mw4vr.ini:
nicht).

- Das HUD: die Monitore des Cockpits zeigen Radar, Ziel, Schaden und Waffen; Kompass, Missionstexte,
  Fadenkreuz und Zielmarken bleiben im Bild. In einem Cockpit ohne Monitore und in der Außenansicht
  ist das HUD das des Spiels. Das Radar hat seinen Monitor für sich: Hitze und Kühlmittel sowie das
  Tempo, die im breiten Bild weit daneben stehen, sind zwei eigene Teile neben dem Fadenkreuz. Am Monitor bleiben sie beim
  Fadenkreuz und schwingen nicht mit dem Cockpit; im Headset liegen sie auf dem Cockpit-Glas. Sie
  haben keine eigene Taste: Strg+Alt+Umschalt+1 wählt das Radar, noch einmal gedrückt dessen Hitze,
  noch einmal dessen Tempo - das umrahmte Teil lässt sich wie jedes verschieben, und Strg+Alt+1 setzt
  es dorthin, wo du hinsiehst, auch auf einen Monitor.
- Die Tasten des Spiels wirken wie gewohnt: der Seitenblick dreht das Cockpit, das Zoomfenster öffnet
  sich in der Mitte, Esc zeigt das Menü des Spiels.
- Das Sichtfeld ist fov in mw4hook.ini. Bei 16:9 sind die Monitore eines Cockpits ab etwa 90 Grad alle
  im Bild; 100 zeigt mehr von der Welt.
- Der Kopf sitzt 0,3 m hinter und 0,1 m unter dem Sitz des Headsets, damit das Armaturenbrett im Bild
  ist: flat_seat in mw4vr.ini (Meter nach rechts, oben, hinten).
- Was ein Cockpit statt auf Monitoren auf seinem Glas zeigt, liegt auch am Bildschirm dort, 1,5-mal so
  breit und 4 Grad höher als im Headset: flat_glass in mw4vr.ini (wird bei laufendem Spiel neu gelesen).
  Hitze und Geschwindigkeit stehen weitere 1,5 Grad höher, frei von den Waffengruppen: die dritte Zahl.

Noch nicht dabei: die Hinweise von MW4VR und seine Tastenseite (Strg+F1), die Menüs mit Tiefe, ein
eigener Sitz je Cockpit (der oben wurde im Cockpit des Timber Wolf eingestellt). Die Tasten von MW4VR
für Sitz und HUD-Teile sind am Bildschirm nicht geprüft.


BÄUME (optional, falls das Paket einen Ordner "trees" hat)
----------------------------------------------------------
Vierzehn Arten Bäume und Sträucher für den Geländebewuchs von MW4Engine, gemacht aus Pflanzenmodellen
von Poly Haven (CC0). Ordner "Content" aus "trees" über den des Spiels kopieren und den Text von
clutter_trees.txt ans Ende von Content\Clutter\clutter.txt anfügen. Zu viel für deinen PC: dort bei
einer Art "enabled = 0" setzen oder ihre Dichte senken.


ZU WENIG BILDER PRO SEKUNDE
---------------------------
Das Spiel zeichnet jedes Bild zweimal, ein Gefecht mit vielen Bäumen und Gegnern ist also schwer;
wie schwer, hängt von deinem PC ab. Was hilft, das Stärkste zuerst:
- Die Streaming-Qualität der Headset-Software (Virtual Desktop: "VR Graphics Quality") bestimmt die
  Bildgröße. Getestet mit Medium; auf schwächerem PC niedriger.
- clutter_density in mw4hook.ini: 1.0 = alles Gras und alle Bäume, 0.5 = die Hälfte, 0 = nichts.
  Wird beim Speichern der Datei neu gelesen, lässt sich also im Gefecht ausprobieren.
- Weniger Gegner und kleinere Karten in den Einstellungen der Instant Action.
Kabel oder gutes 5/6-GHz-WLAN zum PC: kurze Hänger kommen meist vom Netz, nicht vom Spiel.


AUF EINER QUEST 3 OHNE PC (VERSUCH)
-----------------------------------
Das Spiel, MW4Engine DX11 und MW4VR laufen auch auf dem Headset allein, in WinlatorXR, einer kostenlosen App für
Windows-Programme. Etwa 35 bis 40 Bilder pro Sekunde, in großen Kämpfen weniger; das Bild ist gröber als vom PC.
1. Das Spiel läuft auf dem PC mit MW4Engine DX11. Cockpits und Arme, die mit sollen, vorher auf dem PC installieren.
2. Headset im Entwicklermodus, WinlatorXR darauf installiert, Kabel dran.
3. MW4VR_Setup.cmd, "Quest...", "Copy to the headset". Dafür braucht es adb.exe (Androids SDK Platform-Tools).
   Die HD-Bilder des Geländes bleiben weg: mit ihnen lädt dort jede Schlacht minutenlang.
4. Im Headset: siehe Knopf "What to do in the headset" im Fenster.
Controller: im Gefecht X und Y eine Sekunde gedrückt halten, dann zeigen zwei Seiten (englisch), was jede Taste tut
(das Spiel wartet, jede Taste blättert weiter).
Qualität dort: im Gefecht X und Y zusammen drücken (HUD-Modus), dann linker Trigger für die nächste Stufe (Max, High,
Medium, Low: wie scharf das Bild ist) oder linke Grifftaste für den Benchmark, der in 50 Sekunden die beste Stufe
findet - dabei stillstehen. Linker Stick gedrückt zeigt die Bilder pro Sekunde. X und Y nochmal beendet den Modus.
Nochmal kopieren bringt nur Neues. Piloten und Einstellungen auf dem Headset bleiben (ein Haken setzt die Einstellungen neu).

WENN ETWAS NICHT STIMMT
-----------------------
Nichts im Headset             OpenXR-Laufzeit 32-Bit-fähig und aktiv? mw4vr.log nennt den Fehler.
                              enabled=1 in mw4vr.ini?
Fenster reagiert beim Start nicht mehr, mit Meta Quest Link       mw4vr.log endet mit "vr: runtime
                              ...Oculus... loaded": Metas 32-Bit-Laufzeit stürzt in eigenem Code ab.
                              Stattdessen SteamVR - Steam Link App im Headset, in den SteamVR-
                              Einstellungen: OpenXR, SteamVR als OpenXR-Laufzeit festlegen - oder
                              Virtual Desktop.
Bild hängt ein Bild nach oder schmiert        taa=0 in mw4hook.ini.
Kanten flimmern, wenn sich der Kopf bewegt    edge_aa=1 in mw4vr.ini glättet sie, temporal_aa=1 beruhigt Laub, Gras
                              und was dünner ist als ein Pixel (beides an, so kommt der Mod). Zu weich:
                              temporal_aa_sharpen (1) oder temporal_aa_share (0.2) größer, oder temporal_aa=0.
Kanten doppeln sich, wenn der Mech dreht      Das Spiel liefert weniger Bilder, als das Headset zeigt, und
                              world_turn steht in mw4vr.ini auf 0 (so in einer Datei aus v11.99
                              oder v11.100): world_turn=1 setzen - der Mod führt das Bild zwischen
                              den Bildern des Spiels weiter. Oder niedrigere Qualität in der
                              Software des Headsets (der Mod rendert in deren Auflösung).
Kein Bild oder ein schlechteres seit v11.101  world_turn=0 in mw4vr.ini: Die Bilder gehen wie vorher ans
                              Headset. (world_turn wurde mit Virtual Desktop und SteamVR erprobt -
                              bitte melden, mit welchem Headset und welcher Software es scheitert.)
Andere Mechs oder Fahrzeuge reißen/schmieren  world_move=0 in mw4vr.ini: Was sich selbst bewegt, wird nicht
                              mehr zwischen den Bildern des Spiels weitergeführt (es doppelt sich
                              dafür, wenn es durchs Bild zieht).
Der Rahmen am Ziel sieht falsch aus           mark_move=0 in mw4vr.ini: Er wird wieder mit dem HUD gezeigt
                              (und springt bei niedriger Bildrate beim Drehen dem Ziel hinterher).
Ein Fehler, der mit v12 kam                   [vr] api=0 in mw4vr.ini: MW4VR zeichnet auf seine eigene Art
                              wie bis v11.101, nicht über die Schnittstelle von MW4Engine (dann
                              ohne world_move) - bitte melden, was das behebt.
Spiegelungen auf dem Wasser flimmern          water_reflection=0.3 und water_reflection_scale=0.5 in
                              mw4hook.ini (die gespiegelte Szene wird ohne Kantenglättung gezeichnet).
Dinge verschwinden am Bildrand                fov=130 in mw4hook.ini.
Spiel endet, wenn das Headset schläft         Behoben: Das Spiel läuft weiter, wenn sein Audiogerät verschwindet
                              (sound_keep=1 in mw4vr.ini, so kommt der Mod), und klingt wieder,
                              sobald eines da ist.
Spiel stürzt beim Start ab    Liegt die dinput.dll des Mods im Spielordner?
Windows fragt nach Administratorrechten       Mit mw4vr_start.cmd starten, nicht mit der exe.
Cockpit zu groß oder klein, Sitz falsch       Strg+Einfg / Entf und Strg+Pfeile, dann Strg+F10.
Neuer Build von MW4Engine     Teile von MW4VR schalten sich ab, bis MW4VR angepasst ist.

Bekannte Grenzen: keine Bewegungs-Controller; Menüs und Filme sind eine Leinwand vor dir; beim
Seitenblick per Pfeiltasten kann der eigene Mech in ein MechWarrior-5-Cockpit ragen (nicht, wo der Mod
die Arme des Mechs hat: dort wird der Mech des Spiels weggelassen).


EINSTELLUNGEN TEILEN, FEHLER MELDEN
-----------------------------------
Jeder Mech will Sitz, Größen und HUD-Plätze einmal eingestellt haben - und es gibt über hundert Mechs.
Wenn du welche gut eingestellt hast, teile sie bitte, damit die nächste Version sie für alle mitbringt:
  mw4vr_mechs.ini                  Sitz, Größen und HUD-Plätze je Mech (Spiel-Cockpits und
                                   MechWarrior-5-Cockpits)
  mw4vr_cockpits\<Cockpit>.ini     Augenplatz, Größe, Monitore und Glas-Anzeigen eines
                                   MechWarrior-5-Cockpits
Nur diese .ini-Dateien - niemals die .mwc-Cockpitdateien: die sind MechWarrior-5-Inhalt.

Schicken, Fehler melden oder Funktionen wünschen: als Issue auf GitHub:
  https://github.com/kashban/Mechwarrior-4-VR-Mod/issues
Bei Fehlern bitte mw4vr.log anhängen und Mech, Karte und Headset nennen.


DANK UND LIZENZ
---------------
MW4Engine DX11 (mw4hook.dll) ist das Werk seines Autors; MW4VR baut nur darauf auf. MechWarrior ist
eine Marke von Microsoft; Spiel und MekPak gehören ihren Eigentümern. Bäume: Poly Haven (CC0).
MW4VR: Copyright (c) 2026 Kashban, PolyForm Noncommercial License 1.0.0 (siehe LICENSE) - frei für
jede nichtkommerzielle Nutzung. Quelltext und neue Versionen: https://github.com/kashban/Mechwarrior-4-VR-Mod
