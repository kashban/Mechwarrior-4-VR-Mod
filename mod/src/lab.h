// What lab.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_LAB_H
#define MW4VR_LAB_H

#include <functional>

// [vr] menu_3d: 1 (as it comes) = the MechLab's mech is drawn for each eye and stands in the menu's screen with
// depth; 0 = the menus flat.
// With mw4hook's interface ([vr] api=1) too: the interface hands a menu over as one finished picture, so the
// menu's draws are taken by the mod's hooks there as on its own way - those hooks alone (main.cpp, hookContext).
extern int g_labOn;
void labReadIni();
// hooks.cpp: the game wrote a constant buffer anew (all of it)
void labCbData(ID3D11Resource *r, const void *p, UINT sz);
// draws.cpp, before a DrawIndexed of the game's: true - a part of the MechLab's mech, drawn into the eyes'
// images by fn; the game's own draw is left out
typedef void(STDMETHODCALLTYPE *LabDrawFn)(ID3D11DeviceContext *, UINT, UINT, INT);
bool labDraw(ID3D11DeviceContext *c, LabDrawFn fn, UINT a, UINT b, INT d);
// draws.cpp, before a flat draw of the game's while a frame is captured (mw4vr_capture.txt): what it draws with,
// into the capture's file. args: the indirect draw's buffer (null: a and b are the vertices' count and start)
void labCensus(ID3D11DeviceContext *c, const char *kind, ID3D11Buffer *args, UINT a, UINT b);
// main.cpp: a top-level label of the renderer's begins (null: it ends)
void labLabel(const wchar_t *name);
// draws.cpp, in place of a flat draw of the game's in a menu (fn makes that draw): true - it was made here, for
// the game and once more for each eye, to the side as its place in the frame's order says (the menu in layers)
bool labFlat(ID3D11DeviceContext *c, const std::function<void()> &fn);
// draws.cpp, in place of a copy of the game's (fn makes it, into and from what it is given): true - it was the
// renderer's output pass, the game's target copied into the frame, and it was made here for each eye's picture
bool labCopy(ID3D11DeviceContext *c, ID3D11Resource *to, ID3D11Resource *from,
             const std::function<void(ID3D11Resource *, ID3D11Resource *)> &fn);
// vr.cpp, as a menu's frame goes into an eye's image: the picture to take (the frame, or the eye's own)
ID3D11Texture2D *labEye(int eye, ID3D11Texture2D *bb);
// vr.cpp: this frame has a picture of the menu for each eye
bool labEyes2();
// a menu is up whose draws lab.cpp takes apart (hooks.cpp, draws.cpp: what is worth looking at for it)
bool labMenu();
// api.cpp: the menu's stages, taken by the mod's hooks, put together for each eye (false: none in this frame)
bool labStaged(ID3D11DeviceContext *c, ID3D11Texture2D **eyes);
// api.cpp: a menu's finished picture as a relief - each eye's picture of it (false: none, the menu stays flat)
bool labApi(ID3D11DeviceContext *c, ID3D11Texture2D *pic, ID3D11Texture2D **eyes);

#endif // MW4VR_LAB_H
