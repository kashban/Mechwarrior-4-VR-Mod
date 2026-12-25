// What help.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_HELP_H
#define MW4VR_HELP_H

extern volatile bool g_helpOn;
extern bool g_helpPause, g_helpClock;
// into the HUD layer's picture tex (w x h used of it), while the page is up: its far middle
void helpDraw(ID3D11DeviceContext *ctx, ID3D11Texture2D *tex, UINT w, UINT h, float L, float R, float T, float B);
// while the page is up and has been drawn: where it lies in that picture, in pixels (left, top, right, bottom)
bool helpBox(UINT *box);
// the page's place in that picture (u0 v0 u1 v1, parts of it)
void helpRect(float L, float R, float T, float B, float *rc);
extern volatile LONGLONG g_helpOffQpc; // what the page's time adds up to, in the counter's units
extern volatile DWORD g_helpOffMs;     // and in milliseconds
// once, in the first battle frame (the game is unpacked and mw4hook loaded by then)
void helpClocks();
// What was typed while the game waited is thrown away, so the game does not act on it afterwards (Esc: its own
// pause menu): the key-down messages in the window's queue, and the keyboard's buffer in DirectInput (through
// our dinput.dll, if it is the one loaded). The releases stay, so no key the game knew as held stays held -
// only in DirectInput's buffer they go too: a key held before the page and let go while it was up counts as
// held until it is pressed again.
void helpForgetKeys(bool tell = true);
// mw4hook's own interface, at every frame's end: the game's clocks nearly stand still while the page is up
void helpSlow(bool on);
struct HelpText {     // a line of the page
    std::wstring key; // empty: a heading
    std::wstring what;
};
// the page on (the controllers' one instead of the keys': they opened it) or off
void helpShow(bool on, bool pads);
void helpNext();  // a button of the controllers: their second page, then off
float helpWide(); // the page up is a board of its own (the controllers'): its width in metres, 3 m ahead; else 0
// Ctrl+F1, once a frame: the page on / off (on only in a battle, where it can be seen); Esc closes it too
void helpKey(bool battle);

#endif // MW4VR_HELP_H
