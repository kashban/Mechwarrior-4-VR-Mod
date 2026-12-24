// What inset.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_INSET_H
#define MW4VR_INSET_H

// the frame's eyes are drawn as a coarse whole and a finer middle ([vr] inset)
bool insetOn();
// Once, when the eyes' size is known: w x h is the whole view's picture; with the inset on, it is the size of the
// headset's image afterwards, and the pictures are made. format: the headset's images'
void insetSize(UINT *w, UINT *h, DXGI_FORMAT format);
// A frame's eyes as told to the renderer (room for four; the first two filled in, g_apiTan with them): with the
// inset on they draw into pictures of its own, and the middles come after them. How many views there are now
int insetViews(MW4Eye *eyes);
// [vr] inset_calm=2: the coarse pictures (views 0 and 1) are mixed with their frames before; a new frame's share, 0:
// not mixed
float insetCalmShare(int view);
// the part of the headset's image that is drawn and handed over ([vr] inset_out, read while the game runs); left as
// it is without the inset
void insetUsed(UINT *w, UINT *h);
// the settings were read again: the pictures' sizes may change while the game runs (the headset's image keeps its own)
void insetRead();
// the frame is handed to the headset; waitMs: how long that waited for the graphics chip ([vr] inset_auto)
void insetPace(float waitMs);
DXGI_FORMAT insetPlain(DXGI_FORMAT f); // the format that holds the encoded values as they are
void insetDone(int eye); // the renderer has finished this view
// the frame's end: smoothed (aa.cpp) and put together into the headset's images
void insetCompose(ID3D11DeviceContext *c, ID3D11Texture2D *left, ID3D11Texture2D *right);

#endif // MW4VR_INSET_H
