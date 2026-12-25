// ---------------------------------------------------------------------------------------------
// mw4hook's own interface for a VR client (its SDK: mw4/hook_api.h), in place of the mod's way from outside.
//
// A build of mw4hook that exports MW4Hook_GetApi draws both eyes itself: at the beginning of a frame it asks
// for the eyes' views and the images to draw into, and tells when each is done. Then nothing of the mod's own
// way is needed - and nothing of it may run beside the interface (the SDK says so): no camera hook, no draws
// repeated, no matrices patched, no targets of our own. In this mode the mod installs no hook of Direct3D at
// all; what is left of it is OpenXR (vr.cpp) and this unit.
//
// What the mod's own way has and this one cannot: a size of its own for the game's cockpit, and reading the
// mech's arms from the view from outside (docs/mw4hook_api_1.0.8.md).

#include "mod.h"

bool g_apiMode, g_apiPaused, g_apiMenu, g_apiScreenUp;
bool g_flat;
// On the monitor the HUD is drawn into a picture of ours, as for the headset: the cockpit's monitors show their
// parts of it. Without eyes the renderer still lays its own picture of the HUD over the game's (found by trial:
// HUD_BEGIN lends that picture, empty; HUD_DONE ours, a copy of it): the monitors' parts are taken out of that
// one at HUD_DONE (vrFlatHud) - else every part showed a second time, flat over the dashboard.
static bool g_flatHud;             // this frame's HUD goes into our picture too (the renderer took the target)
static ID3D11Texture2D *g_flatOwn; // the renderer's own picture of the HUD, as HUD_BEGIN lent it (held for the frame)
static const MW4HookApi *g_api;
static bool g_apiRegistered;
static bool g_apiFog = true; // [vr] fog_cull
static bool g_apiFar;        // the host has SetFarDistance (the extended interface)
// A function the table got later: an older host's table ends before it, or has it null.
#define API_FN(fn) (g_api && g_api->size >= offsetof(MW4HookApi, fn) + sizeof g_api->fn && g_api->fn)
// Fields the extended interface appended to the frame's information: an older host's structure ends before them.
#define API_HAS(info, field) ((info)->size >= offsetof(MW4FrameInfo, field) + sizeof((info)->field))
// what WORLD_DONE told for the left eye in this frame
// A glance to the side (the game's keys) turns the camera in the cockpit. turn: the cockpit's turn against the
// camera about its upright axis (3x3) - its pose against the camera, less what it is looking straight ahead
// (found by trial: x mirrored, else none). The game pans into a glance over some frames: the turn is taken anew in
// every frame (held until it was some degrees off, the cockpit went round in jumps under a world that panned
// smoothly). rest: the pose without that turn (3x4) - what is left for the sway. Returns the turn, radians.
// In the headset the pilot looks to the side himself: a glance of the game's is taken out of the eyes (the world
// and the cockpit stay where they are, the arm alone turns out). Until v13.3 the world went round under a cockpit
// that got the turn through the sway, the wrong way round, and the turned arm pointed backwards.
static float g_apiYawUsed; // the glance taken out of the eyes in this frame (radians, the pose's sign)
float apiGlanceTaken() { return g_flat ? 0 : g_apiYawUsed; }
static float g_apiYawEl;   // the eye's own turn as read at the frame's beginning (the element's sign)
static float g_apiYawPose; // the glance the cockpit's pose told in the frame before
static int g_apiYawSign = 1; // the element's sign against the pose's (as found with MekPak 3.1c; checked at a glance)
static float apiGlance(const MW4FrameInfo *info, float *turn, float *rest) {
    const float *v = info->mainCamera.view;
    const float view[12] = {v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], -v[8], -v[9], -v[10], -v[11]};
    float rel[12];
    mcMul34(view, info->cockpitToWorld, rel);
    const float q[9] = {-rel[0], rel[1], rel[2], -rel[4], rel[5], rel[6], -rel[8], rel[9], rel[10]};
    const float yaw = atan2f(q[2], q[8]), cy = cosf(yaw), sy = sinf(yaw);
    const float about[9] = {cy, 0, sy, 0, 1, 0, -sy, 0, cy};
    memcpy(turn, about, sizeof about);
    for (int i = 0; i < 3; ++i) // turn^T rel
        for (int c = 0; c < 4; ++c)
            rest[i * 4 + c] = turn[i] * rel[c] + turn[3 + i] * rel[4 + c] + turn[6 + i] * rel[8 + c];
    return yaw;
}
static bool g_apiCkKnown, g_apiCkView; // the host tells whether the camera sits in the cockpit; it does
static LONGLONG g_apiT;                // when the part of the frame that is being timed began (perf.cpp)
// The game camera's projection as the frame began: what the HUD's picture spans. (At the frame's end the camera
// told is no longer the main one - a target's window was drawn since: the HUD came out a fifth of its size.)
static float g_apiP00, g_apiP11;
// the small cameras' windows of this frame (SMALL_CAMERA_BEGIN tells each)
static int g_apiCamN;
static float g_apiCam[4][4];
static int g_apiCamWasN; // the frame before's: where the HUD's picture comes before the windows are told
static float g_apiCamWas[4][4];
int g_apiHold = 1;         // [vr] load_hold
static int g_apiWater = 1; // [vr] water_both_eyes

// The HUD's picture has the size of the game's window - half an eye's picture and less. The renderer scales it
// into a target of ours when given one: the HUD is no sharper for that, but what the mod writes into the picture
// (the page of keys, notes) is, and the monitors and the glass sample a finer picture. As high as [vr]
// render_height says - an eye's picture on the mod's own way -, in the window's shape. (It was the next whole multiple of the window's size
// once, 3900 x 3900 for an eye of 3200: half as many pixels again to fill and to copy, 0.3 to 0.7 ms of the
// graphics card's time a frame.)
static ID3D11Texture2D *g_apiHudTarget;
static UINT g_apiDeskW, g_apiDeskH; // the game's picture as it goes to the window (told at a frame's end)
static ID3D11Texture2D *apiHudTarget(const MW4FrameInfo *info, UINT eyeH) {
    if (!g_apiDeskW || !g_apiDeskH || !info->device) return nullptr;
    const UINT h = eyeH < g_apiDeskH ? g_apiDeskH : eyeH > 4 * g_apiDeskH ? 4 * g_apiDeskH : eyeH;
    const UINT w = (UINT)((unsigned long long)g_apiDeskW * h / g_apiDeskH + 1) & ~1u;
    D3D11_TEXTURE2D_DESC have = {};
    if (g_apiHudTarget) g_apiHudTarget->GetDesc(&have);
    if (!g_apiHudTarget || have.Width != w || have.Height != h) {
        if (g_apiHudTarget) g_apiHudTarget->Release();
        g_apiHudTarget = nullptr;
        D3D11_TEXTURE2D_DESC d = {};
        d.Width = w, d.Height = h, d.MipLevels = 1, d.ArraySize = 1, d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1, d.Usage = D3D11_USAGE_DEFAULT;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(info->device->CreateTexture2D(&d, nullptr, &g_apiHudTarget))) g_apiHudTarget = nullptr;
        logf("api: a target for the HUD, %u x %u (the window's picture is %u x %u)%s", w, h, g_apiDeskW, g_apiDeskH,
             g_apiHudTarget ? "" : " - NOT made");
    }
    return g_apiHudTarget;
}

