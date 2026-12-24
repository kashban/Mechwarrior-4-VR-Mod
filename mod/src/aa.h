// What aa.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_AA_H
#define MW4VR_AA_H

// [vr] edge_aa, temporal_aa, temporal_aa_share and temporal_aa_sharpen are read (with the headset's other settings, again while the game runs)
void aaReadIni();
// an eye's finished picture has its edges smoothed, in place (tex must be a render target); nothing with edge_aa=0
// firm=false: not sharpened, whatever [vr] sharpen says
void aaApply(ID3D11DeviceContext *ctx, ID3D11Texture2D *tex, bool firm = true);
// the runtime's own Draw, past the mod's hook in it (n vertices, no buffer)
void aaDraw(ID3D11DeviceContext *c, UINT n);

// mw4hook's interface, WORLD_DONE: an eye's picture (linear light, our cockpit in it) is mixed with what that eye's
// frames before came to; nothing with temporal_aa=0
void aaTemporal(const MW4FrameInfo *info, int eye, float cockpitDepth);
// after our cockpit is drawn: the cockpit's pixels of a coarse picture are mixed with their frames before as well, by
// the cockpit's own way ([vr] inset_calm=2, inset.cpp; else nothing)
void aaSeat(const MW4FrameInfo *info, int eye);
// once a frame: Ctrl+F2 (with Shift), Ctrl+F3 / F4 (with Shift) change the settings above, saved and told in the
// headset
void aaKeys();

#endif // MW4VR_AA_H
