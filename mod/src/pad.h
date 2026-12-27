// The headset's hand controllers as the game's keys and mouse ([controllers] in mw4vr.ini) - see pad.cpp.
#pragma once

// once the OpenXR session is there: the actions are made and bound. Without [controllers] enabled=1: nothing
void padInit();
// once a frame of the game, while the session runs: the controllers are read, keys and mouse told to the game
void padFrame();
void padRead(); // the sticks' feel read again from mw4vr.ini
short padGameKey(int vk); // 0x8000 while the controllers hold this key of the game's through the renderer, else 0
// a test plan's key (a virtual key; -1, -2: the left, right mouse button), by the way the controllers' keys go; false: that
// way is not there
bool padPress(int vk, bool down);
// a menu's pointer where the controllers move it (parts of the game's picture); false: it is the system's cursor
bool padPointer(float *x, float *y);
bool padPoint(float x, float y); // ... put there by a test plan; false: the controllers do not have it
unsigned padMouseDown(); // the mouse buttons the controllers hold (bits 0..2: left, right, middle)
struct HelpText;
std::vector<HelpText> padHelp(int page); // page 0 or 1 of what tells what the controllers do (help.cpp shows it)
// 0x8000 while the controllers' HUD mode holds this key down for the mod's own HUD keys (mw5.cpp), else 0
short padHudKey(int vk);
// down on the keyboard, or by the HUD mode's buttons
inline bool padKeyDown(int vk) { return ((GetAsyncKeyState(vk) | padHudKey(vk)) & 0x8000) != 0; }
