// ---------------------------------------------------------------------------------------------
// Everything this mod knows about the insides of the two programs it reaches into:
//
//   mw4hook.dll   the MW4Engine DX11 renderer mod (not ours), build 20261125_d0cbae4
//   MW4Mercs.exe  MechWarrior 4: Mercenaries, MekTek MekPak 3.1c
//
// Addresses, offsets, shader hashes and the names of mw4hook's annotation labels live here and
// nowhere else, so a new build of either program means changes in this one file - and a renderer
// other than mw4hook would be a second file like it. A build that is not the known one: what reads
// or writes mw4hook's memory is switched off (hkBase() gives nullptr; [vr] mw4hook_any_build=1
// tries anyway - every place still checks the code it relies on), the rest goes on.
// The facts are in this header; the functions that use them to find the programs in mw4hook_abi.cpp.
#ifndef MW4VR_MW4HOOK_ABI_H
#define MW4VR_MW4HOOK_ABI_H

// --- mw4hook.dll: data (offsets from its base) ---
enum : uint32_t {
    HK_SCREEN_MODE = 0x4483c8,   // LONG[2]: the game's screen mode (what the cursor is mapped to)
    HK_WATER_REFLECT = 0x4473e0, // byte: the water's planar reflection is wanted in this pass
    HK_PICTURE = 0x49d3d8,       // LONG[2]: the size the battles are drawn at
    HK_PICTURE_KNOWN = 0x49d3e9, // byte: its picture's rectangle is worked out
    HK_PICTURE_RECT = 0x49d3ec,  // LONG[4]: its picture's rectangle in render pixels (what the cursor is mapped with)
    HK_OUT_WINDOW = 0x4c32fc,    // HWND: its output window
    HK_OUT_RECT = 0x4c3300,      // RECT: its output size
    HK_OUT_WIDTH = 0x4c3308,     // (the RECT's right)
    HK_PTR_GETCURSORPOS = 0x4d2258, // the real functions its cursor mapping calls through
    HK_PTR_SETCURSORPOS = 0x4d225c,
    HK_PTR_CLIPCURSOR = 0x4d2260,
    // the game's MLRClipper::DrawShape as mw4hook calls it (for shapes it leaves to the game)
    HK_PTR_DRAWSHAPE = 0x4be294,
    HK_IAT_GETCLIENTRECT = 0x21830c, // import slot
};
// --- mw4hook.dll: code that is checked before the data above is trusted ---
enum : uint32_t {
    HK_AT_PICTURE_READ = 0x14d20, // mov eax, [HK_PICTURE]
    HK_AT_WIDTH_STORE = 0x4edca,  // mov [HK_OUT_WIDTH], eax
    HK_AT_SIZE_CALL = 0x579e9,    // call [HK_IAT_GETCLIENTRECT]
    HK_AT_SIZE_CALL2 = 0x4ed5a,   // the same, where the output size is stored (before HK_AT_WIDTH_STORE)
    HK_CALL_BYTES = 6,            // such a call's length: what it returns to lies this far behind it
    HK_AT_WATER_CHECK = 0xa4750,  // cmp byte ptr [HK_WATER_REFLECT], 0
    HK_AT_GETCURSORPOS = 0xc1a93, // mov eax, [HK_PTR_GETCURSORPOS]
    HK_AT_CLIPCURSOR = 0xc223d,   // mov eax, [HK_PTR_CLIPCURSOR]
    HK_AT_DRAWSHAPE = 0x28a18,    // call [HK_PTR_DRAWSHAPE]
    HK_AT_FOG = 0x27c7e,          // movups [HK_FOG], xmm0 (the deferred view keeps what it last told of the fog)
    HK_FOG = 0x4468c8,            // 5 floats; [3] the fog's start, [4] its end (m; both 0: no fog)
};
// --- mw4hook.dll: shaders (hashes of their bytecode) ---
static const uint64_t HK_VS_TL = 0xad8cee09478ddb12ull;       // the CPU path's screen-space vertex shader
static const uint64_t HK_PS_BACKDROP = 0x3c49bfee1754587bull; // a small camera's backdrop: the frame behind its window
// --- mw4hook.dll: annotation labels (their beginnings) ---
// a shape left to the game that sits this near the camera (game metres) is the cockpit
#define GM_COCKPIT_REACH 2.0f
#define HK_LBL_3D L"3D"                          // top level: the world
#define HK_LBL_HUD L"after 3D"                   // top level: "after 3D: HUD, 2D"
#define HK_LBL_TONEMAP L"tonemap into the frame" // the camera's picture is in the frame
#define HK_LBL_WATER L"water (RTIN"              // the water pass of a camera
#define HK_LBL_SSAA L"SSAA 2x2"                  // a small camera ("... a camera at twice the resolution, WxH at X,Y")
#define HK_LBL_SSAA_SIZE L"resolution, "
#define HK_LBL_CAMERA L"camera:" // "camera: perspective, viewport X,Y WxH (...)"
#define HK_LBL_VIEWPORT L"viewport "

