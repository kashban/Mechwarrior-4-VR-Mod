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

#endif // MW4VR_CROSS_H
// a paused battle's menu alone: what differs from the HUD's picture kept before the pause
bool crossMenu(ID3D11DeviceContext *c, ID3D11ShaderResourceView *now, ID3D11ShaderResourceView *kept,
               ID3D11Texture2D *dst, UINT w, UINT h);
