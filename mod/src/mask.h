// What mask.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_MASK_H
#define MW4VR_MASK_H

extern bool g_maskOn;           // the eyes' pictures get the cockpit's mask (vr.cpp: [vr] world_turn with cockpit_layer)
extern unsigned g_maskFrame[2]; // the frame whose picture of this eye has the mask in its alpha
// the distance the cockpit ends at for the mask where the game's own cockpit is drawn, in the world's units
float maskRange();
// the world's distance in the mask: the alpha is 0.498 * MASK_NEAR over the distance (what is nearer: as if there)
static const float MASK_NEAR = 6.0f;
// at a draw of the CPU path in the main camera's pass: the pass's depth buffer is looked up, once a pass
void maskNote(ID3D11DeviceContext *c);
// after an eye's picture was copied to its texture (hud.cpp, eyeGrab): the mask into the texture's alpha
void maskWrite(ID3D11DeviceContext *c, int e, bool twin, ID3D11Texture2D *eyeTex);

#endif // MW4VR_MASK_H
