// What mask.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_MASK_H
#define MW4VR_MASK_H

extern bool g_maskOn;           // the eyes' pictures get the cockpit's mask (vr.cpp: [vr] world_turn with cockpit_mask)
extern unsigned g_maskFrame[2]; // the frame this eye's mask was made in
// each eye's mask, as large as its picture, 16 bits: 1 is the cockpit; below 0.95 it is the world and tells how
// far - 0.9 * MASK_NEAR over the distance (0: far away; nearer than MASK_NEAR: as if there)
extern ID3D11Texture2D *g_maskZ[2];
// What moves, carried on (mw4hook's interface, vr.cpp's thread): for each eye a picture half as large as the
// mask, 16 bit floats. Where a thing has moved by its own - the renderer's motion of the pixel is not what the
// camera's own step makes of a point that stands at its depth - xy is that difference, in parts of the picture
// (y down) for the one frame, z how far the thing is (the mask's value) and w is 1; else all of it is 0. The cockpit
// and the arms are 0.
extern ID3D11Texture2D *g_maskMv[2];
extern unsigned g_maskMvFrame[2]; // the frame it was made in
extern bool g_maskMvSlow; // it also tells what moves too slowly to be carried on ([vr] world_move=2, to look at)
extern bool g_maskCarry;          // vr.cpp has textures to hand it to the thread in: it is made
// the distance the cockpit ends at for the mask where the game's own cockpit is drawn, in the world's units
float maskRange();
// From outside the mech (vr.cpp, [vr] world_outside): what is nearer than this, in the world's units, is the mech
// the camera goes about and stays as the cockpit does from the seat. 0: nothing stays.
extern float g_maskOutRange;
// the nearest distance the mask tells, in the world's units
static const float MASK_NEAR = 6.0f;
// The mech's arms that swing with its steps (arms.cpp) are the cockpit's, but tell which arm and how far: the left
// arm MASK_ARM_L, the right one MASK_ARM_R, each plus MASK_ARM_SPAN over the distance in metres (1 m and nearer:
// the whole span). By that the thread carries their swing on (vr.cpp). The cockpit itself is 1.
static const float MASK_ARM_L = 0.955f, MASK_ARM_R = 0.975f, MASK_ARM_SPAN = 0.015f;
// at a draw of the CPU path in the main camera's pass: the pass's depth buffer is looked up, once a pass
void maskNote(ID3D11DeviceContext *c);
// the game binds render targets with this depth view (draws.cpp): in the main camera's pass, the first one as
// large as the picture is the pass's depth buffer - also where no cockpit is drawn (a mission's intro, the views
// from outside)
void maskTarget(ID3D11DeviceContext *c, ID3D11DepthStencilView *dsv);
// the game clears a depth view to this depth (draws.cpp): one cleared to the nearest depth is not the scene's
void maskCleared(ID3D11DeviceContext *c, ID3D11DepthStencilView *dsv, float depth);
// What moves, from outside the mech. The world's picture is carried on as if all of it stood; a mech that walks -
// the player's own, which the camera follows, above all - is not where that says, and doubled. The game hands a
// rigid object's shader its matrix into clip space for this frame and the last (replay.cpp keeps what the game
// writes, with [vr] replay_right 1 or 2): an object whose two do not fit the camera's own way has moved, and what
// lies about it in the picture, at its distance, stays as it was drawn - the mask says cockpit there.
// view.cpp: the main camera's world -> clip matrix of the pass that runs (an eye's)
void maskView(const float *w);
// draws.cpp: a DrawIndexed of the game's, before it is passed on
void maskObject(ID3D11DeviceContext *c);
// what moves is known for this frame's pictures (else, from outside: what is nearer than g_maskOutRange stays)
bool maskMoveKnown();
// after an eye's picture was copied to its texture (hud.cpp, eyeGrab): that eye's mask is made
void maskWrite(ID3D11DeviceContext *c, int e, bool twin, ID3D11Texture2D *eyeTex);
// mw4hook's interface (api.cpp, in WORLD_DONE for an eye, our cockpit drawn): that eye's mask, w x h as its
// picture, from the depth buffer the renderer tells. depthSrv: that buffer as a shader reads it (null: a view is
// made), depthDsv: as the arms are tested against it; reversed: nearer is larger; nearD: the near plane's
// distance; seated: the camera sits in the mech. motion, worldToClip: the renderer's motion of the picture and
// this view's world -> clip matrix (null: none) - from outside, what moves is told by them
void maskWriteApi(ID3D11DeviceContext *c, int e, ID3D11Texture2D *depth, ID3D11ShaderResourceView *depthSrv,
                  ID3D11DepthStencilView *depthDsv, bool reversed, float nearD, bool seated, UINT w, UINT h,
                  ID3D11Texture2D *motion, const float *worldToClip);

#endif // MW4VR_MASK_H