static void apiFrameBegin(const MW4FrameInfo *info) {
    static bool told;
    if (!told) {
        told = true;
        logf("api: the first frame - device %p, screen %d, map '%s'", info->device, (int)info->screen,
             info->map ? info->map : "");
    }
    // In the headset the game goes on drawing while another window is in front (a click beside the game's, a
    // program that comes up): without that the picture in the headset stood still until the game's window was
    // clicked. Asked once, where the renderer's interface can (the build of 2026-12-18 on); it holds from then
    // on. [vr] background=0: not asked; 2: on the monitor too.
    static int background = -1;
    if (background < 0) {
        background = (int)GetPrivateProfileIntW(L"vr", L"background", 1, (g_dir + L"mw4vr.ini").c_str());
        const bool want = background == 2 || (background == 1 && !g_flat);
        if (want && API_FN(SetBackgroundMode)) {
            const bool ok = g_api->SetBackgroundMode(1) != 0;
            logf("api: the game goes on drawing while its window is not in front - %s",
                 ok ? "the renderer took that" : "THE RENDERER DID NOT TAKE THAT");
        } else if (want) {
            logf("api: the renderer cannot go on drawing while the game's window is not in front (an older build)");
        }
    }
    g_apiP00 = g_apiP11 = 0;
    g_apiCamN = 0;
    // The HUD's picture spans the game camera's view at its widest, as on the mod's own way (vr.cpp, baseP00): a
    // camera zoomed in tells a narrower one, and the HUD is not drawn smaller for that. Forgotten between battles.
    static float base00, base11;
    if (info->cameraValid) {
        const float p00 = info->mainCamera.projection[0], p11 = info->mainCamera.projection[5];
        if (p00 > 0 && p11 > 0 && (base00 <= 0 || p00 < base00 * 0.995f)) base00 = p00, base11 = p11;
        g_apiP00 = base00 > 0 ? base00 : p00, g_apiP11 = base00 > 0 ? base11 : p11;
        static float told;
        if (fabsf(p00 - told) > 0.01f * fabsf(told)) {
            told = p00;
            logf("api: frame %u: the game camera's projection is %.3f x %.3f (%.1f x %.1f degrees)%s", g_frame, p00, p11,
                 p00 > 0 ? 114.59f * atanf(1 / p00) : 0.0f, p11 > 0 ? 114.59f * atanf(1 / p11) : 0.0f,
                 base00 > 0 && p00 > base00 * 1.05f ? " - zoomed in: the HUD keeps the wide view's span" : "");
        }
    } else {
        base00 = base11 = 0;
    }
    // (the game's own mech is kept out of a glance's picture before the scene is walked - arms.cpp: done at the
    // cockpit's draw, the game's arm stood in the glance's first picture, a jerk of the arm)
    armsFrameBegin();
    if (g_flat) { // on the monitor: no eyes are told - the renderer draws its one picture as ever
        vrApiInit(info->device, info->context);
        g_apiCkKnown = g_apiCkView = false;
        if (mw5Active() && g_api->SetCockpitVisible) g_api->SetCockpitVisible(0);
        // (a battle's HUD and its paused menu: a film stays the game's)
        g_flatHud = false;
        if ((info->screen == MW4_BATTLE || info->screen == MW4_PAUSED) && g_api->SetHudTarget) {
            ID3D11Texture2D *target = apiHudTarget(info, 0);
            g_flatHud = target && g_api->SetHudTarget(target);
            static int told = -1;
            if (target && told != (int)g_flatHud) {
                told = g_flatHud;
                logf("api: frame %u: on the monitor - a picture of ours for the HUD: %s", g_frame,
                     g_flatHud ? "taken" : "NOT TAKEN, the game draws its HUD itself");
            }
        }
        return;
    }
    if (!vrApiInit(info->device, info->context)) return;
    // The game's glance, as it is now: the eye's own turn, exact and of this frame (the cockpit's pose tells it a
    // frame late, and with the sway's turn in it - the world would sway). Before it is known which side its sign
    // is: the pose's of the frame before.
    const bool seat = g_apiCkKnown && g_apiCkView; // (as the frame before told)
    float el = 0;
    // (the glance alone: with the steps the eye turns a degree to and fro, and that stays the camera's - taken out
    // too, the cross-hair and the pilot's head swayed against the world. core.h, mcGlanceStep, tells them apart.)
    static McGlance glance;
    static LONGLONG glanceAt;
    const LONGLONG tNow = perfNow();
    const float dt = glanceAt ? fminf(fmaxf((float)((double)(tNow - glanceAt) / (double)perfFreq()), 0.002f), 0.1f) : 0.01f;
    glanceAt = tNow;
    if (seat && armsEyeYaw(&el)) {
        g_apiYawEl = mcGlanceStep(glance, el, dt);
    } else {
        g_apiYawEl = 0;
        glance = McGlance{}; // (seen from outside, no mech: begun anew in the seat)
    }
    g_apiYawUsed = !seat ? 0 : g_apiYawSign ? (float)g_apiYawSign * g_apiYawEl : fabsf(g_apiYawPose) > 0.05f ? g_apiYawPose : 0;
    // (the interface's axes: x right, y up, -z ahead - the pose's turn with z the other way round)
    const float gc = cosf(g_apiYawUsed), gs = sinf(g_apiYawUsed);
    const float G[9] = {gc, 0, -gs, 0, 1, 0, gs, 0, gc};
    float base[16];
    if (info->cameraValid) { // the camera without the glance: G^T view
        memcpy(base, info->mainCamera.view, sizeof base);
        for (int c = 0; c < 4; ++c)
            for (int i = 0; i < 3; ++i)
                base[i * 4 + c] = G[i] * info->mainCamera.view[c] + G[3 + i] * info->mainCamera.view[4 + c] +
                                  G[6 + i] * info->mainCamera.view[8 + c];
    }
    vrApiCamera(info->cameraValid ? base : nullptr); // (for [vr] world_turn)
    MW4Eye eyes[4] = {};
    if (vrApiBegin(eyes, info->cameraValid != 0) != 2) return;
    for (int e = 0; e < 2 && g_apiYawUsed != 0; ++e) { // the eye against the camera as it is, glance and all: G eye
        float m[12];
        memcpy(m, eyes[e].fromCamera, sizeof m);
        for (int i = 0; i < 3; ++i)
            for (int c = 0; c < 4; ++c)
                eyes[e].fromCamera[i * 4 + c] = G[i * 3] * m[c] + G[i * 3 + 1] * m[4 + c] + G[i * 3 + 2] * m[8 + c];
    }
    static unsigned refused;
    // ([vr] inset: each eye's middle once more, finer. Not taken: the two whole views alone)
    bool taken = false;
    if (insetViews(eyes) == 4) {
        static unsigned refusedFour;
        taken = g_api->SetEyes(eyes, 4) != 0;
        if (!taken && refusedFour++ < 4) logf("api: frame %u: the renderer did not take four views", g_frame);
    }
    if (!taken && !g_api->SetEyes(eyes, 2) && refused++ < 8) logf("api: frame %u: the renderer did not take the eyes", g_frame);
    // Nothing is drawn beyond the fog: the far plane where the map's fog is whole, as the mod's own way has it
    // (core.h, mcFogCut) - the host takes a distance of the client's. An older host cuts only where it calls it safe.
    if (g_apiFar) {
        const float cut = g_apiFog ? mcFogCut(info->fogStart, info->fogEnd, info->farDistance) : 0;
        static float told = -1;
        const int ok = g_api->SetFarDistance(cut);
        if (cut != told) {
            told = cut;
            logf("api: frame %u: fog %.0f..%.0f m, the game's far plane %.0f m - %s%s", g_frame, info->fogStart,
                 info->fogEnd, info->farDistance, cut > 0 ? "drawn as far as the fog is whole" : "no cut",
                 ok ? "" : " (NOT TAKEN)");
        }
    } else if (g_apiFog && info->fogCullSafe && g_api->SetFogCull) {
        g_api->SetFogCull(1);
    }
    g_apiCkKnown = g_apiCkView = false;
    if (g_api->SetHudTarget) {
        static unsigned refusedHud;
        ID3D11Texture2D *target = apiHudTarget(info, g_vr.h);
        if (target && !g_api->SetHudTarget(target) && refusedHud++ < 4)
            logf("api: frame %u: the renderer did not take the HUD's target", g_frame);
    }
    // The water's mirrored picture for both eyes ([vr] water_both_eyes; the host's settings are reset each frame).
    if (g_api->SetWaterReflection) {
        static int told = -1;
        const int ok = g_api->SetWaterReflection(g_apiWater) != 0;
        if (ok != told)
            logf("api: frame %u: the water's reflection %s - %s", g_frame, g_apiWater ? "wanted" : "not wanted",
                 ok ? "taken" : "NOT TAKEN");
        told = ok;
    }
    // a cockpit of our own is drawn (mw5.cpp, in WORLD_DONE): the game's is not
    if (mw5Active() && g_api->SetCockpitVisible) g_api->SetCockpitVisible(0);
}

