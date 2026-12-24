// mw4hook's interface for a VR client, version 1, as MW4Engine DX11 v1.0.8 exports it - and what later builds
// appended to it (the version stayed 1: a host tells by its structures' sizes how far its own reach).
//
// This is the mod's own description of that binary interface: what mw4hook.dll expects and hands over when
// MW4Hook_GetApi(1) is asked for. The order and types of the fields, the order of the functions in the table,
// the numbers of the screens and phases and the names are the interface's; the notes are ours and say what the
// mod found (docs/mw4hook_api_1.0.8.md). It is not the renderer's SDK header, and nothing of this file is needed
// to build the renderer. 32 bit, cdecl, the compiler's default packing.
#ifndef MW4VR_MW4HOOK_API_H
#define MW4VR_MW4HOOK_API_H

#include <stdint.h>
#include <d3d11.h>

#define MW4HOOK_API_VERSION 1u

// which screen of the game a frame shows
typedef enum MW4Screen { MW4_UNKNOWN, MW4_MENU, MW4_LOADING, MW4_BATTLE, MW4_PAUSED, MW4_CUTSCENE } MW4Screen;

// the places in a frame the client's callback is called at
typedef enum MW4Phase {
    MW4_FRAME_BEGIN,        // before the main camera's scene is walked: the eyes and the settings are told here
    MW4_WORLD_DONE,         // an eye's world is drawn and lit (linear, 16 bit floats): colour, depth, motion
    MW4_EYE_DONE,           // an eye's picture is in the client's image
    MW4_HUD_BEGIN,
    MW4_HUD_DONE,           // the HUD's picture, premultiplied
    MW4_BEFORE_PRESENT,     // the picture for the window is whole
    MW4_SMALL_CAMERA_BEGIN, // a small camera's window (zoom, the target's view)
    MW4_SMALL_CAMERA_DONE
} MW4Phase;

// A camera: two 4x4 matrices of floats, row-major, on column vectors. view: the world (metres) -> the eye's space
// (x right, y up, -z ahead). projection: that space -> clip space.
typedef struct MW4VR_Camera {
    float view[16];
    float projection[16];
} MW4VR_Camera;

// an eye, told by the client at FRAME_BEGIN
typedef struct MW4Eye {
    float fromCamera[16];                      // the eye against the main camera: 4x4, row-major, metres; the last
                                               // row 0 0 0 1
    float tanLeft, tanRight, tanUp, tanDown;   // the view's edges, tangents with their signs (left and down below 0)
    ID3D11Texture2D *colour;                   // the image the eye's picture is drawn into
    DXGI_FORMAT format;                        // ... as this format
    uint32_t arraySlice;
} MW4Eye;

// a part of the HUD as the game drew it in this frame (HUD_DONE)
typedef struct MW4HudPart {
    const char *name; // the game's name of the part: HUDWeapon, GUIRadarManager, HUDReticle ...
    float rect[4];    // left, top, right, bottom, parts of the HUD's picture: all its vertices lie in there
} MW4HudPart;

// keys and the mouse as the client has them pressed and moved (SetInputState)
typedef struct MW4InputState {
    uint32_t size;
    uint8_t keys[32];           // Win32's virtual keys, one bit each: bit k % 8 of byte k / 8
    int32_t dx, dy, wheel;      // added once, at the game's next reading of its input
    int pointerValid;           // the pointer's place is told:
    float pointerX, pointerY;   // parts of the game's picture
} MW4InputState;

