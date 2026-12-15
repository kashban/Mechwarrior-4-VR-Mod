// What cross.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_CROSS_H
#define MW4VR_CROSS_H

// part: the cross-hair's part of the HUD picture (w x h), readable by a shader. crossTex: the cross-hair's image
// (w x h). hudTex: the HUD layer's image; the part lies at x0, y0 in it. fmt: both images' format.
// three vertices drawn (from first) with the runtime's own Draw, past the mod's hook
void crDraw3(ID3D11DeviceContext *c, UINT first);
void crDrawN(ID3D11DeviceContext *c, UINT count, UINT first);
bool crossSplit(ID3D11DeviceContext *c, ID3D11ShaderResourceView *part, ID3D11Texture2D *crossTex,
                ID3D11Texture2D *hudTex, UINT x0, UINT y0, UINT w, UINT h, DXGI_FORMAT fmt);

// a paused battle's menu alone: what differs from the HUD's picture kept before the pause
bool crossMenu(ID3D11DeviceContext *c, ID3D11ShaderResourceView *now, ID3D11ShaderResourceView *kept,
               ID3D11Texture2D *dst, UINT w, UINT h);
// A part of the HUD's picture that stays ([vr] enabled=2): left, top, right, bottom, parts of the picture; dv: shown
// that much lower (parts of the height)
struct CrossPart {
    float u0, v0, u1, v1, dv;
};
// A part of the HUD's picture on the cockpit's glass ([vr] enabled=2): its corners in dst (top left, top right,
// bottom left, bottom right; clip space: x, y, z, w), its left, top, right, bottom in the picture. solid: as it is,
// nothing of what lies under it (a small camera's window).
struct CrossQuad {
    float p[4][4];
    float uv[4];
    bool solid;
};
// On the monitor, a mission's first pictures held back (api.cpp). crossSheet: the HUD's picture (premultiplied; the
// renderer lays it over the world) is a black sheet this dense and nothing else. crossDark: a finished picture of
// w x h is made this much darker, 1 = black. false: the picture is as it was.
bool crossSheet(ID3D11DeviceContext *c, ID3D11Texture2D *hud, float a);
bool crossDark(ID3D11DeviceContext *c, ID3D11RenderTargetView *rt, UINT w, UINT h, float a);
// dst is emptied and gets these parts of hud (a copy of it), each at its own place, and then the nq rectangles of
// quad over them. false: dst is as it was.
bool crossFlat(ID3D11DeviceContext *c, ID3D11Texture2D *dst, ID3D11ShaderResourceView *hud, const CrossPart *part,
               int n, const CrossQuad *quad, int nq);

#endif // MW4VR_CROSS_H