// The HUD's picture is lent for HUD_DONE alone: a copy of our own is kept for the frame's end.
static ID3D11Texture2D *g_apiHud;
static ID3D11RenderTargetView *g_apiHudRtv; // (the chosen part's frame is drawn into the copy)
static ID3D11ShaderResourceView *g_apiHudSrv; // (on the monitor: laid into the game's picture)
static bool g_apiHudNow;                    // this frame has one
static void apiHudKeep(const MW4FrameInfo *info) {
    if (!info->colour || !info->device || !info->context) return;
    D3D11_TEXTURE2D_DESC d, have = {};
    info->colour->GetDesc(&d);
    if (g_apiHud) g_apiHud->GetDesc(&have);
    if (!g_apiHud || have.Width != d.Width || have.Height != d.Height || have.Format != d.Format) {
        if (g_apiHudRtv) g_apiHudRtv->Release();
        g_apiHudRtv = nullptr;
        if (g_apiHudSrv) g_apiHudSrv->Release();
        g_apiHudSrv = nullptr;
        if (g_apiHud) g_apiHud->Release();
        g_apiHud = nullptr;
        D3D11_TEXTURE2D_DESC n = d;
        n.MipLevels = 1, n.ArraySize = 1, n.Usage = D3D11_USAGE_DEFAULT;
        n.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, n.CPUAccessFlags = 0, n.MiscFlags = 0;
        if (FAILED(info->device->CreateTexture2D(&n, nullptr, &g_apiHud)) || !g_apiHud) return;
        if (FAILED(info->device->CreateRenderTargetView(g_apiHud, nullptr, &g_apiHudRtv))) g_apiHudRtv = nullptr;
        if (g_flat && FAILED(info->device->CreateShaderResourceView(g_apiHud, nullptr, &g_apiHudSrv)))
            g_apiHudSrv = nullptr;
        logf("api: the HUD's picture is %u x %u, format %d (separate: %d)", d.Width, d.Height, (int)d.Format,
             info->hudSeparate);
    }
    info->context->CopySubresourceRegion(g_apiHud, 0, 0, 0, 0, info->colour, info->arraySlice, nullptr);
    g_apiHudNow = true;
    g_hudW = d.Width, g_hudH = d.Height;
    { // the small cameras' windows, for what goes by them as on the mod's own way (the monitors' picture, mw5.cpp)
        const int n = g_apiCamN ? g_apiCamN : g_apiCamWasN;
        const float(*cam)[4] = g_apiCamN ? g_apiCam : g_apiCamWas;
        for (int i = 0; i < n; ++i)
            hudCamRect((int)(cam[i][0] * d.Width), (int)(cam[i][1] * d.Height),
                       (int)((cam[i][2] - cam[i][0]) * d.Width), (int)((cam[i][3] - cam[i][1]) * d.Height));
    }
    if (g_apiHudRtv && info->screen == MW4_BATTLE) mw5HighlightDraw(info->context, g_apiHudRtv);
    if (info->screen != MW4_PAUSED) mw5HudCopy(info->context, g_apiHud); // (the monitors keep the battle's HUD)
}

// A mission's first pictures are held back until all of it is there, and then come up (core.h, mcHoldStep) - with
// the flight around the mech a mission may begin with as without it: that film is drawn in the same world, and it
// was shown while the world was still being made. All of it:
//   - the renderer's terrain and what it plants there: the interface tells (worldComplete);
//   - what else the renderer adds to the map - models of its own in place of the game's, water, what stands
//     about: the interface does not tell. The mod's hooks on the device do (hooks.cpp): nothing made for a while;
//   - the cockpit of ours for this mech: read from its file in one of the first frames. Which mech that is the
//     game tells at the frame's end (g_apiMechFrame) - until then the cockpit loaded is the mission's before, and
//     that one being there says nothing. (A mission that begins outside the mech and never asked: as it was.)
// Not for ever: see mcHoldMax. [vr] load_hold=0: nothing is held back. How dark this frame's picture is, 0..1.
static unsigned g_apiMechFrame; // the frame the game told the mech's name in
static bool g_apiMechTold;
// The player's own mech is left out of this frame's main views (at a frame's beginning only: the renderer takes
// it there and for that frame). false: the host has no such function or did not take it - the mod's own way
// then (arms.cpp).
bool apiHideMechKnown() { return API_FN(SetPlayerMechVisible); }
bool apiHideMech() {
    if (!API_FN(SetPlayerMechVisible)) return false;
    const bool ok = g_api->SetPlayerMechVisible(0) != 0;
    static int told[2];
    if (told[ok] < 2) {
        ++told[ok];
        logf("api: frame %u: the renderer %s the player's own mech out of the picture", g_frame,
             ok ? "leaves" : "DID NOT TAKE that it leave");
    }
    return ok;
}
// The game's own time runs at this many times its speed (0..4) until told anew. false: the host has no such
// function, or did not take it.
bool apiGameTimeKnown() { return API_FN(SetGameTimeScale); }
bool apiFourViews() { return API_FN(SetPlayerMechVisible); } // (came with the same build, without a sign of its own)
bool apiInputKnown() { return API_FN(SetInputState); }
bool apiInput(const MW4InputState *state) { return API_FN(SetInputState) && g_api->SetInputState(state) != 0; }
bool apiGameTime(float scale) { return API_FN(SetGameTimeScale) && g_api->SetGameTimeScale(scale) != 0; }

