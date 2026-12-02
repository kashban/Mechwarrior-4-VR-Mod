// What mask.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_MASK_H
#define MW4VR_MASK_H

extern bool g_maskOn;           // the eyes' pictures get the cockpit's mask (vr.cpp: [vr] world_turn with cockpit_mask)
extern unsigned g_maskFrame[2]; // the frame this eye's mask was made in
// each eye's mask, as large as its picture, 16 bits: 1 is the cockpit; below 0.95 it is the world and tells how
// far - 0.9 * MASK_NEAR over the distance (0: far away; nearer than MASK_NEAR: as if there)
extern ID3D11Texture2D *g_maskZ[2];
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
// Such a thing is not the cockpit, though: the thread carries it on by its own way (vr.cpp). The mask tells which
// thing a pixel is of - MASK_OBJ0 + (its number + 0.5) * MASK_OBJ_STEP, MASK_OBJS numbers; things that go the same
// way share one - and maskObjects tells each number's way. A thing beyond the numbers is the cockpit's (1).
static const float MASK_OBJ0 = 0.9925f, MASK_OBJ_STEP = 0.00025f;
enum { MASK_OBJS = 28 };
// this frame's moving things, for the thread: for each number its way in the world since the frame before, in the
// view's axes as the runtime has them (x right, y up, z back), and its distance. Told: how many (0: not known)
int maskObjects(float (*out)[4]);
// view.cpp: the main camera's world -> clip matrix of the pass that runs (an eye's)
void maskView(const float *w);
// draws.cpp: a DrawIndexed of the game's, before it is passed on
void maskObject(ID3D11DeviceContext *c);
// what moves is known for this frame's pictures (else, from outside: what is nearer than g_maskOutRange stays)
bool maskMoveKnown();
// after an eye's picture was copied to its texture (hud.cpp, eyeGrab): that eye's mask is made
void maskWrite(ID3D11DeviceContext *c, int e, bool twin, ID3D11Texture2D *eyeTex);

#endif // MW4VR_MASK_H
