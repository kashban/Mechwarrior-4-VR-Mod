// What api.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_API_H
#define MW4VR_API_H

#include "mw4hook_api.h"

// mw4hook offers its own interface (MW4Hook_GetApi, its SDK) and it is in use: the renderer draws both eyes into
// our images itself, and nothing of the mod's own way - the camera hook, the draws repeated, the patched
// matrices, the HUD's own target, the hooks of Direct3D - is installed.
extern bool g_apiMode;
// [vr] enabled=2: on the monitor, without a headset - a cockpit of our own in the game's one picture (api.cpp).
// With enabled=3 too, once no headset was found (vr.cpp, vrApiInit).
extern bool g_flat;
// in the headset: the game's glance to a side that was taken out of the eyes in this frame (radians; 0: none) -
// what the game drew for its turned camera (the cross-hair, the marks on targets) lies that far to the side
float apiGlanceTaken();
// The renderer leaves the player's own mech out of this frame's main views (a frame's beginning). false: it
// cannot, or did not.
bool apiHideMech();
bool apiHideMechKnown(); // the renderer has that function
// The game's own time at this many times its speed until told anew (0..4); Known: the renderer can.
bool apiGameTimeKnown();
bool apiGameTime(float scale);
bool apiFourViews(); // the renderer takes four views in a frame
// What the client has pressed and moved, told to the game by the renderer (null: nothing any more). Known: it can
bool apiInputKnown();
bool apiInput(const MW4InputState *state);
extern bool g_apiPaused; // this frame is a paused battle's (its menu is up)
extern bool g_apiScreenUp; // this frame is a screen's opened from that menu (the options): one flat picture
extern int g_apiHold;    // [vr] load_hold: a mission's first pictures are held back until all of it is loaded
extern bool g_apiMenu;   // this frame is a menu's own screen, one flat picture (no battle, cutscene or loading screen)

// main.cpp, before the game's device is made: is the interface there, and wanted ([vr] api, 1 unless 0)?
bool apiProbe();
// main.cpp, once the game's device is there: the callback for the frame's phases is handed over
void apiRegister();

// vr.cpp: the session on the renderer's device (once; false: no VR)
bool vrApiInit(ID3D11Device *dev, ID3D11DeviceContext *ctx);
// the game camera's view of the frame that begins (the interface's: 4x4, the world -> the eye's space); null:
// none. For [vr] world_turn: the picture is carried on by the camera's turn and way between the game's frames
void vrApiCamera(const float *view);
bool vrApiTurns(); // the mech turned since the frame before: enough for a picture between
void vrApiBetween(ID3D11DeviceContext *ctx); // [vr] turn_between: is it time for the picture between two frames? (a phase)
bool vrApiCameraNow(float *m); // ... as it is kept: the camera's matrix into the world (3x4, z ahead); false: none
// a frame begins. 0: nothing begun (no session); 1: begun, nothing to draw; 2: begun, and eyes holds both eyes'
// views and images. camera: the frame has a battle's camera
int vrApiBegin(MW4Eye *eyes, bool camera);
// what a frame's end shows beside the eyes
struct ApiEnd {
    bool stereo;           // the renderer drew both eyes
    bool dark;             // ... but they are not shown yet (the world is not complete)
    ID3D11Texture2D *flat; // no eyes: the game's picture (a menu, a film), shown as a screen
    ID3D11Texture2D *flatR; // ... and the right eye's own, where flat is the left eye's ([vr] menu_3d); else null
    ID3D11Texture2D *hud;  // with the eyes: the HUD's picture (premultiplied), shown far ahead
    float p00, p11;        // the game camera's projection: what the HUD's picture spans
    bool paused;           // a paused battle: the HUD's picture is its menu, shown as one screen
    int nCam;              // the small cameras' windows in the HUD's picture (zoom, the target's view) ...
    float cam[4][4];       // ... each left, top, right, bottom, parts of the picture
    float hold;            // a battle's first pictures come up: a black sheet this dark over the view (0: none)
};
// the tangents an eye of this frame is drawn with - left, right, up, down - as vrApiBegin told the renderer
extern float g_apiTan[4][4]; // (the third and fourth: the eyes' middles, inset.cpp)
// the frame ends: the images go back, and on to the headset
void vrApiEnd(ID3D11DeviceContext *ctx, const ApiEnd &end);
// [vr] enabled=2, on the monitor: into is emptied and gets of the HUD's picture (hud, a copy) what the cockpit's
// monitors do not show. cam: the small cameras' windows. false: not done
bool vrFlatHud(ID3D11DeviceContext *ctx, ID3D11Texture2D *into, ID3D11Texture2D *copy, ID3D11ShaderResourceView *hud,
               const float (*cam)[4], int nCam);
// ... and a paused battle's menu alone in it (copy: each frame's picture of the HUD). false: into is as it was
bool vrFlatMenu(ID3D11DeviceContext *ctx, ID3D11Texture2D *into, ID3D11Texture2D *copy, bool paused);
// an eye's image of this frame while it is held (between vrApiBegin and vrApiEnd); null: none
ID3D11Texture2D *vrApiEyeTex(int e);

#endif // MW4VR_API_H