static float apiHoldStep(const MW4FrameInfo *info, bool stereo) {
    static McHold hold;
    static unsigned f0;
    static bool seated;
    static ULONGLONG t0, tWorld, tCockpit, tShown;
    static LONG bufs0, texs0, bufsShown, texsShown;
    static bool everWorld, everCockpit;
    if (!g_apiHold) return 0;
    const bool world = (stereo || g_flat) &&
                       (info->screen == MW4_BATTLE || info->screen == MW4_PAUSED || info->screen == MW4_CUTSCENE);
    const ULONGLONG now = GetTickCount64();
    const LONG bufs = g_loadBufs, texs = g_loadTexs;
    const bool quiet = mcLoadQuiet((unsigned)now, (unsigned)g_loadTick, bufs != 0 || texs != 0);
    // What the renderer has yet to make, where its interface tells (the build of 2026-12-18 on; as the last
    // view's end had it): textures in the making, models and plants being loaded.
    const bool told = API_HAS(info, clutterSettled);
    const bool settled = !told || (info->pendingTextureJobs == 0 && info->modelsSettled && info->clutterSettled);
    static ULONGLONG tSettled;
    static bool everSettled;
    const int was = hold.state;
    if (world && was == MC_HOLD_IDLE) f0 = g_frame, seated = false;
    if (world && info->screen != MW4_CUTSCENE) seated = true;
    const bool mech = !seated || (g_apiMechTold && (int)(g_apiMechFrame - f0) >= 0);
    const bool cockpit = !g_mw5On || (mech && (!g_mw5Name[0] || g_mw5State != 0));
    if (world && was == MC_HOLD_IDLE) {
        t0 = now, tWorld = tCockpit = tSettled = 0, everWorld = everCockpit = everSettled = false;
        bufs0 = bufs, texs0 = texs;
        logf("hold: frame %u: a mission begins (screen %d, map '%s') - its picture is held back until all is loaded",
             g_frame, (int)info->screen, info->map ? info->map : "");
    }
    if (world && was <= MC_HOLD_DARK) {
        if (info->worldComplete && !everWorld) everWorld = true, tWorld = now;
        if (cockpit && !everCockpit) everCockpit = true, tCockpit = now;
        if (told && settled && info->worldComplete && !everSettled) everSettled = true, tSettled = now;
    }
    const float a = mcHoldStep(hold, world, info->worldComplete != 0 && cockpit && quiet && settled, (double)now,
                               mcHoldMax(quiet));
    if (was == MC_HOLD_DARK && hold.state != MC_HOLD_DARK) {
        const bool all = hold.ok >= MC_HOLD_SETTLE;
        logf("hold: frame %u: the picture was held back for %d frames, %.1f s - %s", g_frame, hold.n,
             (double)(now - t0) / 1000,
             hold.state == MC_HOLD_SHOWN ? "all was there from the first one, it is shown at once"
             : all                       ? "all is loaded, the picture comes up"
             : quiet                     ? "the world did not say it is complete, the picture comes up"
                                         : "the renderer is still loading after that long, the picture comes up");
        logf("hold:   the world said it is complete %s (after %.1f s), the cockpit of ours %s (after %.1f s); the "
             "renderer made %ld pieces of geometry and %ld pictures meanwhile, the last %.1f s ago",
             everWorld ? "yes" : "NOT", everWorld ? (double)(tWorld - t0) / 1000 : 0.0,
             !g_mw5On      ? "is off"
             : everCockpit ? "was read"
                           : "was NOT read",
             everCockpit ? (double)(tCockpit - t0) / 1000 : 0.0, bufs - bufs0, texs - texs0,
             bufs != 0 || texs != 0 ? (double)(uint32_t)((uint32_t)now - (uint32_t)g_loadTick) / 1000 : 0.0);
        if (told)
            logf("hold:   the renderer said its textures, models and plants are all there %s (after %.1f s); now: %u "
                 "textures in the making, models %s, plants %s, the water's maps %s",
                 everSettled ? "yes" : "NOT", everSettled ? (double)(tSettled - t0) / 1000 : 0.0,
                 info->pendingTextureJobs, info->modelsSettled ? "there" : "loading",
                 info->clutterSettled ? "there" : "loading", info->waterReady ? "there" : "not there");
        tShown = now, bufsShown = bufs, texsShown = texs;
    }
    // (did the picture come up too early? What the renderer still made in the ten seconds after)
    if (tShown && (now - tShown >= 10000 || !world)) {
        logf("hold: in the %.0f s after the picture came up the renderer made %ld pieces of geometry and %ld pictures",
             (double)(now - tShown) / 1000, bufs - bufsShown, texs - texsShown);
        tShown = 0;
    }
    return a;
}

// ... once a frame, wherever it is asked first: on the monitor the HUD's picture is where the sheet goes, and that
// is done before the frame's end.
static float apiHoldNow(const MW4FrameInfo *info) {
    static unsigned frame = ~0u;
    static float a;
    if (frame != g_frame) frame = g_frame, a = apiHoldStep(info, info->stereo != 0);
    return a;
}
// On the monitor the game's one picture is the window's: nothing of ours stands between it and the screen. The
// picture held back is a black sheet in the HUD's picture, which the renderer lays over the world itself - as the
// game does with its own fades -, and no HUD meanwhile (HUD_DONE). A frame without a HUD's picture of the
// renderer's own (ours not taken, a film without a HUD): the window's finished picture is darkened instead.
static unsigned g_flatSheetFrame = ~0u; // the frame whose HUD's picture is the sheet
static bool apiFlatSheet(const MW4FrameInfo *info) {
    const float a = g_flat ? apiHoldNow(info) : 0;
    if (!(a > 0) || !g_flatOwn || !crossSheet(info->context, g_flatOwn, a)) return false;
    g_flatSheetFrame = g_frame;
    return true;
}
static void apiFlatDark(const MW4FrameInfo *info) {
    const float a = g_flat ? apiHoldNow(info) : 0;
    static int told = -1;
    const int how = !(a > 0) ? told : g_flatSheetFrame == g_frame ? 0 : 1;
    if (a > 0 && g_flatSheetFrame != g_frame) {
        const bool ok = info->colourRtv && g_apiDeskW && g_apiDeskH &&
                        crossDark(info->context, info->colourRtv, g_apiDeskW, g_apiDeskH, a);
        if (!ok && told != 2) logf("hold: frame %u: on the monitor - the picture could NOT be darkened", g_frame);
        if (!ok) told = 2;
    }
    if (how != told && told != 2) {
        told = how;
        logf("hold: frame %u: on the monitor - the picture is held back by %s", g_frame,
             how == 0 ? "a black sheet in the HUD's picture" : "darkening the window's finished picture");
    }
}