// ---- the right eye's picture from the left eye's draws (replay.cpp) ----
// The shaders' constants that hold the eye's view: name, kind, bytes into the variable. Kinds: 1 = a matrix
// into clip space, 2 = a matrix out of clip space, 3 = a position in the world, 4 = an object's matrix into
// clip space (beside the object's matrix into the world, HK_RP_OBJ_VAR). Found by comparing what mw4hook writes
// for the two eyes ([vr] replay_right=2). Left as the left eye's, though they differ: the camera's place in
// g_mlrFog and g_rtin (fog and the terrain's levels of detail 3 cm off), and the counters of the passes in
// g_vAo, g_vAo2, g_vOrigin, g_vSsgi2.
#define HK_RP_VARS                                                                                                     \
    {"g_mlrToClip", 4, 0}, {"g_mlrPrevToClip", 4, 0}, {"g_vWorldToClip", 1, 0}, {"g_vSsgiPrevClip", 1, 0},             \
        {"g_vClipToWorld", 2, 0}, {"g_vCam", 3, 0}, {"g_vFog", 3, 32}, {"g_fClipToWorld", 2, 0}, {"g_fFog", 3, 32},    \
        {"g_camPos", 3, 0}, {"g_cultCam", 3, 0}, {"g_cardToClip", 1, 0}, {"g_cardCam", 3, 0},                          \
        {"g_wClipToWorld", 2, 0}, {"g_wCam", 3, 0}, {"g_rToClip", 1, 0}, {"g_rEye", 3, 0}
#define HK_RP_OBJ_VAR "g_mlrToWorld"
// an instance's record in the structured buffer the instanced shaders read: 288 bytes, the matrix into clip
// space first, last frame's last
#define HK_RP_INST_BYTES 288
#define HK_RP_INST_PREV 224 // where last frame's matrix lies in it
// the constant that tells a vertex shader its first instance's record
#define HK_RP_INST_BASE_VAR "g_mlrInstBase"
// the clutter's view: a structured buffer of one record - the matrix into clip space, last frame's
#define HK_RP_CLUTTER_VIEW_BYTES 128
// labels inside the main camera's pass under which things are made once a frame, not once an eye
// the label of the one draw of mw4hook's own terrain: with it the world is complete (before: the game's
// tiles, bare - "terrain: N tiles drawn by our pass")
#define HK_LABEL_WORLD L"terrain: one RTIN draw"
#define HK_RP_ONCE_LABELS L"RTIN tree of sun shadow", L"sun shadows:", L"terrain VT:"
// --- mw4hook.dll: its log (in the game's folder) ---
// When a mission loads, a line names its files: "...: resource\missions\<archive>.mw4|missions\<name>\<name>.lights"
#define HK_LOG_FILE L"mw4hook.log"
#define HK_LOG_MISSION "|missions\\"
#define HK_LOG_TAIL (256 * 1024) // so much of its end is read for the mission that was loaded last
// --- MW4Mercs.exe ---
static const uintptr_t GM_CAMERA_DRAW = 0x4b6ec0; // CameraElement::Draw (mw4hook puts a jmp there)
static const uintptr_t GM_HWND = 0x1241050;       // HWND of the game's window
static const uintptr_t GM_DSOUND_CREATE = 0x12d2ed8; // the game's pointer to DirectSoundCreate
static const uintptr_t GM_DSOUND_ON = 0x123e8bc;     // 1: the game's sound is open
static const uintptr_t GM_DSOUND_CS = 0x1240a08;     // its CRITICAL_SECTION
static const uintptr_t GM_DSOUND_OBJ = 0x123e8b4;    // -> listener, primary buffer, a test's 3D buffer, IDirectSound
static const uintptr_t GM_DSOUND_CHANNELS = 0x123e7b0; // how many, then a pointer to each; it begins with its buffer
static const uintptr_t GM_DSOUND_INDEX = 0x123fc54;  // the device that is open: its place in ...
static const uintptr_t GM_DSOUND_LIST = 0x123e8d0;   // ... the list of devices, each begins with its GUID
static const uint32_t GM_DSOUND_LIST_SIZE = 0x270;   // (from one to the next)
// a scene element (the camera is one)
enum : uint32_t {
    EL_PARENT = 0x10, // the element above it
    GM_SHAPE_TO_WORLD =
        0x20,             // in the DrawShapeInformation handed to MLRClipper::DrawShape: -> 3x4 float, shape -> world
    EL_LOCAL = 0x20,      // 3x4 float: its own matrix (rows: axis x, y, z, translation)
    EL_LOCAL_COPY = 0x50, // the same again
    EL_WORLD = 0x80,      // 3x4 float: element -> world, made by the game from the parent's and EL_LOCAL
    CAM_PLANES = 0x1ac,   // 6 x (normal, d): far, near, right, left, bottom, top; inside is n.p <= d
    CAM_TANGENTS = 0x20c, // 4 float: the frustum's half-angle tangents
    CAM_VIEWPORT = 0x2c8, // 4 float: the normalised viewport
};
struct AbiBuild {
    uint32_t stamp; // the PE header's TimeDateStamp
    uint32_t image; // SizeOfImage
    const char *name;
};
static const AbiBuild HK_KNOWN = {0x6b06a117, 0x596000, "20261125_d0cbae4"};
static const AbiBuild GM_KNOWN = {0x4ddc5ee1, 0xf40000, "MekPak 3.1c"};