// what the callback is told. The textures and views are lent for the call alone.
typedef struct MW4FrameInfo {
    uint32_t size, frame; // size: this structure's, as the host has it - later fields only where it reaches
    MW4Screen screen;
    int worldComplete;    // the world is whole (terrain, plants)
    int smallCamera;      // 0: the main camera or none, 1: the zoom, 2: the target's view
    float smallRect[4];   // its window: left, top, right, bottom, parts of the window's picture
    float fogStart, fogEnd, nearDistance, farDistance;
    float viewNearDistance, viewFarDistance; // the distances the eyes are clipped at
    int fogCullSafe, reversedDepth, stereo, night, hudSeparate;
    const char *map;
    MW4VR_Camera mainCamera;
    int cameraValid;
    ID3D11Device *device;
    ID3D11DeviceContext *context;
    ID3D11Texture2D *colour;
    ID3D11RenderTargetView *colourRtv;
    ID3D11Texture2D *depth;
    ID3D11DepthStencilView *depthDsv;
    ID3D11ShaderResourceView *depthSrv;
    ID3D11Texture2D *motion; // xy: a pixel's place in this frame less its place in the last, parts of the picture,
                             // y down
    float worldToClip[16];   // WORLD_DONE: this view's world -> clip matrix, the raster's jitter in it
    float jitterPixels[2];
    uint32_t arraySlice, width, height;
    // appended since (told by size):
    const char *mission;
    int cockpitView, cockpitPoseValid; // a cockpit shape of the player's is in this view; its pose is told
    float cockpitToWorld[12];          // 3x4, row-major, the world's metres
    int environmentValid, sunValid;
    float sunDirection[3], sunColour[3], ambientColour[3]; // towards the sun, in the world; linear colours
    // appended with the build of 2026-12-18 (told by size):
    uint32_t viewCount;         // the views taken in this frame: 0, 2 or 4
    HWND gameWindow;
    RECT pictureRect;           // the picture in the window, the window's own pixels
    int pointerValid;
    float pointerX, pointerY;   // the cursor, parts of pictureRect (outside it: below 0 or above 1)
    const char *playerModel;    // the player's vehicle: its model's file ("" where there is none) and its class
    const char *playerClass;
    uint32_t pendingTextureJobs; // WORLD_DONE: textures the renderer has yet to make
    int modelsSettled, clutterSettled, waterReady; // ... its models and plants are loaded; the water's maps
    const MW4HudPart *hudParts; // HUD_DONE: the HUD's parts of this frame, lent for the call
    uint32_t hudPartCount;
    double gameTime, realTime;  // seconds: the game's own time, and its clock that always runs
    float gamePointerX, gamePointerY; // the mouse as the game has it, parts of the picture
    int32_t gameMouseDx, gameMouseDy, gameMouseWheel;
    uint32_t gameMouseButtons;
} MW4FrameInfo;

typedef void(__cdecl *MW4PhaseCallback)(MW4Phase phase, int eye, const MW4FrameInfo *info, void *user);

// the table MW4Hook_GetApi returns. A function the host does not have is null; the settings hold for one frame.
typedef struct MW4HookApi {
    uint32_t version, size;
    const char *build;
    int(__cdecl *SetPhaseCallback)(MW4PhaseCallback callback, void *user);
    int(__cdecl *SetEyes)(const MW4Eye *eyes, uint32_t count);
    int(__cdecl *SetHudTarget)(ID3D11Texture2D *target);
    int(__cdecl *SetCockpitVisible)(int visible);
    int(__cdecl *SetFogCull)(int enabled);
    int(__cdecl *SetWaterReflection)(int enabled);
    const MW4FrameInfo *(__cdecl *GetFrameInfo)(void);
    int(__cdecl *SetCullFrustum)(const float planes[6][4]);
    int(__cdecl *SetRenderSize)(uint32_t width, uint32_t height);
    int(__cdecl *SetFarDistance)(float metres); // appended since (told by size): 0 = no limit of the client's
    // appended with the build of 2026-12-18 (told by size):
    int(__cdecl *SetPlayerMechVisible)(int visible); // FRAME_BEGIN, for this frame: the player's own mech in the
                                                     // main views (not its cockpit: SetCockpitVisible)
    int(__cdecl *SetStartupDisplayMode)(int windowed, uint32_t width, uint32_t height); // in MW4Hook_Startup only
    // These three hold until they are told anew:
    int(__cdecl *SetGameTimeScale)(float scale);     // 0..4: the game's own time; 0 stands still, 1 as ever
    int(__cdecl *SetInputState)(const MW4InputState *state); // null: nothing of the client's is pressed any more
    int(__cdecl *SetBackgroundMode)(int enabled);    // the game draws and takes the client's input without the focus
} MW4HookApi;

// The layout, where a slip would not show until the game runs (32 bit: a pointer is four bytes).
static_assert(sizeof(MW4VR_Camera) == 128 && sizeof(MW4Eye) == 92, "mw4hook's interface: an eye's layout");
static_assert(offsetof(MW4FrameInfo, mainCamera) == 84 && offsetof(MW4FrameInfo, device) == 216 &&
                  offsetof(MW4FrameInfo, worldToClip) == 248 && offsetof(MW4FrameInfo, mission) == 332 &&
                  offsetof(MW4FrameInfo, viewCount) == 436 && offsetof(MW4FrameInfo, playerModel) == 472 &&
                  offsetof(MW4FrameInfo, hudParts) == 496 && offsetof(MW4FrameInfo, gameTime) == 504 &&
                  offsetof(MW4FrameInfo, gameMouseButtons) == 540 && sizeof(MW4FrameInfo) == 544,
              "mw4hook's interface: the frame's layout");
static_assert(offsetof(MW4HookApi, SetFarDistance) == 48 && offsetof(MW4HookApi, SetPlayerMechVisible) == 52 &&
                  sizeof(MW4HookApi) == 72,
              "mw4hook's interface: the table's layout");
static_assert(sizeof(MW4HudPart) == 20 && sizeof(MW4InputState) == 60, "mw4hook's interface: the parts' layout");

#endif // MW4VR_MW4HOOK_API_H