// a frame is over: its pictures go to the headset, then the test run's record (e2e.cpp, perf.cpp) and a line for
// the log now and then
static void apiFrameEnd(const MW4FrameInfo *info) {
    const bool stereo = info->stereo != 0;
    if (info->colour) { // (the picture for the window: its size is the HUD's own)
        D3D11_TEXTURE2D_DESC dd;
        info->colour->GetDesc(&dd);
        g_apiDeskW = dd.Width, g_apiDeskH = dd.Height;
    }
    const bool battle = (stereo || g_flat) && (info->screen == MW4_BATTLE || info->screen == MW4_PAUSED);
    // A screen opened from the paused battle's menu (the options) comes as the HUD's picture too, in a shape of its
    // own; the test's record tells it from the menu by that.
    // (On the monitor, [vr] enabled=2, a battle's picture is one picture: it is told the same way there.)
    static UINT battleW, battleH;
    const bool whole = stereo || g_flat;
    if (whole && info->screen == MW4_BATTLE && g_apiHudNow) battleW = g_hudW, battleH = g_hudH;
    const bool paused = whole && info->screen == MW4_PAUSED;
    const bool screenUp = paused && g_apiHudNow && battleW && (g_hudW != battleW || g_hudH != battleH);
    g_apiPaused = paused && !screenUp, g_apiScreenUp = screenUp;
    // (what the test's clock goes by.) Seen from outside: the host tells that no cockpit shape of the player's was
    // in the view.
    {
        const bool outside = battle && g_apiCkKnown && !g_apiCkView;
        static int told;
        if (battle && outside != g_mechSeat.outside && told++ < 100)
            logf(outside ? "api: frame %u - no cockpit in the view: seen from outside, ours is not drawn"
                         : "api: frame %u - the cockpit is in the view again: back in the mech",
                 g_frame);
        g_mechSeated = battle, g_mechSeat.outside = outside;
    }
    if (API_HAS(info, mission)) { // the mission (several share a map), told once
        static char told[64];
        const char *m = info->mission ? info->mission : "";
        if (m[0] && strncmp(told, m, sizeof told - 1) != 0) {
            strncpy_s(told, m, _TRUNCATE);
            logf("api: the mission is '%s' (map '%s')", m, info->map ? info->map : "");
        }
    }
    mechSwayStep();
    armsOnPresent(); // (the mech's own arms: their file is read; they are drawn with our cockpit)
    {                // a battle begins: which mech - its profile, its cockpit (asked until the game tells the name)
        static bool was, known;
        if (battle && !was) known = false;
        if (battle && !known && (known = mechByName()) != false) g_apiMechFrame = g_frame, g_apiMechTold = true;
        was = battle;
    }
    mw5OnPresent();
    if (battle) helpClocks();
    { // Ctrl+F1: the page of keys. While it is up the game's time nearly stands still (help.cpp) and what is
        // typed does not reach the game; the picture goes on.
        const bool was = g_helpOn;
        helpKey(battle);
        helpSlow(g_helpOn && g_helpPause);
        if (g_helpOn) helpForgetKeys(false);
        if (was && !g_helpOn) {
            for (int i = 0; i < 100 && (GetAsyncKeyState(VK_ESCAPE) & 0x8000); ++i)
                Sleep(10); // Esc let go: its release is not the game's either
            helpForgetKeys();
        }
    }
    // (the cursor is kept in the game's window while a battle runs; not in a menu, the pause menu's among them)
    g_srcCamActive = battle, g_menuMode = !battle || info->screen == MW4_PAUSED;
    mouseCapture();
    e2eKeysStep();
    if (stereo) { // ([vr] inset: the headset's images come of the four views here, before anything looks at them)
        PerfScope perf(PF_OURS);
        gpuMark(info->context, "renderer: HUD");
        insetCompose(info->context, vrApiEyeTex(0), vrApiEyeTex(1));
        gpuMark(info->context, "put together");
    }
    {
        ID3D11Texture2D *l = vrApiEyeTex(0), *r = vrApiEyeTex(1);
        if (screenUp)
            e2eFrame(info->context, g_apiHud, nullptr);
        else if (stereo && l && r)
            e2eFrame(info->context, l, r);
        else if (info->colour)
            e2eFrame(info->context, info->colour, nullptr);
    }
    shotKeys();
    recKeys(); // Ctrl+F5: a video of both eyes (rec.cpp)
    {
        PerfScope perf(PF_OURS);
        ApiEnd end = {};
        end.stereo = stereo;
        end.hold = apiHoldNow(info);
        end.dark = stereo && end.hold >= 1;
        apiFlatDark(info);
        end.flat = stereo ? nullptr : info->colour;
        ID3D11Texture2D *relief[2] = {}; // ([vr] menu_3d: the menu's picture as a relief, one for each eye)
        // (taken from the menu's own draws where the hooks for them are placed - the mech with depth, each stage in
        // its own -; else from the finished picture)
        if (end.flat && info->screen == MW4_MENU && labStaged(info->context, relief))
            end.flat = relief[0], end.flatR = relief[1];
        else if (end.flat && info->screen == MW4_MENU && labApi(info->context, info->colour, relief))
            end.flat = relief[0], end.flatR = relief[1];
        end.hud = stereo && g_apiHudNow ? g_apiHud : nullptr;
        end.p00 = g_apiP00, end.p11 = g_apiP11;
        end.paused = info->screen == MW4_PAUSED;
        end.nCam = g_apiCamN;
        memcpy(end.cam, g_apiCam, sizeof end.cam);
        vrApiEnd(info->context, end);
        gpuMark(info->context, "handed over");
        gpuFrame(info->context);
    }
    g_apiCamWasN = g_apiCamN;
    memcpy(g_apiCamWas, g_apiCam, sizeof g_apiCamWas);
    g_apiHudNow = false;
    perfFrame(e2eTime());
    costFrame(info->screen == MW4_BATTLE || info->screen == MW4_PAUSED, info->screen == MW4_PAUSED);
    qualityKey(info->screen == MW4_BATTLE);
    if (g_labOn && g_imm) { // (the runtime writes a context's slots anew: the hooks for the menus in depth, kept up)
        hookContext(g_imm, false, true);
        hotpatchScan(g_imm);
    }
    ++g_frame;
    static LONGLONG t0;
    static unsigned n, both;
    static int screenWas = -1;
    ++n, both += stereo ? 1 : 0;
    const LONGLONG now = perfNow();
    if (!t0) t0 = now;
    const double s = (double)(now - t0) / (double)perfFreq();
    if (s >= 5 || (int)info->screen != screenWas) {
        if (n > 1)
            logf("api: %.1f pictures a second (%u frames, %u with both eyes), screen %d, map '%s', night %d, world "
                 "complete %d, fog %.0f..%.0f m (cut %s), far %.0f m",
                 n / (s > 0 ? s : 1), n, both, (int)info->screen, info->map ? info->map : "", info->night,
                 info->worldComplete, info->fogStart, info->fogEnd, info->fogCullSafe ? "safe" : "not safe",
                 info->farDistance);
        t0 = now, n = both = 0, screenWas = (int)info->screen;
    }
}