// the player's vehicle, found the way mw4hook finds it: node = [GM_PLAYER_KEY] ^ [[GM_PLAYER_REF]],
// holder = [node + PL_HOLDER] ^ GM_PLAYER_XOR, vehicle = [holder + PL_VEHICLE]
static const uintptr_t GM_PLAYER_KEY = 0x103b0b8, GM_PLAYER_REF = 0x103b0bc;
static const uint32_t GM_PLAYER_XOR = 0x85739531;
enum : uint32_t {
    PL_HOLDER = 0x18,
    PL_VEHICLE = 0x174,
    VEH_MODEL = 0x5c, // char *: the vehicle's model file, "mechs\<mech>\<mech>.data"
    // a mech's MechWarrior4::Torso: what turns against the legs, and the arms. Found from the mech through a slot.
    VEH_TORSO_SLOT = 0x440,  // -> a pointer to the Torso
    TORSO_VEHICLE = 0xc4,    // the mech it is of
    TORSO_ARM_LEFT = 0x18c,  // the arms' joints and the eye's (0: the mech has none): entities,
    TORSO_ARM_RIGHT = 0x190, // each with a scene element whose own matrix (EL_LOCAL) the game writes in every frame -
    TORSO_EYE = 0x194,       // an arm's: its turn to a glance's side and its pitch, about the joint's place
    ENT_ELEMENT = 0xd8,      // an entity's scene element
    EL_CHILDREN = 0x144,     // a scene element's first child: -> {the child, -> the next such pair}
    EL_SPHERE = 0xfc,        // the sphere about all an element holds: its middle in the world at +0, +0x10, +0x20,
    EL_SPHERE_R = 0x12c,     // and its radius (below 0: none)
    // a shape element's: EL_DRAW_NOT while the camera sits in its mech and looks ahead (the mech is not drawn),
    // EL_DRAW_YES from a glance to the side on (the game draws the mech). Written by the game when the view
    // changes, not in every frame.
    EL_DRAW = 0x150,
    EL_DRAW_NOT = 2,
    EL_DRAW_YES = 0x20,
};
static const uint32_t GM_SHAPE_VTABLE = 0x788ca8; // an element that holds one shape (a part of a mech) begins so
static const uint32_t GM_TORSO_VTABLE = 0x7a339c; // what a Torso begins with

// the mech the player sits in: its folder's name in small letters ("catapult"); false: not a mech,
// or not in a battle
bool gmPlayerMech(char *out, int n);
// the vehicle the player sits in (0: none). Not checked to be readable.
uintptr_t gmPlayerVehicle();
// mw4hook.dll's base - nullptr while it is not loaded, and for good when it is not the known build
uint8_t *hkBase();
// the game itself: a warning only (the camera hook checks its own place)
void gmCheck();

#endif // MW4VR_MW4HOOK_ABI_H
