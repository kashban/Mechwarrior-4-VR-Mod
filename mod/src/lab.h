// What lab.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_LAB_H
#define MW4VR_LAB_H

// [vr] menu_3d: 1 = the MechLab's mech is drawn for each eye and stands in the menu's screen with depth (a trial;
// on the mod's own way, [vr] api=0)
extern int g_labOn;
void labReadIni();
// hooks.cpp: the game wrote a constant buffer anew (all of it)
void labCbData(ID3D11Resource *r, const void *p, UINT sz);
// draws.cpp, before a DrawIndexed of the game's: true - a part of the MechLab's mech, drawn into the eyes'
// images by fn; the game's own draw is left out
typedef void(STDMETHODCALLTYPE *LabDrawFn)(ID3D11DeviceContext *, UINT, UINT, INT);
bool labDraw(ID3D11DeviceContext *c, LabDrawFn fn, UINT a, UINT b, INT d);
// vr.cpp, as a menu's frame goes into an eye's image: the picture to take
ID3D11Texture2D *labEye(ID3D11DeviceContext *c, int eye, ID3D11Texture2D *bb);
// ... and after both: the window on the desktop shows the left eye's
void labWindow(ID3D11DeviceContext *c, ID3D11Texture2D *bb);

#endif // MW4VR_LAB_H