// The HUD's parts as the renderer names them (the build of 2026-12-18 on), into the log whenever their number
// changes, a few times: what the mod could take from there in place of its own search for them.
static void apiHudPartsTell(const MW4FrameInfo *info) {
    static uint32_t was = ~0u;
    static int told;
    if (!API_HAS(info, hudPartCount) || told >= 6 || info->hudPartCount == was) return;
    was = info->hudPartCount, ++told;
    logf("api: frame %u: the renderer names %u parts of the HUD%s", g_frame, was, info->hudParts ? ":" : "");
    for (uint32_t i = 0; info->hudParts && i < was && i < 32; ++i) {
        const MW4HudPart &h = info->hudParts[i];
        logf("api:   %-20s %.3f, %.3f - %.3f, %.3f", h.name ? h.name : "(no name)", h.rect[0], h.rect[1], h.rect[2],
             h.rect[3]);
    }
}

static void __cdecl apiPhase(MW4Phase phase, int eye, const MW4FrameInfo *info, void *) {
    if (!info) return;
    g_apiMenu = info->screen == MW4_MENU && !info->stereo;
    RpOwn own; // (what the mod draws itself in here is no draw of a menu's: the hooks for the menus in depth pass it on)
    if (g_dbg && g_frame % 600 == 450) { // [debug] level=1: now and then a frame's phases in their order
        static LONGLONG t0;
        const LONGLONG now = perfNow();
        if (phase == MW4_FRAME_BEGIN) t0 = now;
        logf("api: frame %u: phase %d, eye %d, %.2f ms after the frame began (thread %lu)", g_frame, (int)phase, eye,
             (double)(now - t0) * 1000 / (double)perfFreq(), GetCurrentThreadId());
    }
    // (The runtime writes a context's slots anew about the frame's end, after the frame was handed over: the hooks
    // for the menus in depth are put back as the next frame begins, before its first draw.)
    if (phase == MW4_FRAME_BEGIN && g_labOn && g_imm) {
        hookContext(g_imm, false, true);
        hotpatchScan(g_imm);
    }
    if (phase == MW4_FRAME_BEGIN) {
        gpuMark(info->context, "between the frames");
        {
            PerfScope perf(PF_OURS);
            apiFrameBegin(info);
        }
        g_apiT = perfNow();
        g_perfEye = 0;
    } else if (phase == MW4_WORLD_DONE && g_flat) {
        // On the monitor: the world's one picture is whole - our cockpit into it, where the game has its own (not
        // seen from outside, not in a small camera's window).
        const bool known = API_HAS(info, cockpitPoseValid);
        if (known) g_apiCkKnown = true, g_apiCkView = info->cockpitView != 0;
        static unsigned told, drawnFrame = ~0u;
        if (told < 12 && info->screen >= MW4_BATTLE) {
            ++told;
            logf("api: frame %u: on the monitor - the world is done: eye %d, stereo %d, screen %d, small camera %d, "
                 "picture %u x %u, colour view %s, depth view %s, camera %s, cockpit in the view: %s",
                 g_frame, eye, info->stereo, (int)info->screen, info->smallCamera, info->width, info->height,
                 info->colourRtv ? "yes" : "NO", info->depthDsv ? "yes" : "NO", info->cameraValid ? "valid" : "NOT VALID",
                 !known ? "not told" : info->cockpitView ? "yes" : "no");
        }
        // A glance to the side (the game's keys) turns the camera in the cockpit: ours turns as the game's does
        // (apiGlance).
        // The cockpit sways with the mech's steps as in the headset (sway.cpp): its pose against the camera, the
        // glance taken out of it, is told every frame. (Not told at first: our cockpit stood still while the
        // game's own swayed.)
        static float turn[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        if (known && info->cockpitPoseValid && info->cameraValid) {
            float rest[12];
            apiGlance(info, turn, rest);
            if (!info->smallCamera) swayPoseTold(rest);
        }
        if (!info->smallCamera && drawnFrame != info->frame && (!known || info->cockpitView)) {
            drawnFrame = info->frame;
            mw5DrawFlat(info->context, info, turn);
        }
    } else if (phase == MW4_WORLD_DONE) {
        const bool known = API_HAS(info, cockpitPoseValid);
        if (eye == 0 && known) {
            g_apiCkKnown = true, g_apiCkView = info->cockpitView != 0;
            static int told;
            if (API_HAS(info, ambientColour) && info->environmentValid && told++ < 3)
                logf("api: frame %u: sun %s towards %.2f %.2f %.2f, colour %.2f %.2f %.2f; ambient %.2f %.2f %.2f; "
                     "cockpit pose %s",
                     g_frame, info->sunValid ? "there" : "none", info->sunDirection[0], info->sunDirection[1],
                     info->sunDirection[2], info->sunColour[0], info->sunColour[1], info->sunColour[2],
                     info->ambientColour[0], info->ambientColour[1], info->ambientColour[2],
                     info->cockpitPoseValid ? "told" : "not told");
        }
        // the cockpit against the game's camera: what our cockpit and the arms sway by (sway.cpp). The camera's view
        // looks along -z; the mod's along +z.
        if (eye == 0 && known && info->cockpitPoseValid && info->cameraValid) {
            // (the glance taken out of the eyes at the frame's beginning is taken out here too: the cockpit against
            // the camera the eyes were told against)
            float turn[9], rest[12];
            const float poseYaw = apiGlance(info, turn, rest);
            const float cy = cosf(g_apiYawUsed), sy = sinf(g_apiYawUsed);
            const float used[9] = {cy, 0, sy, 0, 1, 0, -sy, 0, cy};
            const float *v = info->mainCamera.view;
            const float view[12] = {v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], -v[8], -v[9], -v[10], -v[11]};
            float rel[12], out[12];
            mcMul34(view, info->cockpitToWorld, rel);
            for (int i = 0; i < 3; ++i) // used^T rel
                for (int c = 0; c < 4; ++c)
                    out[i * 4 + c] = used[i] * rel[c] + used[3 + i] * rel[4 + c] + used[6 + i] * rel[8 + c];
            swayPoseTold(out);
            // which side the eye's own turn is to (arms.cpp tells it in the element's sign): found once, when both
            // tell a turn of some size
            g_apiYawPose = info->cockpitView ? poseYaw : 0;
            if (info->cockpitView && fabsf(poseYaw) > 0.3f && fabsf(g_apiYawEl) > 0.3f) {
                const int sgn = (poseYaw > 0) == (g_apiYawEl > 0) ? 1 : -1;
                if (sgn != g_apiYawSign)
                    logf("api: frame %u: a glance to the side - the eye's own turn (%.0f degrees) is the camera's "
                         "(%.0f degrees)%s; in the headset it is taken out of the eyes: the pilot looks there himself, "
                         "the arm alone turns out",
                         g_frame, g_apiYawEl * 57.2958f, poseYaw * 57.2958f, sgn > 0 ? "" : " the other way round");
                g_apiYawSign = sgn;
            }
        } else if (eye == 0) {
            g_apiYawPose = 0;
        }
        // the sun: towards it in the camera's space (the mod's: +z ahead), and how much of the light is its own
        if (eye == 0 && API_HAS(info, ambientColour) && info->environmentValid && info->cameraValid) {
            const float *v = info->mainCamera.view, *sd = info->sunDirection, *sc = info->sunColour;
            const float dir[3] = {v[0] * sd[0] + v[1] * sd[1] + v[2] * sd[2],
                                  v[4] * sd[0] + v[5] * sd[1] + v[6] * sd[2],
                                  -(v[8] * sd[0] + v[9] * sd[1] + v[10] * sd[2])};
            const float sun = (sc[0] + sc[1] + sc[2]) / 3,
                        sky = (info->ambientColour[0] + info->ambientColour[1] + info->ambientColour[2]) / 3;
            const float on = info->sunValid && sun > 0 ? sun / (sun + sky) : 0;
            mw5SunTold(dir, sc, on);
            static unsigned told;
            if (told < 4 && g_frame % 240 == 0) {
                ++told;
                logf("api: frame %u: the sun lies %.2f right %.2f up %.2f ahead of the camera, its share %.2f", g_frame,
                     dir[0], dir[1], dir[2], on);
            }
        }
        // Do both eyes of a frame look the same way? The view's forward axis in the world is the last row of
        // worldToClip. Told every five seconds: how far the eyes' axes were apart at most, and how far the left
        // eye's turned from one frame to the next at most - eyes drawn from two camera states differ by a frame's turn.
        if (g_e2eOn && (eye == 0 || eye == 1) && info->size >= offsetof(MW4FrameInfo, jitterPixels)) {
            static float f0[3], was[3], maxApart, maxTurn, maxCam;
            static float cam0[16];
            static unsigned n, lastFrame;
            static LONGLONG t0;
            const float *w = info->worldToClip + 12;
            const float len = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
            if (len > 1e-6f) {
                const float f[3] = {w[0] / len, w[1] / len, w[2] / len};
                auto apart = [](const float *x, const float *y) {
                    const float d = x[0] * y[0] + x[1] * y[1] + x[2] * y[2];
                    return 57.2958f * acosf(d > 1 ? 1 : d < -1 ? -1 : d);
                };
                if (eye == 0) {
                    if (n) maxTurn = fmaxf(maxTurn, apart(f, was));
                    memcpy(f0, f, sizeof f0), memcpy(was, f, sizeof was);
                    memcpy(cam0, info->mainCamera.view, sizeof cam0);
                    lastFrame = info->frame;
                } else {
                    maxApart = fmaxf(maxApart, apart(f, f0));
                    float d = 0;
                    for (int i = 0; i < 16; ++i) d = fmaxf(d, fabsf(cam0[i] - info->mainCamera.view[i]));
                    maxCam = fmaxf(maxCam, d);
                    if (lastFrame != info->frame) maxCam = 999;
                    ++n;
                    const LONGLONG now = perfNow();
                    if (!t0) t0 = now;
                    if ((double)(now - t0) / (double)perfFreq() >= 5) {
                        logf("api: eyes in step? %u frames: the eyes' axes at most %.3f degrees apart, the left eye "
                             "turned at most %.3f degrees a frame, the main camera differed by %.5f between the eyes",
                             n, maxApart, maxTurn, maxCam);
                        t0 = now, n = 0, maxApart = maxTurn = maxCam = 0;
                    }
                }
            }
        }
        // the world's picture is whole: mixed with its frames before (aa.cpp) - before our cockpit, which has no
        // way of its own in the renderer's motion. The game's own cockpit is told by its depth (as mask.cpp does).
        static const char *const worlds[4] = {"renderer: whole left", "renderer: whole right", "renderer: middle left",
                                              "renderer: middle right"};
        if (eye >= 0 && eye < 4) gpuMark(info->context, worlds[eye]);
        if (eye >= 0 && eye < 4) {
            const float nearD = info->viewNearDistance > 0 ? info->viewNearDistance : 0.1f;
            const bool own = (!known || info->cockpitView) && !mw5Active() && maskRange() > nearD;
            const float edge = nearD / maskRange();
            aaTemporal(info, eye, !own ? 0 : info->reversedDepth ? edge : 1 - edge);
            gpuMark(info->context, "world calmed");
        }
        // (ours only where the game has its own: not in the view from outside)
        if (eye >= 0 && eye < 4 && (!known || info->cockpitView)) {
            mw5DrawApi(info->context, eye, info);
            gpuMark(info->context, eye < 2 ? "cockpit, whole" : "cockpit, middle");
            aaSeat(info, eye);
            gpuMark(info->context, "cockpit calmed");
        }
        if (eye >= 0 && eye < 4) {
            if (vrApiTurns()) betweenMask(info->context, eye, info->depthSrv, info->reversedDepth != 0,
                        info->viewNearDistance > 0 ? info->viewNearDistance : 0.1f, !known || info->cockpitView != 0);
            vrApiBetween(info->context);
        }
        // [vr] world_turn: the eye's mask - what is the cockpit, how far the world is - from the depth as it is now
        if (g_maskOn && (eye == 0 || eye == 1) && info->depth && g_vr.eyeW) {
            static bool told;
            if (!told) {
                D3D11_TEXTURE2D_DESC zd;
                info->depth->GetDesc(&zd);
                logf("api: the depth for the cockpit's mask is %u x %u, format %d, %u samples, %s, near %.3f m%s",
                     zd.Width, zd.Height, (int)zd.Format, zd.SampleDesc.Count,
                     info->reversedDepth ? "nearer is larger" : "nearer is smaller", info->viewNearDistance,
                     info->depthSrv ? "" : " - no view of it told");
                told = true;
            }
            maskWriteApi(info->context, eye, info->depth, info->depthSrv, info->depthDsv, info->reversedDepth != 0,
                         info->viewNearDistance > 0 ? info->viewNearDistance : 0.1f, !known || info->cockpitView != 0,
                         g_vr.eyeW, g_vr.eyeH, info->motion,
                         info->size >= offsetof(MW4FrameInfo, jitterPixels) ? info->worldToClip : nullptr);
        }
    } else if (phase == MW4_EYE_DONE) {
        gpuMark(info->context, "renderer: after the world");
        insetDone(eye);
        vrApiBetween(info->context);
        g_perfEye = eye == 0 || eye == 2 ? 1 : eye == 1 && insetOn() ? 0 : -1;
        if (g_perfOn && eye >= 0 && eye < 4) { // (the left eye's time holds what is made once for both)
            const LONGLONG now = perfNow();
            g_perfAcc[eye & 1 ? PF_EYE1 : PF_EYE0] += now - g_apiT;
            g_apiT = now;
        }
    } else if (phase == MW4_SMALL_CAMERA_BEGIN) {
        const float *r = info->smallRect;
        if (g_apiCamN < 4 && r[2] > r[0] && r[3] > r[1]) memcpy(g_apiCam[g_apiCamN++], r, sizeof g_apiCam[0]);
    } else if (phase == MW4_HUD_BEGIN) {
        gpuMark(info->context, "renderer: before the HUD");
        if (g_flat) {
            if (g_flatOwn) g_flatOwn->Release();
            g_flatOwn = g_flatHud && info->colour != g_apiHudTarget ? info->colour : nullptr;
            if (g_flatOwn) g_flatOwn->AddRef();
        }
    } else if (phase == MW4_HUD_DONE) {
        apiHudPartsTell(info);
        if (API_HAS(info, hudPartCount) && info->hudParts) {
            mw5HostPartsBegin();
            for (uint32_t i = 0; i < info->hudPartCount && i < 64; ++i)
                mw5HostPart(info->hudParts[i].name, info->hudParts[i].rect);
        }
        // (on the monitor the picture is the HUD's alone only where our target was taken: else it is the game's
        // whole picture, and the monitors would show the world)
        if (!g_flat || g_flatHud) apiHudKeep(info);
        // The renderer lays the picture over the game's itself after this: what the cockpit's monitors show is
        // taken out of it here (the copy keeps it for them). Seen from outside, without monitors: all of it stays.
        const bool ours = g_flat && g_flatHud && g_apiHudNow && g_apiHudSrv && g_flatOwn && info->colour == g_apiHudTarget;
        // (a cockpit without monitors may still have parts on its glass)
        static GlassItem glass[MC_GLASSES];
        const bool seat = (mw5ScreensOn() || mw5GlassItems(glass) > 0) && (!g_apiCkKnown || g_apiCkView);
        // (the menu alone only where the HUD is on the monitors: else the game's picture is right as it is)
        if (apiFlatSheet(info)) {
            // (a mission's first pictures are held back: the sheet alone)
        } else if (ours && vrFlatMenu(info->context, seat ? g_flatOwn : nullptr, g_apiHud, info->screen == MW4_PAUSED)) {
            static bool told;
            if (!told) logf("api: frame %u: on the monitor - a paused battle's menu alone, without the HUD under it", g_frame);
            told = true;
        } else if (ours && seat && info->screen == MW4_BATTLE) {
            const bool ok = vrFlatHud(info->context, g_flatOwn, g_apiHud, g_apiHudSrv, g_apiCamN ? g_apiCam : g_apiCamWas,
                                      g_apiCamN ? g_apiCamN : g_apiCamWasN);
            static int told = -1;
            if (told != (int)ok) {
                told = ok;
                logf("api: frame %u: on the monitor - what the cockpit's monitors show %s the HUD's picture", g_frame,
                     ok ? "is taken out of" : "could NOT be taken out of");
            }
        } else if (g_flat && g_flatHud && info->colour != g_apiHudTarget) {
            static bool told;
            if (!told) logf("api: frame %u: on the monitor - the HUD's picture is not the target of ours", g_frame);
            told = true;
        }
        if (g_flatOwn) g_flatOwn->Release();
        g_flatOwn = nullptr;
    } else if (phase == MW4_BEFORE_PRESENT) {
        apiFrameEnd(info);
    }
}

