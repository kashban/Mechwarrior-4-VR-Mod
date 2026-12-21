// A picture between two of the game's ([vr] turn_between) - see between.cpp. Read through mod.h.
#ifndef MW4VR_BETWEEN_H
#define MW4VR_BETWEEN_H

bool betweenOn();
// the renderer finished a view's world, and our cockpit is drawn into it: what of the view is the cockpit's
void betweenMask(ID3D11DeviceContext *c, int view, ID3D11ShaderResourceView *depth, bool reversed, float nearD, bool seated);
// the masks of this frame's views for an eye (0 its whole view, 1 its middle); false: not all of them are there
bool betweenMasks(int eye, bool fine, ID3D11ShaderResourceView **two);
// an eye's finished picture (its alpha: the cockpit's and the HUD's share) into `to`, its world turned by the rows; tn: the
// view's tangents left, right, up, down; w, h: the part of both images that is used
bool betweenDraw(ID3D11DeviceContext *c, ID3D11Texture2D *from, ID3D11Texture2D *to, const float *rows, const float *tn,
                 UINT w, UINT h);

#endif // MW4VR_BETWEEN_H
