// What mw5.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_MW5_H
#define MW4VR_MW5_H

typedef void(STDMETHODCALLTYPE *Mw5PFN_DrawIdx)(ID3D11DeviceContext *, UINT, UINT, INT);
extern int g_mw5State; // 0: not loaded yet, 1: ready, -1: failed (stays off)
extern volatile bool g_mw5On;
extern wchar_t g_mw5Name[64];
// Not while the game draws no cockpit (a mission's intro, seen from outside). Which cockpit: by the mech's name as
// the game tells it, from the battle's first frame (mw5ForMech) - not only once the mech's profile is recognised
// by its cockpit's shape, which takes seconds and showed the cockpit chosen for all mechs until then.
// Nor while the camera is outside the mech in a battle (the third-person view, g_mechSeat).
static inline bool mw5Waiting() { return g_mechOn && g_doubleDraw && (!g_mechSeated || g_mechSeat.outside); }
static inline bool mw5Active() { return g_mw5On && g_mw5State == 1 && !mw5Waiting(); }
// An eye's view of the cockpit a frame ago from its view now (3x4), where the cockpit was drawn in both frames. front:
// the share of the depth range that is the cockpit's alone; nearD: its near plane
bool mw5SeatStep(int e, float *step, float *front, float *nearD);
// the monitors show the HUD (the near HUD quads are then left out, vr.cpp)
bool mw5ScreensOn();
// a monitor's piece of the HUD image that reaches below the top strip (a list set longer by hand): the far HUD
// does not show that again
void mw5MonitorLists(McHud &hd, float T);
// The parts of the HUD shown on the glass: those no monitor shows, with a width. 0: none (no cockpit of our own).
int mw5GlassItems(GlassItem *out);
// the parts of the HUD image's top strip (above v = T) the monitors show, as spans of u in rising order
int mw5TopSpans(float T, float (*iv)[2]);
// the left side column of the HUD image (u < L): how far down the monitors' second parts reach (0: none)
float mw5LeftAltBottom(float L);
// The lance list on the glass or on a monitor, with its open orders menu: the column of the HUD image (u) that tells
// how far down the menu reaches, and the row (v) the part ends at without being told. mw5LanceDown: it reaches down to
// v now (0: no further than that row); other: something else stands below it, above the row mw5LanceHoldTo.
// mw5LanceHold: the far HUD's left column begins below this row (0: where it would anyway) - the answer about the
// menu comes pictures late, and until then the far HUD would show the menu's end.
void mw5LanceColumn(float *u, float *v);
void mw5LanceDown(float v, bool other);
float mw5LanceHoldTo();
float mw5LanceHold();
// The weapon list on a monitor: the column of the HUD image (u) that tells how far down the list drawn reaches, and
// that end as found (v; 0: no list in the picture). A monitor that shows the list as it comes shows it down to there.
float mw5WeaponsColumn();
void mw5WeaponsDown(float v);
// at Present, with the HUD image of this frame complete
void mw5HudCopy(ID3D11DeviceContext *c, ID3D11Texture2D *hud);
// The HUD's parts as the renderer names them in this frame (mw4hook's interface, where it tells): Begin, then each
// with its rectangle of the HUD's picture (left, top, right, bottom). Heat and speed are taken from there.
void mw5HostPartsBegin();
void mw5HostPart(const char *name, const float *rc);
extern unsigned g_m5PassFrame[2];
extern int g_m5PassDraws[2], g_m5PassOrd[2], g_m5PassCk[2];
extern unsigned g_m5AllDraws; // every Draw / DrawIndexed of the immediate context, counted on (which draw of the frame
void mw5Draw(ID3D11DeviceContext *c, Mw5PFN_DrawIdx draw, int ckTris);
// Where ours was last drawn for the left eye - the pass's targets, its viewport, the draw method - and the frame
// it was last drawn in for each eye: for the draw that makes up for a pass without one (draws.cpp, mw5Late).
extern ID3D11RenderTargetView *g_m5LateRt[2][8];
extern ID3D11DepthStencilView *g_m5LateDs[2];
extern D3D11_VIEWPORT g_m5LateVp[2];
extern Mw5PFN_DrawIdx g_m5LateDraw;
extern unsigned g_m5DrawnFrame[2];
// The mech's arms (arms.cpp) as they were drawn for each eye, for the cockpit's mask (mask.cpp): the rows of
// shape -> view space without an arm's swing, then P00, P11, the near plane, above 0 = nearer is larger; the
// swing (m); the frame they were drawn in
extern float g_m5ArmM[2][16], g_m5ArmSw[2];
// ... and where the view's axis lies in the picture (mw4hook's interface: an eye's view is not the same to both
// sides): clip x = P00 x + [0] z, clip y = P11 y + [1] z
extern float g_m5ArmOff[2][2];
extern unsigned g_m5ArmFrame[2];
extern bool g_m5LateNow; // mw5Draw is called from mw5Late
void mw5Late(ID3D11DeviceContext *c);
// mw4hook's own interface, in WORLD_DONE for eye e: our cockpit into the lit picture
void mw5DrawApi(ID3D11DeviceContext *c, int e, const MW4FrameInfo *info);
// the same into the game's one picture, with the game camera's own view ([vr] enabled=2, on the monitor)
// turn: the cockpit's turn against the camera (3x3; a glance to the side), cockpit -> view
void mw5DrawFlat(ID3D11DeviceContext *c, const MW4FrameInfo *info, const float *turn);
// where a point of the cockpit's lies in that picture (mw5.cpp); false: no cockpit of ours in this frame
bool mw5FlatView(float *m, float *view);
void mw5SunTold(const float *dir, const float *rgb, float on);
// The part the keys change, for some seconds after it was chosen, placed or changed: a yellow frame around it in
// the HUD picture of this frame - seen wherever the part is shown, on a monitor, on the glass or in the row.
void mw5HighlightDraw(ID3D11DeviceContext *c, ID3D11RenderTargetView *into = nullptr);
// hot keys, once a frame
void mw5OnPresent();

#endif // MW4VR_MW5_H