bool apiProbe() {
    static int state = -1;
    if (state >= 0) return state == 1;
    state = 0;
    const std::wstring ini = g_dir + L"mw4vr.ini";
    HMODULE hk = GetModuleHandleW(L"mw4hook.dll");
    typedef const MW4HookApi *(__cdecl * GetApi)(uint32_t);
    GetApi get = hk ? (GetApi)GetProcAddress(hk, "MW4Hook_GetApi") : nullptr;
    if (!get) return false; // (an mw4hook without the interface: the mod's own way)
    if (!GetPrivateProfileIntW(L"vr", L"api", 1, ini.c_str())) {
        logf("api: mw4hook offers its interface, [vr] api=0 - the mod's own way is used");
        return false;
    }
    const MW4HookApi *a = get(MW4HOOK_API_VERSION);
    // (the table as the first interface 1 had it is enough; what was appended since is asked for by its size)
    if (!a || a->version != MW4HOOK_API_VERSION || a->size < offsetof(MW4HookApi, SetFarDistance) ||
        !a->SetPhaseCallback || !a->SetEyes) {
        logf("api: mw4hook's interface is not version %u as known here (table %p, version %u, %u bytes) - the mod's "
             "own way is used",
             MW4HOOK_API_VERSION, (const void *)a, a ? a->version : 0, a ? a->size : 0);
        return false;
    }
    g_api = a;
    g_apiMode = true;
    g_flat = GetPrivateProfileIntW(L"vr", L"enabled", 0, ini.c_str()) == 2;
    g_apiFar = a->size >= offsetof(MW4HookApi, SetFarDistance) + sizeof a->SetFarDistance && a->SetFarDistance;
    g_apiFog = GetPrivateProfileIntW(L"vr", L"fog_cull", 1, ini.c_str()) != 0;
    g_apiHold = GetPrivateProfileIntW(L"vr", L"load_hold", 1, ini.c_str()) != 0;
    g_apiWater = GetPrivateProfileIntW(L"vr", L"water_both_eyes", 1, ini.c_str()) != 0;
    state = 1;
    logf("api: mw4hook's interface, version %u, build '%s' - the renderer draws both eyes itself; %s",
         a->version, a->build ? a->build : "",
         g_labOn ? "of Direct3D only what the menus in depth need is hooked ([vr] menu_3d)" : "no hooks of Direct3D");
    logf("api: the host %s a far distance of the client's", g_apiFar ? "takes" : "does not take");
    logf("api: the host's table is %u bytes (known here: %u) - of what was appended on 2026-12-18 it has: the player's "
         "mech out of the picture %s, the game's time %s, keys and mouse of the client's %s, drawing without the "
         "focus %s",
         a->size, (unsigned)sizeof *a, API_FN(SetPlayerMechVisible) ? "yes" : "no",
         API_FN(SetGameTimeScale) ? "yes" : "no", API_FN(SetInputState) ? "yes" : "no",
         API_FN(SetBackgroundMode) ? "yes" : "no");
    return true;
}

void apiRegister() {
    if (!g_api || g_apiRegistered) return;
    g_apiRegistered = g_api->SetPhaseCallback(apiPhase, nullptr) != 0;
    logf("api: the callback for the frame's phases %s", g_apiRegistered ? "is registered" : "WAS NOT TAKEN");
}
