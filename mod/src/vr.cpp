// ---------------------------------------------------------------------------------------------
// OpenXR: the session, the swap chains and what goes to the headset at every Present - both eyes' pictures as a
// projection layer, the HUD's picture as flat layers fixed to the mech (panels, glass, the cross-hair far ahead),
// a menu as one flat screen. The settings of mw4vr.ini ([vr]) are read here, and the hot keys for the seat and
// the sizes are handled here.
//
// OpenXR is used without the loader: the active 32-bit runtime is read from the registry, loaded,
// and asked for xrGetInstanceProcAddr through the loader <-> runtime negotiation interface.

#include "mod.h"

// from openxr_platform.h (XR_KHR_D3D11_enable), declared here to avoid the platform header
typedef struct XrGraphicsBindingD3D11KHR {
    XrStructureType type;
    const void *next;
    ID3D11Device *device;
} XrGraphicsBindingD3D11KHR;

VrState g_vr;

enum : uint32_t { VR_LAYERS = 16 }; // XR_MIN_COMPOSITION_LAYERS_SUPPORTED

static bool vrCheck(XrResult r, const char *what) {
    if (XR_SUCCEEDED(r)) return true;
    logf("vr: %s failed (XrResult %d)", what, (int)r);
    return false;
}

// ---- [vr] world_turn: the device of the thread that hands the frames over ----
// (What it is for: "the world turned on between the game's frames" below.) The runtime waits in xrBeginFrame and
// xrEndFrame until the graphics card is done with what the session's device has asked of it. On the game's device
// that is the game's whole frame: a thread that ended a frame every display period came to 65 of 72 a second,
// unevenly. So the session gets a device of its own, with the highest priority on the graphics card, and the
// runtime's images belong to it. The game's thread fills textures of its own device in their place - TURN_SETS of
// them for every swap chain, taken in turn, shared with the thread's device - and the thread copies a filled set
// into the runtime's images when the graphics card is done with it (an event query of the game's device says so).
// (On mw4hook's interface the renderer draws an eye's picture straight into its texture, a whole frame long and
// not under the lock: a fourth set, so that one is always free - neither waiting nor the one shown.)
enum { TURN_SETS = 4 };
static int s_tsetN = 3; // the sets in use
struct TurnChain {
    XrSwapchain sc;
    std::vector<ID3D11Texture2D *> real; // the runtime's images (the thread's device)
    ID3D11Texture2D *stage[TURN_SETS];   // what the game's thread fills (the game's device)
    ID3D11Texture2D *open[TURN_SETS];    // the same textures, opened on the thread's device
    int last;                            // the set copied into the runtime's image last (-1: none)
    // an eye's: the mask of its picture (mask.h) beside it, the same way (the runtime gets none of it)
    ID3D11Texture2D *zstage[TURN_SETS], *zopen[TURN_SETS];
    // ... and what moves in it, with its own way (mask.h, g_maskMv), half as large
    ID3D11Texture2D *vstage[TURN_SETS], *vopen[TURN_SETS];
};
static ID3D11Device *s_tdDev;
static ID3D11DeviceContext *s_tdCtx;
static TurnChain s_tc[8];
static int s_tset;                   // the set the game's thread fills in the frame it makes now
static bool s_tWalk;                 // [vr] world_walk, as it was at the start
static bool s_tMoveShow;             // [vr] world_move=2: what is carried on is shown in red
static bool s_tMove;                 // [vr] world_move, as it was at the start: what moves is carried on by its own way
static float s_tOutside;             // [vr] world_outside, as it was at the start: above 0, the views from outside
                                     // the mech are turned on with the camera too, but for what is nearer than this
static bool s_tnoTurn;               // world_turn=2 (diagnosis): the thread hands the frames over, nothing is turned
static unsigned s_twrote;            // the swap chains (bits, places in s_tc) that frame has filled so far
static ID3D11Query *s_tq[TURN_SETS]; // the game's device: the graphics card is done with what filled the set
// The same told by a fence where Direct3D has one (11.4): the game's thread signals it after a frame's draws, the
// thread reads on its own device how far the graphics card has come - and the game need not wait to find out.
static ID3D11Fence *s_tfence, *s_tfenceOpen; // on the game's device; the same, opened on the thread's
static ID3D11DeviceContext4 *s_tctx4;
static UINT64 s_tfenceV;
// the box on a target ([vr] mark_move, markDraw), a small picture of each set: on the game's device, opened on the thread's
static ID3D11Texture2D *s_mkStage[TURN_SETS], *s_mkOpen[TURN_SETS];
static ID3D11RenderTargetView *s_mkRtv[TURN_SETS];
static unsigned s_mkBoxFrame = ~0u;  // the frame whose box is in one
static float s_mkRows[2][12];        // for each eye: core.h, mcMarkRows

static TurnChain *turnChainOf(XrSwapchain sc) {
    if (sc != XR_NULL_HANDLE)
        for (TurnChain &c : s_tc)
            if (c.sc == sc) return &c;
    return nullptr;
}

static void turnChainDrop(XrSwapchain sc) {
    TurnChain *c = turnChainOf(sc);
    if (!c) return;
    for (int i = 0; i < TURN_SETS; ++i) {
        if (c->open[i]) c->open[i]->Release();
        if (c->stage[i]) c->stage[i]->Release();
        if (c->zopen[i]) c->zopen[i]->Release();
        if (c->zstage[i]) c->zstage[i]->Release();
        if (c->vopen[i]) c->vopen[i]->Release();
        if (c->vstage[i]) c->vstage[i]->Release();
    }
    *c = {};
}

// a swap chain just made: img holds the runtime's images; afterwards the textures the game's thread fills
static bool turnChain(XrSwapchain sc, std::vector<XrSwapchainImageD3D11KHR> &img, bool eye = false) {
    TurnChain *c = nullptr;
    for (TurnChain &f : s_tc)
        if (!c && f.sc == XR_NULL_HANDLE) c = &f;
    if (!c || img.empty() || !img[0].texture) return false;
    D3D11_TEXTURE2D_DESC rd, d = {};
    img[0].texture->GetDesc(&rd);
    d.Width = rd.Width, d.Height = rd.Height, d.MipLevels = 1, d.ArraySize = 1, d.Format = rd.Format;
    d.SampleDesc.Count = 1;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    d.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
    *c = {};
    c->last = -1;
    bool ok = rd.MipLevels == 1 && rd.ArraySize == 1 && rd.SampleDesc.Count == 1;
    // (empty as the runtime's images are: the HUD fills a part of its image only, and what the graphics card's
    // memory held before - pieces of old pictures, trees - stood in the HUD's layers, another piece every frame)
    std::vector<uint8_t> zero((size_t)rd.Width * rd.Height * 4);
    D3D11_SUBRESOURCE_DATA init = {zero.data(), rd.Width * 4, 0};
    for (int i = 0; i < s_tsetN && ok; ++i) {
        IDXGIResource *res = nullptr;
        HANDLE h = nullptr;
        ok = SUCCEEDED(g_dev->CreateTexture2D(&d, &init, &c->stage[i])) && c->stage[i] &&
             SUCCEEDED(c->stage[i]->QueryInterface(__uuidof(IDXGIResource), (void **)&res)) && res &&
             SUCCEEDED(res->GetSharedHandle(&h)) && h &&
             SUCCEEDED(s_tdDev->OpenSharedResource(h, __uuidof(ID3D11Texture2D), (void **)&c->open[i])) &&
             c->open[i];
        if (res) res->Release();
        if (ok && eye && g_maskOn) { // (16 bits: mask.h)
            D3D11_TEXTURE2D_DESC zd = d;
            zd.Format = DXGI_FORMAT_R16_UNORM;
            IDXGIResource *zr = nullptr;
            HANDLE zh = nullptr;
            bool zok = SUCCEEDED(g_dev->CreateTexture2D(&zd, nullptr, &c->zstage[i])) && c->zstage[i] &&
                       SUCCEEDED(c->zstage[i]->QueryInterface(__uuidof(IDXGIResource), (void **)&zr)) && zr &&
                       SUCCEEDED(zr->GetSharedHandle(&zh)) && zh &&
                       SUCCEEDED(s_tdDev->OpenSharedResource(zh, __uuidof(ID3D11Texture2D), (void **)&c->zopen[i])) &&
                       c->zopen[i];
            if (zr) zr->Release();
            if (!zok) {
                logf("vr: world_turn - no shared texture for the cockpit's mask: the cockpit turns with the world");
                g_maskOn = false;
            }
            // (what moves, for the thread to carry on: where the renderer tells its motion - mw4hook's interface)
            if (zok && g_apiMode && s_tMove) {
                D3D11_TEXTURE2D_DESC vd = d;
                vd.Width = max(1u, d.Width / 2), vd.Height = max(1u, d.Height / 2);
                vd.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
                IDXGIResource *vr2 = nullptr;
                HANDLE vh = nullptr;
                const bool vok =
                    SUCCEEDED(g_dev->CreateTexture2D(&vd, nullptr, &c->vstage[i])) && c->vstage[i] &&
                    SUCCEEDED(c->vstage[i]->QueryInterface(__uuidof(IDXGIResource), (void **)&vr2)) && vr2 &&
                    SUCCEEDED(vr2->GetSharedHandle(&vh)) && vh &&
                    SUCCEEDED(s_tdDev->OpenSharedResource(vh, __uuidof(ID3D11Texture2D), (void **)&c->vopen[i])) &&
                    c->vopen[i];
                if (vr2) vr2->Release();
                if (vok) {
                    g_maskCarry = true;
                } else {
                    logf("vr: world_turn - no shared texture for what moves: it is not carried on");
                    s_tMove = false, g_maskCarry = false;
                }
            }
        }
    }
    if (!ok) {
        logf("vr: world_turn - no shared texture for a swap chain (%ux%u, format %d, %u mips)", rd.Width, rd.Height,
             (int)rd.Format, rd.MipLevels);
        for (int i = 0; i < TURN_SETS; ++i) {
            if (c->open[i]) c->open[i]->Release();
            if (c->stage[i]) c->stage[i]->Release();
        }
        *c = {};
        return false;
    }
    for (const XrSwapchainImageD3D11KHR &im : img) c->real.push_back(im.texture);
    img.assign(s_tsetN, {XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
    for (int i = 0; i < s_tsetN; ++i) img[i].texture = c->stage[i];
    c->sc = sc;
    return true;
}

// the fence, shared by both devices; without one (an older Direct3D) the query tells as before
static void turnFence() {
    ID3D11Device5 *d5 = nullptr, *t5 = nullptr;
    HANDLE h = nullptr;
    const bool ok = SUCCEEDED(g_dev->QueryInterface(__uuidof(ID3D11Device5), (void **)&d5)) && d5 &&
                    SUCCEEDED(s_tdDev->QueryInterface(__uuidof(ID3D11Device5), (void **)&t5)) && t5 &&
                    SUCCEEDED(g_imm->QueryInterface(__uuidof(ID3D11DeviceContext4), (void **)&s_tctx4)) && s_tctx4 &&
                    SUCCEEDED(d5->CreateFence(0, D3D11_FENCE_FLAG_SHARED, __uuidof(ID3D11Fence), (void **)&s_tfence)) &&
                    s_tfence && SUCCEEDED(s_tfence->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &h)) && h &&
                    SUCCEEDED(t5->OpenSharedFence(h, __uuidof(ID3D11Fence), (void **)&s_tfenceOpen)) && s_tfenceOpen;
    if (h) CloseHandle(h);
    if (d5) d5->Release();
    if (t5) t5->Release();
    if (!ok) {
        if (s_tfenceOpen) s_tfenceOpen->Release();
        if (s_tfence) s_tfence->Release();
        if (s_tctx4) s_tctx4->Release();
        s_tfenceOpen = s_tfence = nullptr, s_tctx4 = nullptr;
    }
    logf(ok ? "vr: world_turn - a fence tells the thread when the graphics card is done with a frame"
            : "vr: world_turn - no fence (Direct3D 11.4): the game waits for the graphics card after each frame");
}

// before the session is made: the thread's device, on the game's graphics card
static bool turnDevice() {
    s_tsetN = g_apiMode ? TURN_SETS : 3;
    IDXGIDevice *xd = nullptr;
    IDXGIAdapter *ad = nullptr;
    const D3D_FEATURE_LEVEL fl[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    bool ok = SUCCEEDED(g_dev->QueryInterface(__uuidof(IDXGIDevice), (void **)&xd)) && xd &&
              SUCCEEDED(xd->GetAdapter(&ad)) && ad &&
              SUCCEEDED(r_CreateDevice(ad, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, fl, 2,
                                       D3D11_SDK_VERSION, &s_tdDev, nullptr, &s_tdCtx)) &&
              s_tdDev && s_tdCtx;
    if (ad) ad->Release();
    if (xd) xd->Release();
    for (int i = 0; i < s_tsetN && ok; ++i) {
        D3D11_QUERY_DESC q = {D3D11_QUERY_EVENT, 0};
        ok = SUCCEEDED(g_dev->CreateQuery(&q, &s_tq[i])) && s_tq[i];
    }
    if (!ok) {
        logf("vr: world_turn - no device for the thread, the frames go at the game's Present as before");
        if (s_tdCtx) s_tdCtx->Release();
        if (s_tdDev) s_tdDev->Release();
        s_tdCtx = nullptr, s_tdDev = nullptr;
        return false;
    }
    if (g_apiMode) turnFence(); // (the mod's own way gains nothing by it: 50.9 pictures a second with, 51.6 without)
    // it shares its functions with the game's device: the mod's hooks leave it alone, as they do the runtime's
    g_turnDev = s_tdDev;
    ctxOf(s_tdCtx)->foreign = true;
    // Two threads use the thread's device (the game's makes swap chains on it). The game's device stays the game's
    // thread's alone: made safe for two threads, its context no longer went through the mod's hooks (one draw
    // call seen in a frame, of 550) - no eye's own cockpit handling, trees in the sky. So the thread never
    // touches it; the game's thread tells it when the graphics card is done with a frame (turnWait).
    ID3D10Multithread *mt = nullptr;
    if (SUCCEEDED(s_tdDev->QueryInterface(__uuidof(ID3D10Multithread), (void **)&mt)) && mt) {
        mt->SetMultithreadProtected(TRUE);
        mt->Release();
    }
    IDXGIDevice *td = nullptr;
    if (SUCCEEDED(s_tdDev->QueryInterface(__uuidof(IDXGIDevice), (void **)&td)) && td) {
        td->SetGPUThreadPriority(7); // before the game's work on the graphics card
        td->Release();
    }
    return true;
}

// the runtime's swap chain calls, their time taken apart (perf.cpp: a frame's parts; Virtual Desktop may wait in them).
// With the thread's device the game's thread fills its own textures: the set of the frame it makes.
static XrResult vrAcquire(XrSwapchain sc, const XrSwapchainImageAcquireInfo *ai, uint32_t *idx) {
    if (s_tdDev) {
        TurnChain *c = turnChainOf(sc);
        if (!c) return XR_ERROR_HANDLE_INVALID;
        *idx = (uint32_t)s_tset;
        s_twrote |= 1u << (c - s_tc);
        return XR_SUCCESS;
    }
    PerfScope perf(PF_SCWAIT);
    return g_vr.AcquireSwapchainImage(sc, ai, idx);
}
static XrResult vrWaitImage(XrSwapchain sc, const XrSwapchainImageWaitInfo *wi) {
    if (s_tdDev) return XR_SUCCESS;
    PerfScope perf(PF_SCWAIT);
    return g_vr.WaitSwapchainImage(sc, wi);
}
static XrResult vrRelease(XrSwapchain sc, const XrSwapchainImageReleaseInfo *ri) {
    if (s_tdDev) return XR_SUCCESS;
    PerfScope perf(PF_SCREL);
    return g_vr.ReleaseSwapchainImage(sc, ri);
}

template <class F> static bool vrGet(F &fn, const char *name) {
    PFN_xrVoidFunction f = nullptr;
    if (XR_FAILED(g_vr.gipa(g_vr.instance, name, &f)) || !f) {
        logf("vr: %s not available", name);
        return false;
    }
    fn = (F)f;
    return true;
}

static bool vrElevated() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return true; // not known: as if
    TOKEN_ELEVATION el = {};
    DWORD got = 0;
    bool yes = !GetTokenInformation(tok, TokenElevation, &el, sizeof el, &got) || el.TokenIsElevated;
    CloseHandle(tok);
    return yes;
}

// the active runtime for this (32-bit) process: HKLM\SOFTWARE\Khronos\OpenXR\1 seen through WOW64
static bool vrLoadRuntime() {
    wchar_t json[MAX_PATH] = {};
    DWORD sz = sizeof json;
    // XR_RUNTIME_JSON names another runtime's manifest for this process alone, as the standard loader has it - and
    // like it, not for a process with administrator rights
    DWORD en = GetEnvironmentVariableW(L"XR_RUNTIME_JSON", json, MAX_PATH);
    // (Wine runs every program as an administrator: there the variable counts all the same)
    const bool wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
    bool fromEnv = en > 0 && en < MAX_PATH && (wine || !vrElevated());
    if (en > 0 && en < MAX_PATH && !fromEnv)
        logf("vr: XR_RUNTIME_JSON is set but left aside - the game runs with administrator rights");
    if (fromEnv)
        logf("vr: the runtime's manifest comes from XR_RUNTIME_JSON");
    else
        json[0] = 0;
    if (!fromEnv && RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Khronos\\OpenXR\\1", L"ActiveRuntime",
                                 RRF_RT_REG_SZ | RRF_SUBKEY_WOW6432KEY, nullptr, json, &sz) != ERROR_SUCCESS) {
        logf("vr: no active 32-bit OpenXR runtime in the registry");
        return false;
    }
    FILE *f = _wfsopen(json, L"rb", _SH_DENYNO);
    if (!f) {
        logf("vr: runtime manifest %s not readable", narrow(json).c_str());
        return false;
    }
    std::string text;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
    fclose(f);
    size_t k = text.find("\"library_path\"");
    size_t q1 = k == std::string::npos ? k : text.find('"', text.find(':', k) + 1);
    size_t q2 = q1 == std::string::npos ? q1 : text.find('"', q1 + 1);
    if (q2 == std::string::npos) {
        logf("vr: no library_path in %s", narrow(json).c_str());
        return false;
    }
    std::string lib = text.substr(q1 + 1, q2 - q1 - 1);
    std::string clean; // JSON escapes: "\\" -> "\"
    for (size_t i = 0; i < lib.size(); ++i) {
        if (lib[i] == '\\' && i + 1 < lib.size() && lib[i + 1] == '\\') ++i;
        clean += lib[i];
    }
    std::wstring path(clean.begin(), clean.end());
    if (!(path.size() > 2 && (path[1] == L':' || (path[0] == L'\\' && path[1] == L'\\')))) {
        std::wstring dir = json;
        dir = dir.substr(0, dir.find_last_of(L"\\/") + 1);
        path = dir + path;
    }
    g_vr.runtime = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!g_vr.runtime) {
        logf("vr: runtime %s not loaded (%lu)", narrow(path.c_str()).c_str(), GetLastError());
        return false;
    }
    auto negotiate =
        (PFN_xrNegotiateLoaderRuntimeInterface)GetProcAddress(g_vr.runtime, "xrNegotiateLoaderRuntimeInterface");
    if (!negotiate) {
        logf("vr: runtime has no xrNegotiateLoaderRuntimeInterface");
        return false;
    }
    XrNegotiateLoaderInfo li = {};
    li.structType = XR_LOADER_INTERFACE_STRUCT_LOADER_INFO;
    li.structVersion = XR_LOADER_INFO_STRUCT_VERSION;
    li.structSize = sizeof li;
    li.minInterfaceVersion = 1;
    li.maxInterfaceVersion = XR_CURRENT_LOADER_RUNTIME_VERSION;
    li.minApiVersion = XR_MAKE_VERSION(1, 0, 0);
    li.maxApiVersion = XR_MAKE_VERSION(1, 0x3ff, 0xfff);
    XrNegotiateRuntimeRequest rr = {};
    rr.structType = XR_LOADER_INTERFACE_STRUCT_RUNTIME_REQUEST;
    rr.structVersion = XR_RUNTIME_INFO_STRUCT_VERSION;
    rr.structSize = sizeof rr;
    if (XR_FAILED(negotiate(&li, &rr)) || !rr.getInstanceProcAddr) {
        logf("vr: negotiation with the runtime failed");
        return false;
    }
    g_vr.gipa = rr.getInstanceProcAddr;
    logf("vr: runtime %s loaded (interface %u, API %u.%u)", narrow(path.c_str()).c_str(), rr.runtimeInterfaceVersion,
         XR_VERSION_MAJOR(rr.runtimeApiVersion), XR_VERSION_MINOR(rr.runtimeApiVersion));
    return true;
}

static bool g_vrIniAgain;
void vrIniAgain() { g_vrIniAgain = true; }

// [vr] ini_watch=1 (0 as the mod comes): the settings are read again only when one of their files was written. Read
// anew every two seconds, as without it, they cost a headset on its own (Wine on an emulated processor) 45 ms each
// time - a jerk every two seconds. true: to be read now
static bool vrIniDue() {
    static int watch = -1;
    if (watch < 0) watch = GetPrivateProfileIntW(L"vr", L"ini_watch", 0, (g_dir + L"mw4vr.ini").c_str()) != 0;
    if (!watch) return true;
    return fileIniChanged();
}
static void vrReadIni() {
    std::wstring p = g_dir + L"mw4vr.ini";
    aaReadIni();
    wchar_t b[64];
    GetPrivateProfileStringW(L"vr", L"screen_distance", L"2.5", b, 64, p.c_str());
    g_vr.distance = (float)_wtof(b);
    GetPrivateProfileStringW(L"vr", L"screen_width", L"4.0", b, 64, p.c_str());
    g_vr.width = (float)_wtof(b);
    GetPrivateProfileStringW(L"vr", L"eye_offset_m", L"0.032", b, 64, p.c_str());
    g_vr.eyeOffset = (float)_wtof(b);
    GetPrivateProfileStringW(L"vr", L"ipd_m", L"0.064", b, 64, p.c_str());
    g_vr.ipd = (float)_wtof(b);
    g_vr.tracking = GetPrivateProfileIntW(L"vr", L"tracking", 1, p.c_str()) != 0;
    g_srcCam = g_vr.tracking && GetPrivateProfileIntW(L"vr", L"source_camera", 1, p.c_str()) != 0;
    // (Not beside mw4hook's interface: nothing of the mod's own way may run there. The hook was installed all
    // the same and timed the game's whole camera pass as the left eye's - a performance run's table told 10 ms
    // for an eye that takes 4.)
    if (g_srcCam && !g_camHooked && !g_apiMode) camInstall();
    GetPrivateProfileStringW(L"vr", L"cockpit_scale", L"1.0", b, 64, p.c_str());
    g_vr.cockpitScale = (float)_wtof(b);
    if (g_vr.cockpitScale <= 0) g_vr.cockpitScale = 1;
    GetPrivateProfileStringW(L"vr", L"cockpit_range_m", L"8.0", b, 64, p.c_str());
    g_cockpitRange = (float)_wtof(b);
    g_vr.mechReproject = GetPrivateProfileIntW(L"vr", L"mech_reproject", 1, p.c_str()) != 0;
    g_vr.halfRate = GetPrivateProfileIntW(L"vr", L"half_rate", 0, p.c_str()) != 0;
    {
        static int last = -1;
        int dd = GetPrivateProfileIntW(L"vr", L"double_draw", 1, p.c_str()) != 0;
        if (dd != last) g_doubleDraw = dd != 0, last = dd; // (a failed try switches it off until the ini changes)
    }
    GetPrivateProfileStringW(L"vr", L"hud_panel_x_m", L"0", b, 64, p.c_str());
    g_vr.panelX = (float)_wtof(b);
    GetPrivateProfileStringW(L"vr", L"hud_panel_y_m", L"0", b, 64, p.c_str());
    g_vr.panelY = (float)_wtof(b);
    GetPrivateProfileStringW(L"vr", L"world_scale", L"1.0", b, 64, p.c_str());
    g_vr.worldScale = (float)_wtof(b);
    if (g_vr.worldScale <= 0) g_vr.worldScale = 1;
    g_cockpitDelta = g_vr.cockpitScale - g_vr.worldScale;
    GetPrivateProfileStringW(L"vr", L"seat_forward_m", L"0", b, 64, p.c_str());
    g_vr.seatFwd = (float)_wtof(b);
    GetPrivateProfileStringW(L"vr", L"seat_up_m", L"0", b, 64, p.c_str());
    g_vr.seatUp = (float)_wtof(b);
    GetPrivateProfileStringW(L"vr", L"zoom_window_scale", L"0.45", b, 64, p.c_str());
    g_vr.zoomWinScale = (float)_wtof(b);
    if (g_vr.zoomWinScale < 0.1f || g_vr.zoomWinScale > 1.0f) g_vr.zoomWinScale = 0.45f;
    GetPrivateProfileStringW(L"vr", L"zoom_window_margin", L"0.02", b, 64, p.c_str());
    g_vr.zoomWinMargin = (float)_wtof(b);
    if (g_vr.zoomWinMargin < 0 || g_vr.zoomWinMargin > 0.2f) g_vr.zoomWinMargin = 0.02f;
    GetPrivateProfileStringW(L"vr", L"zoom_scale", L"0.9", b, 64, p.c_str());
    g_vr.zoomScale = (float)_wtof(b);
    if (g_vr.zoomScale < 0.1f || g_vr.zoomScale > 1.0f) g_vr.zoomScale = 0.9f;
    GetPrivateProfileStringW(L"vr", L"fov_scale", L"1.0", b, 64, p.c_str());
    g_vr.fovScale = (float)_wtof(b);
    if (g_vr.fovScale <= 0.2f || g_vr.fovScale > 1.5f) g_vr.fovScale = 1;
    GetPrivateProfileStringW(L"vr", L"hud_distance_m", L"5.0", b, 64, p.c_str());
    g_vr.hudDistance = (float)_wtof(b);
    g_vr.hudLayer = GetPrivateProfileIntW(L"vr", L"hud_layer", 1, p.c_str()) != 0;
    g_swayOn = g_vr.hudLayer && GetPrivateProfileIntW(L"vr", L"hud_sway", 1, p.c_str()) != 0;
    GetPrivateProfileStringW(L"vr", L"hud_sway_gain", L"1.0", b, 64, p.c_str());
    g_swayGain = (float)_wtof(b);

    GetPrivateProfileStringW(L"vr", L"hud_panel_distance_m", L"1.5", b, 64, p.c_str());
    g_vr.hudNear = (float)_wtof(b);
    if (g_vr.hudNear < 0.3f) g_vr.hudNear = 0.3f;
    GetPrivateProfileStringW(L"vr", L"hud_panel_scale", L"0.6", b, 64, p.c_str());
    g_vr.hudPanelScale = (float)_wtof(b);
    GetPrivateProfileStringW(L"vr", L"menu_scale", L"1.5", b, 64, p.c_str());
    g_vr.menuScale = (float)_wtof(b);
    if (!(g_vr.menuScale >= 0.5f && g_vr.menuScale <= 4.0f)) g_vr.menuScale = g_vr.menuScale == 0 ? 0 : 1.5f;
    if (g_vr.hudPanelScale < 0.2f || g_vr.hudPanelScale > 1.0f) g_vr.hudPanelScale = 0.6f;
    GetPrivateProfileStringW(L"vr", L"hud_top", L"0.12", b, 64, p.c_str());
    g_vr.hudTop = (float)_wtof(b);
    GetPrivateProfileStringW(L"vr", L"hud_bottom", L"0.77", b, 64, p.c_str());
    g_vr.hudBottom = (float)_wtof(b);
    if (!(g_vr.hudTop >= 0 && g_vr.hudTop < g_vr.hudBottom && g_vr.hudBottom <= 1))
        g_vr.hudTop = 0.12f, g_vr.hudBottom = 0.77f;
    GetPrivateProfileStringW(L"vr", L"hud_left", L"0.25", b, 64, p.c_str());
    g_vr.hudLeft = (float)_wtof(b);
    GetPrivateProfileStringW(L"vr", L"hud_right", L"0.72", b, 64, p.c_str());
    g_vr.hudRight = (float)_wtof(b);
    if (!(g_vr.hudLeft >= 0 && g_vr.hudLeft < g_vr.hudRight && g_vr.hudRight <= 1))
        g_vr.hudLeft = 0.25f, g_vr.hudRight = 0.72f;
    // the cross-hair with its range, pitch scale and weapon groups: a part about the picture's middle, shown smaller
    GetPrivateProfileStringW(L"vr", L"hud_cross_rect", L"0.39 0.415 0.61 0.585", b, 64, p.c_str());
    if (swscanf_s(b, L"%f %f %f %f", g_vr.cross, g_vr.cross + 1, g_vr.cross + 2, g_vr.cross + 3) != 4)
        g_vr.cross[0] = g_vr.cross[2] = 0;
    GetPrivateProfileStringW(L"vr", L"hud_cross_scale", L"0.25", b, 64, p.c_str());
    g_vr.crossScale = (float)_wtof(b);
    if (!(g_vr.crossScale >= 0.1f && g_vr.crossScale <= 1.0f)) g_vr.crossScale = 0.25f;
    GetPrivateProfileStringW(L"vr", L"hud_twist_rect", L"0.42 0.585 0.58 0.665", b, 64, p.c_str());
    if (swscanf_s(b, L"%f %f %f %f", g_vr.twist, g_vr.twist + 1, g_vr.twist + 2, g_vr.twist + 3) != 4)
        g_vr.twist[0] = g_vr.twist[2] = 0;
    GetPrivateProfileStringW(L"vr", L"hud_twist_shift", L"-0.045", b, 64, p.c_str());
    g_vr.twistDv = (float)_wtof(b);
    // this cockpit's own values (mech.cpp) over the [vr] ones
    g_mechOn = GetPrivateProfileIntW(L"vr", L"mech_profiles", 1, p.c_str()) != 0;
    g_mechAuto = GetPrivateProfileIntW(L"vr", L"mech_auto_fit", 1, p.c_str()) != 0;
    {
        MechValues gv = {g_vr.cockpitScale, g_vr.seatFwd, g_vr.seatUp,       g_vr.panelX,
                         g_vr.panelY,       g_vr.hudNear, g_vr.hudPanelScale},
                   mv = gv;
        const char *how = "the [vr] values";
        if (g_mechCur >= 0 && g_mechCur < g_mechN) mechReload(g_mechCur);
        if (mechValues(gv, &mv, &how)) {
            g_vr.cockpitScale = mv.cockpitScale > 0 ? mv.cockpitScale : gv.cockpitScale;
            g_vr.seatFwd = mv.seatFwd, g_vr.seatUp = mv.seatUp;
            g_vr.panelX = mv.panelX, g_vr.panelY = mv.panelY;
            g_vr.hudNear = mv.panelDist >= 0.3f ? mv.panelDist : gv.panelDist;
            g_vr.hudPanelScale = (mv.panelScale >= 0.2f && mv.panelScale <= 1.0f) ? mv.panelScale : gv.panelScale;
            g_cockpitDelta = g_vr.cockpitScale - g_vr.worldScale;
        }
        static int lastCur = -2;
        static float last[7];
        float now[7] = {g_vr.cockpitScale, g_vr.seatFwd, g_vr.seatUp,       g_vr.panelX,
                        g_vr.panelY,       g_vr.hudNear, g_vr.hudPanelScale};
        if (g_mechOn && (lastCur != g_mechCur || memcmp(last, now, sizeof now) != 0)) {
            lastCur = g_mechCur;
            memcpy(last, now, sizeof now);
            logf("mech: profile %d in use (%s) - cockpit scale %.3f, seat %.2f m forward %.2f m up, panels %.2f m "
                 "right %.2f m up at %.2f m, scale %.2f",
                 g_mechCur + 1, how, now[0], now[1], now[2], now[3], now[4], now[5], now[6]);
        }
    }
    // HUD shift per eye: with each eye's quad centred in front of it, zero disparity lies at infinity;
    // a point at distance D appears ipd/2 * Q/D towards the nose on a quad at distance Q
    if (g_vr.hudDistance > 0.1f && g_srcCam && g_P00 > 0 && g_vr.w) // the game's own projection
        g_hudPx = 0.5f * g_vr.ipd / g_vr.hudDistance * g_P00 * 0.5f * (float)g_vr.w;
    else if (g_vr.hudDistance > 0.1f && g_vr.tracking && g_vrFovOk && g_vr.w) // projection layer: the rendered fov
        g_hudPx = 0.5f * g_vr.ipd / g_vr.hudDistance / (g_vrFov[0][1] - g_vrFov[0][0]) * (float)g_vr.w;
    else if (g_vr.hudDistance > 0.1f && g_vr.width > 0 && g_vr.w)
        g_hudPx = 0.5f * g_vr.ipd * g_vr.distance / g_vr.hudDistance / g_vr.width * (float)g_vr.w;
    else
        g_hudPx = 0;
    if (g_hudLayerOn) g_hudPx = 0; // the HUD is its own layer: no shift inside the eye images
}

static XrResult vrMakeInstance(XrInstance *to) {
    const char *exts[] = {"XR_KHR_D3D11_enable"};
    XrInstanceCreateInfo ici = {XR_TYPE_INSTANCE_CREATE_INFO};
    strcpy_s(ici.applicationInfo.applicationName, "MW4VR probe");
    ici.applicationInfo.applicationVersion = 1;
    strcpy_s(ici.applicationInfo.engineName, "MW4Engine");
    ici.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    ici.enabledExtensionCount = 1;
    ici.enabledExtensionNames = exts;
    return g_vr.CreateInstance(&ici, to);
}

// the runtime loaded, its instance made and the headset found: early for the size the game renders at
// (vrRecommendedHeight, before the game has its device), else at the first Present (vrInit)
static bool vrInstance() {
    if (!g_vr.instance) {
        if (!vrLoadRuntime()) return false;
        if (!vrGet(g_vr.CreateInstance, "xrCreateInstance")) return false;
        if (!vrCheck(vrMakeInstance(&g_vr.instance), "xrCreateInstance")) return false;
    }
    if (g_vr.system == XR_NULL_SYSTEM_ID) {
        if (!vrGet(g_vr.GetSystem, "xrGetSystem")) return false;
        XrSystemGetInfo sgi = {XR_TYPE_SYSTEM_GET_INFO};
        sgi.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        if (!vrCheck(g_vr.GetSystem(g_vr.instance, &sgi, &g_vr.system), "xrGetSystem (is the headset connected?)"))
            return false;
    }
    return true;
}

static uint32_t s_recW, s_recH; // what the runtime recommends for an eye's picture (0: not asked, or none)
int vrRecommendedHeight() {
    if (!vrInstance()) return 0;
    PFN_xrEnumerateViewConfigurationViews enumViews = nullptr;
    if (!vrGet(enumViews, "xrEnumerateViewConfigurationViews")) return 0;
    XrViewConfigurationView v[2] = {{XR_TYPE_VIEW_CONFIGURATION_VIEW}, {XR_TYPE_VIEW_CONFIGURATION_VIEW}};
    uint32_t n = 0;
    if (!vrCheck(enumViews(g_vr.instance, g_vr.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &n, v),
                 "xrEnumerateViewConfigurationViews") ||
        n < 1)
        return 0;
    uint32_t h = v[0].recommendedImageRectHeight;
    if (n > 1 && v[1].recommendedImageRectHeight > h) h = v[1].recommendedImageRectHeight;
    s_recW = v[0].recommendedImageRectWidth, s_recH = h;
    logf("vr: the runtime recommends %u x %u pixels an eye", v[0].recommendedImageRectWidth, h);
    return (int)h;
}

static bool vrInitSized(UINT width, UINT height);
// the eyes' swap chains, g_vr.eyeW x g_vr.eyeH
static bool vrEyeChains(int64_t fmt) {
    for (int e = 0; e < 2; ++e) {
        XrSwapchainCreateInfo ci = {XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        ci.format = fmt;
        ci.sampleCount = 1;
        ci.width = g_vr.eyeW;
        ci.height = g_vr.eyeH;
        ci.faceCount = 1;
        ci.arraySize = 1;
        ci.mipCount = 1;
        if (!vrCheck(g_vr.CreateSwapchain(g_vr.session, &ci, &g_vr.sc[e]), "xrCreateSwapchain")) return false;
        uint32_t ni = 0;
        g_vr.EnumerateSwapchainImages(g_vr.sc[e], 0, &ni, nullptr);
        g_vr.img[e].assign(ni, {XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
        if (!vrCheck(
                g_vr.EnumerateSwapchainImages(g_vr.sc[e], ni, &ni, (XrSwapchainImageBaseHeader *)g_vr.img[e].data()),
                "xrEnumerateSwapchainImages"))
            return false;
        if (s_tdDev && !turnChain(g_vr.sc[e], g_vr.img[e], true)) return false;
    }
    return true;
}
static bool vrInit(IDXGISwapChain *swap) {
    // swap chains at the game's back buffer size
    DXGI_SWAP_CHAIN_DESC d;
    swap->GetDesc(&d);
    return vrInitSized(d.BufferDesc.Width, d.BufferDesc.Height);
}
static bool vrInitSized(UINT width, UINT height) {
    if (!g_dev) return false;
    vrReadIni();
    if (!vrInstance()) return false;
    if (!(vrGet(g_vr.CreateSession, "xrCreateSession") &&
          vrGet(g_vr.CreateReferenceSpace, "xrCreateReferenceSpace") &&
          vrGet(g_vr.EnumerateSwapchainFormats, "xrEnumerateSwapchainFormats") &&
          vrGet(g_vr.CreateSwapchain, "xrCreateSwapchain") &&
          vrGet(g_vr.EnumerateSwapchainImages, "xrEnumerateSwapchainImages") &&
          vrGet(g_vr.AcquireSwapchainImage, "xrAcquireSwapchainImage") &&
          vrGet(g_vr.WaitSwapchainImage, "xrWaitSwapchainImage") &&
          vrGet(g_vr.ReleaseSwapchainImage, "xrReleaseSwapchainImage") && vrGet(g_vr.PollEvent, "xrPollEvent") &&
          vrGet(g_vr.BeginSession, "xrBeginSession") && vrGet(g_vr.EndSession, "xrEndSession") &&
          vrGet(g_vr.WaitFrame, "xrWaitFrame") && vrGet(g_vr.BeginFrame, "xrBeginFrame") &&
          vrGet(g_vr.EndFrame, "xrEndFrame") && vrGet(g_vr.LocateViews, "xrLocateViews") &&
          vrGet(g_vr.RequestExitSession, "xrRequestExitSession") &&
          vrGet(g_vr.GetD3D11GraphicsRequirementsKHR, "xrGetD3D11GraphicsRequirementsKHR")))
        return false;
    vrGet(g_vr.DestroySwapchain, "xrDestroySwapchain");
    XrGraphicsRequirementsD3D11KHR req = {XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR};
    if (!vrCheck(g_vr.GetD3D11GraphicsRequirementsKHR(g_vr.instance, g_vr.system, &req),
                 "xrGetD3D11GraphicsRequirementsKHR"))
        return false;

    XrGraphicsBindingD3D11KHR gb = {XR_TYPE_GRAPHICS_BINDING_D3D11_KHR};
    // ([vr] world_turn, read at the start: the session on a device of the mod's own. On unless the file says 0.)
    int wt = GetPrivateProfileIntW(L"vr", L"world_turn", 1, (g_dir + L"mw4vr.ini").c_str());
    if (wt) turnDevice();
    s_tnoTurn = wt == 2;
    // the cockpit not turned with the world: told from it by a mask of the eyes' pictures (mask.cpp)
    g_maskOn = s_tdDev && GetPrivateProfileIntW(L"vr", L"cockpit_mask", 1, (g_dir + L"mw4vr.ini").c_str()) != 0;
    // the world shifted by its distance as the mech walks (the mask tells the distance)
    s_tWalk = g_maskOn && GetPrivateProfileIntW(L"vr", L"world_walk", 1, (g_dir + L"mw4vr.ini").c_str()) != 0;
    s_tMove = g_maskOn && GetPrivateProfileIntW(L"vr", L"world_move", 1, (g_dir + L"mw4vr.ini").c_str()) != 0;
    s_tMoveShow = s_tMove && GetPrivateProfileIntW(L"vr", L"world_move", 1, (g_dir + L"mw4vr.ini").c_str()) == 2;
    g_maskMvSlow = s_tMoveShow;
    s_tOutside = (float)GetPrivateProfileIntW(L"vr", L"world_outside", 70, (g_dir + L"mw4vr.ini").c_str());
    if (!(s_tOutside >= 0 && s_tOutside <= 2000)) s_tOutside = 70;
    g_maskOutRange = s_tOutside; // (mask.cpp: from outside the mech, what is nearer stays)
    gb.device = s_tdDev ? s_tdDev : g_dev;
    XrSessionCreateInfo sci = {XR_TYPE_SESSION_CREATE_INFO};
    sci.next = &gb;
    sci.systemId = g_vr.system;
    if (!vrCheck(g_vr.CreateSession(g_vr.instance, &sci, &g_vr.session), "xrCreateSession")) return false;

    XrReferenceSpaceCreateInfo rsci = {XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    rsci.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    rsci.poseInReferenceSpace.orientation.w = 1;
    if (!vrCheck(g_vr.CreateReferenceSpace(g_vr.session, &rsci, &g_vr.space), "xrCreateReferenceSpace")) return false;

    // the swap chains: sRGB if offered (the game's output is gamma-encoded)
    g_vr.w = g_vr.eyeW = width;
    g_vr.h = g_vr.eyeH = height;
    uint32_t nf = 0;
    g_vr.EnumerateSwapchainFormats(g_vr.session, 0, &nf, nullptr);
    std::vector<int64_t> fmts(nf);
    g_vr.EnumerateSwapchainFormats(g_vr.session, nf, &nf, fmts.data());
    int64_t fmt = 0;
    const int64_t want[] = {DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM};
    for (int64_t w : want)
        for (int64_t f2 : fmts)
            if (!fmt && f2 == w) fmt = w;
    if (!fmt) {
        logf("vr: the runtime offers no B8G8R8A8 swap chain format");
        return false;
    }
    if (!vrEyeChains(fmt)) return false;
    { // the HUD layer
        XrSwapchainCreateInfo ci = {XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        ci.format = fmt;
        ci.sampleCount = 1;
        g_vr.hudFormat = fmt;
        ci.width = hudWideW(g_vr.w); // wider than the eyes' pictures: the HUD beyond the picture's right edge (hud.cpp)
        ci.height = g_vr.h;
        ci.faceCount = 1;
        ci.arraySize = 1;
        ci.mipCount = 1;
        if (XR_SUCCEEDED(g_vr.CreateSwapchain(g_vr.session, &ci, &g_vr.hudSc))) {
            uint32_t ni = 0;
            g_vr.EnumerateSwapchainImages(g_vr.hudSc, 0, &ni, nullptr);
            g_vr.hudImg.assign(ni, {XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
            if (XR_FAILED(g_vr.EnumerateSwapchainImages(g_vr.hudSc, ni, &ni,
                                                        (XrSwapchainImageBaseHeader *)g_vr.hudImg.data())) ||
                (s_tdDev && !turnChain(g_vr.hudSc, g_vr.hudImg)))
                g_vr.hudSc = XR_NULL_HANDLE;
        } else {
            g_vr.hudSc = XR_NULL_HANDLE;
            logf("vr: no swap chain for the HUD layer");
        }
    }
    padInit(); // the hand controllers as keys and mouse ([controllers] in mw4vr.ini)
    logf("vr: session ready - swap chains %ux%u format %d, screen %.1f m wide at %.1f m, eye offset %.3f m", g_vr.w,
         g_vr.h, (int)fmt, g_vr.width, g_vr.distance, g_vr.eyeOffset);
    return true;
}

// the thread that hands the frames over with [vr] world_turn (see "the world turned on" below)
static std::mutex s_turnM;
static bool s_turnOn;           // [vr] world_turn, as it was at the start
static volatile bool s_turnRun; // the session runs: the thread hands frames over

// The game's window closes ([vr] run_behind tells, main.cpp): the session and the instance are given back. A
// headset on its own stays in VR mode otherwise - with the desktop in it, which cannot be worked there.
void vrShutdown() {
    static bool done;
    if (done || !g_vr.instance) return;
    done = true;
    std::lock_guard<std::mutex> lock(s_turnM); // (the thread is not between xrBeginFrame and xrEndFrame)
    s_turnRun = false;
    g_vr.running = false;
    PFN_xrDestroySession ds = nullptr;
    PFN_xrDestroyInstance di = nullptr;
    PFN_xrVoidFunction f = nullptr;
    if (g_vr.session && XR_SUCCEEDED(g_vr.gipa(g_vr.instance, "xrDestroySession", &f)) && f) {
        ds = (PFN_xrDestroySession)f;
        ds(g_vr.session);
    }
    g_vr.session = XR_NULL_HANDLE;
    // WinlatorXR's runtime tells the headset in xrEndFrame whether there is VR, and never that it is over: the
    // headset stayed in VR mode until the container was started anew. With the session gone a frame without a
    // picture says it. (Only that runtime, known by its window: another one would be asked for a session it has not.)
    bool told = false;
    if (ds && g_vr.EndFrame && FindWindowW(L"OpenXR Simulator", nullptr)) {
        XrFrameEndInfo ei = {XR_TYPE_FRAME_END_INFO};
        ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        told = XR_SUCCEEDED(g_vr.EndFrame(XR_NULL_HANDLE, &ei));
        Sleep(50); // (it goes out as a datagram, the runtime closes its socket next)
    }
    f = nullptr;
    if (XR_SUCCEEDED(g_vr.gipa(g_vr.instance, "xrDestroyInstance", &f)) && f) {
        di = (PFN_xrDestroyInstance)f;
        di(g_vr.instance);
    }
    g_vr.instance = XR_NULL_HANDLE;
    // That frame switches VR off, not the picture split for the two eyes: the desktop stayed split. This runtime
    // tells the headset to leave both only when an instance is made. So one is made once more and given back.
    bool flat = false;
    if (told && di) {
        XrInstance again = XR_NULL_HANDLE;
        if (XR_SUCCEEDED(vrMakeInstance(&again)) && again != XR_NULL_HANDLE) {
            flat = true;
            Sleep(100); // (the headset reads it with its next frames)
            di(again);
        }
    }
    logf("vr: the game's window closes - session %s, instance %s%s%s", ds ? "given back" : "left",
         di ? "given back" : "left", told ? ", the headset told that VR is over" : "", flat ? " and the picture not split" : "");
}

static void vrPollEvents() {
    XrEventDataBuffer ev = {XR_TYPE_EVENT_DATA_BUFFER};
    while (g_vr.PollEvent(g_vr.instance, &ev) == XR_SUCCESS) {
        if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            auto *sc = (XrEventDataSessionStateChanged *)&ev;
            logf("vr: session state %d", (int)sc->state);
            if (sc->state == XR_SESSION_STATE_READY) {
                XrSessionBeginInfo bi = {XR_TYPE_SESSION_BEGIN_INFO};
                bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                g_vr.running = vrCheck(g_vr.BeginSession(g_vr.session, &bi), "xrBeginSession");
                s_turnRun = s_turnOn && g_vr.running;
            } else if (sc->state == XR_SESSION_STATE_STOPPING) {
                std::lock_guard<std::mutex> lock(s_turnM); // (the thread is not between xrBeginFrame and xrEndFrame)
                s_turnRun = false;
                g_vr.EndSession(g_vr.session);
                g_vr.running = false;
            } else if (sc->state == XR_SESSION_STATE_EXITING || sc->state == XR_SESSION_STATE_LOSS_PENDING) {
                std::lock_guard<std::mutex> lock(s_turnM);
                s_turnRun = false;
                g_vr.running = false;
            }
        } else if (ev.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
            // The headset's own "recentre" (the controller's menu button held, Virtual Desktop's) moves the space the
            // head's poses are told in. Our reference - where the pilot's head is when he sits upright - was taken
            // in the old one: against the moved space the pilot sat somewhere else in the cockpit (far too low,
            // in a test). So the reference is taken anew when the space changes: recentred there is recentred here.
            auto *rc = (XrEventDataReferenceSpaceChangePending *)&ev;
            if (rc->referenceSpaceType == XR_REFERENCE_SPACE_TYPE_LOCAL) {
                g_vr.spaceChange = true, g_vr.spaceChangeAt = rc->changeTime;
                logf("vr: the runtime recentres its space - our reference follows");
            }
        }
        ev = {XR_TYPE_EVENT_DATA_BUFFER};
    }
}

static XrQuaternionf qmul(XrQuaternionf a, XrQuaternionf b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
XrQuaternionf qconj(XrQuaternionf q) { return {-q.x, -q.y, -q.z, q.w}; }
XrVector3f qrot(XrQuaternionf q, XrVector3f v) {
    XrQuaternionf r = qmul(qmul(q, {v.x, v.y, v.z, 0}), qconj(q));
    return {r.x, r.y, r.z};
}

// rotation matrix (row-major, column vectors) -> quaternion
static XrQuaternionf qfromm(const float *m) {
    float tr = m[0] + m[4] + m[8];
    XrQuaternionf q;
    if (tr > 0) {
        float s = sqrtf(tr + 1) * 2;
        q = {(m[7] - m[5]) / s, (m[2] - m[6]) / s, (m[3] - m[1]) / s, 0.25f * s};
    } else if (m[0] > m[4] && m[0] > m[8]) {
        float s = sqrtf(1 + m[0] - m[4] - m[8]) * 2;
        q = {0.25f * s, (m[1] + m[3]) / s, (m[2] + m[6]) / s, (m[7] - m[5]) / s};
    } else if (m[4] > m[8]) {
        float s = sqrtf(1 + m[4] - m[0] - m[8]) * 2;
        q = {(m[1] + m[3]) / s, 0.25f * s, (m[5] + m[7]) / s, (m[2] - m[6]) / s};
    } else {
        float s = sqrtf(1 + m[8] - m[0] - m[4]) * 2;
        q = {(m[2] + m[6]) / s, (m[5] + m[7]) / s, 0.25f * s, (m[3] - m[1]) / s};
    }
    float l = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (l > 1e-6f)
        q = {q.x / l, q.y / l, q.z / l, q.w / l};
    else
        q = {0, 0, 0, 1};
    return q;
}

// a pose in the runtime's space -> rotation and position for the game camera (view coordinates:
// x right, y up, z forward; OpenXR looks along -z), relative to the reference pose
static void vrPoseToGame(const XrPosef &pose, float *R, float *t, float *raw) {
    XrQuaternionf ri = qconj(g_vr.ref.orientation);
    XrQuaternionf q = qmul(ri, pose.orientation);
    XrVector3f d = {pose.position.x - g_vr.ref.position.x, pose.position.y - g_vr.ref.position.y,
                    pose.position.z - g_vr.ref.position.z};
    XrVector3f pr = qrot(ri, d);
    float x = q.x, y = q.y, z = q.z, w = q.w;
    float M[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - z * w),     2 * (x * z + y * w),
                  2 * (x * y + z * w),     1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
                  2 * (x * z - y * w),     2 * (y * z + x * w),     1 - 2 * (x * x + y * y)};
    // S M S with S = diag(1, 1, -1)
    const float sg[3] = {1, 1, -1};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) R[i * 3 + j] = sg[i] * M[i * 3 + j] * sg[j];
    raw[0] = pr.x;
    raw[1] = pr.y;
    raw[2] = -pr.z;
    t[0] = pr.x * g_vr.worldScale;
    t[1] = pr.y * g_vr.worldScale + g_vr.seatUp;
    t[2] = -pr.z * g_vr.worldScale + g_vr.seatFwd;
}

// the eye poses for the frame after this one; the reference is the head's (between the eyes)
// the eyes' views at a time, as the runtime tells them (and a test run turns them, e2e.cpp); false: none
static bool vrViewsAt(XrTime when, XrView *views) {
    XrViewLocateInfo li = {XR_TYPE_VIEW_LOCATE_INFO};
    li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    li.displayTime = when;
    li.space = g_vr.space;
    XrViewState vs = {XR_TYPE_VIEW_STATE};
    views[0] = {XR_TYPE_VIEW}, views[1] = {XR_TYPE_VIEW};
    uint32_t n = 0;
    if (XR_FAILED(g_vr.LocateViews(g_vr.session, &li, &vs, 2, &n, views)) || n != 2 ||
        !(vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT)) {
        if (!e2eStill() || n != 2 || !(views[0].fov.angleRight > views[0].fov.angleLeft)) return false;
    }
    if (e2eStill())
        for (int e = 0; e < 2; ++e) views[e].pose = {{0, 0, 0, 1}, {(e ? 0.5f : -0.5f) * g_vr.ipd, 1.2f, 0}};
    const float deg = e2eYawNow(), down = e2ePitchNow();
    if (deg != 0 || down != 0) { // a test run turns the head (e2e.cpp): both eyes about the point between them
        const float a = -deg * 0.0174532925f;  // (about +y a positive angle turns to the left)
        const float n = -down * 0.0174532925f; // (about +x a positive angle looks up)
        XrQuaternionf q = qmul({0, sinf(a / 2), 0, cosf(a / 2)}, {sinf(n / 2), 0, 0, cosf(n / 2)});
        XrVector3f mid = {(views[0].pose.position.x + views[1].pose.position.x) / 2,
                          (views[0].pose.position.y + views[1].pose.position.y) / 2,
                          (views[0].pose.position.z + views[1].pose.position.z) / 2};
        for (int e = 0; e < 2; ++e) {
            XrVector3f &p = views[e].pose.position;
            XrVector3f d = qrot(q, {p.x - mid.x, p.y - mid.y, p.z - mid.z});
            p = {mid.x + d.x, mid.y + d.y, mid.z + d.z};
            views[e].pose.orientation = qmul(q, views[e].pose.orientation);
        }
    }
    return true;
}

static void vrLocate(XrTime when) {
    XrView views[2];
    if (!vrViewsAt(when, views)) {
        g_vrPoseOk[0] = g_vrPoseOk[1] = false;
        return;
    }
    if (g_vr.spaceChange && when >= g_vr.spaceChangeAt) g_vr.spaceChange = false, g_vr.recenter = true;
    if (!g_vr.haveRef || g_vr.recenter) {
        // the head between the eyes, looking where the left eye looks
        g_vr.ref.orientation = views[0].pose.orientation;
        g_vr.ref.position = {(views[0].pose.position.x + views[1].pose.position.x) / 2,
                             (views[0].pose.position.y + views[1].pose.position.y) / 2,
                             (views[0].pose.position.z + views[1].pose.position.z) / 2};
        logf("vr: %s - the game camera is the head's current pose; eye fov tangents L %.3f %.3f %.3f %.3f",
             g_vr.haveRef ? "recentred" : "reference set", tanf(views[0].fov.angleLeft), tanf(views[0].fov.angleRight),
             tanf(views[0].fov.angleUp), tanf(views[0].fov.angleDown));
        g_vr.haveRef = true;
        g_vr.recenter = false;
    }
    for (int e = 0; e < 2; ++e) {
        // symmetric per eye (the wider side of each axis): a screen-space HUD then lies in the same
        // direction for both eyes; the headset's own frusta are canted outwards and would double it
        float k = g_vr.fovScale;
        float tx = fmaxf(-tanf(views[e].fov.angleLeft), tanf(views[e].fov.angleRight)) * k;
        float ty = fmaxf(tanf(views[e].fov.angleUp), -tanf(views[e].fov.angleDown)) * k;
        g_vrFov[e][0] = -tx;
        g_vrFov[e][1] = tx;
        g_vrFov[e][2] = ty;
        g_vrFov[e][3] = -ty;
        g_vr.next[e] = views[e].pose;
        g_vr.rawFov[e] = views[e].fov;
        g_vr.nextOk[e] = true;
        vrPoseToGame(views[e].pose, g_vrR[e], g_vrT[e], g_vrRaw[e]);
        g_vrPoseOk[e] = true;
    }
    g_vrFovOk = true;
}

static XrPosef vrMenuRef();
// the head's place alone, between the eyes, from the seat's reference (where a menu's screen stands before)
static void vrMenuHead(XrTime when) {
    XrView v[2];
    if (!vrViewsAt(when, v)) return;
    const XrVector3f &a = v[0].pose.position, &b = v[1].pose.position;
    const float apart = (b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y) + (b.z - a.z) * (b.z - a.z);
    if (!(apart > 1e-4f)) return; // (both eyes in one point: the runtime tells no place)
    const XrPosef ref = vrMenuRef();
    const XrVector3f d = qrot(qconj(ref.orientation), XrVector3f{(a.x + b.x) * 0.5f - ref.position.x,
                                                                 (a.y + b.y) * 0.5f - ref.position.y,
                                                                 (a.z + b.z) * 0.5f - ref.position.z});
    g_vr.menuHead[0] = d.x, g_vr.menuHead[1] = d.y, g_vr.menuHead[2] = d.z;
    g_vr.menuHeadFrame = g_frame;
}

// the cockpit's values as changed by a hot key: into this cockpit's profile when it is known
// (it is "set by hand" from then on), else into [vr]
static void vrStoreValues(const MechValues &v) {
    if (!mechStore(v)) {
        std::wstring ini = g_dir + L"mw4vr.ini";
        wchar_t b[32];
        swprintf(b, 32, L"%.3f", v.cockpitScale);
        WritePrivateProfileStringW(L"vr", L"cockpit_scale", b, ini.c_str());
        swprintf(b, 32, L"%.2f", v.seatFwd);
        WritePrivateProfileStringW(L"vr", L"seat_forward_m", b, ini.c_str());
        swprintf(b, 32, L"%.2f", v.seatUp);
        WritePrivateProfileStringW(L"vr", L"seat_up_m", b, ini.c_str());
        swprintf(b, 32, L"%.2f", v.panelX);
        WritePrivateProfileStringW(L"vr", L"hud_panel_x_m", b, ini.c_str());
        swprintf(b, 32, L"%.2f", v.panelY);
        WritePrivateProfileStringW(L"vr", L"hud_panel_y_m", b, ini.c_str());
    }
    vrReadIni();
}
static inline MechValues vrValues() {
    return {g_vr.cockpitScale, g_vr.seatFwd, g_vr.seatUp, g_vr.panelX, g_vr.panelY, g_vr.hudNear, g_vr.hudPanelScale};
}

static ID3D11Texture2D *g_fadeStage;
static bool g_fadePending;
static unsigned g_fadeCopyFrame = ~0u;  // the frame whose HUD image waits to be read
static unsigned g_fadeKnownFrame = ~0u; // the frame the last answer came in; none lately: the HUD is not shown yet
static float g_fadeA;                   // the sheet's alpha, 0: none
bool g_fadeMenu;                        // the sheet is a paused battle's: its menu is up
unsigned g_sheetCleanFrame =
    ~0u;             // the frame whose HUD image holds the sheet and the menu alone (draws.cpp: hudSheetPost)
static int g_fadePt; // the point showing the sheet alone
// A battle's first pictures are held back until mw4hook's world is complete (core.h: mcHoldStep). Wholly dark:
// the eyes' images get a black picture. Coming up: the picture itself, under a black sheet shown like the game's
// own fade sheet - a few pixels of the HUD layer's image, written by us, over the whole view.
unsigned g_vrWorldFrame = ~0u;
static float g_holdA; // this frame: how dark (1 wholly, 0 not)
static ID3D11Texture2D *g_holdBlack;
enum { HOLD_PX = 8 };
static void vrHoldStep() {
    static McHold h;
    static int on = -1;
    if (on < 0) on = GetPrivateProfileIntW(L"vr", L"load_hold", 1, (g_dir + L"mw4vr.ini").c_str()) != 0;
    const int was = h.state;
    g_holdA = on ? mcHoldStep(h, !g_menuMode, g_vrWorldFrame == g_frame, (double)GetTickCount64()) : 0;
    if (was == MC_HOLD_DARK && h.state != MC_HOLD_DARK)
        logf("hold: the battle's picture was held back for %d frames - %s", h.n,
             h.state == MC_HOLD_SHOWN ? "the world was complete from the first one"
             : h.ok >= MC_HOLD_SETTLE ? "mw4hook's world is complete, the picture comes up"
                                      : "the world did not say it is complete, the picture comes up");
    if (g_holdA < 1 && g_holdBlack) g_holdBlack->Release(), g_holdBlack = nullptr;
}
// the black picture for an eye's image, made like the eye's own
static ID3D11Texture2D *vrHoldBlack(ID3D11DeviceContext *ctx, ID3D11Texture2D *like) {
    if (g_holdBlack || !like) return g_holdBlack;
    D3D11_TEXTURE2D_DESC d;
    like->GetDesc(&d);
    d.Usage = D3D11_USAGE_DEFAULT, d.BindFlags = D3D11_BIND_RENDER_TARGET, d.CPUAccessFlags = 0, d.MiscFlags = 0;
    ID3D11RenderTargetView *v = nullptr;
    if (FAILED(g_dev->CreateTexture2D(&d, nullptr, &g_holdBlack))) return g_holdBlack = nullptr;
    if (SUCCEEDED(g_dev->CreateRenderTargetView(g_holdBlack, nullptr, &v))) {
        const FLOAT black[4] = {0, 0, 0, 1};
        ctx->ClearRenderTargetView(v, black);
        v->Release();
    } else
        g_holdBlack->Release(), g_holdBlack = nullptr;
    return g_holdBlack;
}
// Esc was pressed a moment ago (asked once or more a frame). g_escOpens: no menu was up at that press - one comes
static bool g_escOpens;
static ULONGLONG g_escTick; // the last press, 0: none yet
static bool vrEscLately() {
    static unsigned esc = ~0u;
    static bool down;
    bool now = ((GetAsyncKeyState(VK_ESCAPE) | padGameKey(VK_ESCAPE)) & 0x8000) != 0;
    if (now) {
        if (!down) g_escOpens = !g_fadeMenu;
        esc = g_frame, g_escTick = GetTickCount64();
    }
    down = now;
    return esc != ~0u && g_frame - esc < 25;
}
// a menu's screen came while a paused battle's menu was up (or just gone: the sheet goes a moment before the
// screen comes), and the battle's first frame after it
static bool g_fadeKept;
static unsigned g_fadeKeptFrame;
static void fadeKeep() {
    static ULONGLONG menuTick;
    static bool wasScreen;
    const ULONGLONG now = GetTickCount64();
    if (g_fadeMenu) menuTick = now;
    if (g_menuMode && !wasScreen && menuTick && now - menuTick < 1000) g_fadeKept = true;
    if (g_menuMode) g_fadeKeptFrame = g_frame;
    wasScreen = g_menuMode;
}
static void fadeProbe(ID3D11DeviceContext *ctx, ID3D11Texture2D *hud) {
    D3D11_TEXTURE2D_DESC d;
    hud->GetDesc(&d);
    int f = (int)d.Format;
    if (d.SampleDesc.Count != 1 || !((f >= 27 && f <= 31) || (f >= 87 && f <= 88) || (f >= 90 && f <= 93))) return;
    if (!g_fadeStage) {
        D3D11_TEXTURE2D_DESC n = d;
        n.Width = 8, n.Height = 1, n.MipLevels = 1, n.ArraySize = 1;
        n.Usage = D3D11_USAGE_STAGING, n.BindFlags = 0, n.CPUAccessFlags = D3D11_CPU_ACCESS_READ, n.MiscFlags = 0;
        if (FAILED(g_dev->CreateTexture2D(&n, nullptr, &g_fadeStage)) || !g_fadeStage) return;
    }
    if (g_fadePending) { // the frame before's
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(ORIG(MechPFN_Map, ctx, VT_Ctx_Map)(ctx, g_fadeStage, 0, D3D11_MAP_READ,
                                                         D3D11_MAP_FLAG_DO_NOT_WAIT, &m)) &&
            m.pData) {
            int lo = 255, at = 0;
            for (int i = 0; i < 6; ++i) {
                int a = ((const uint8_t *)m.pData)[i * 4 + 3];
                if (a < lo) lo = a, at = i;
            }
            const uint8_t *px = (const uint8_t *)m.pData + at * 4;
            const bool bgr = f >= 87; // (B8G8R8A8 and its kin; the others are R8G8B8A8)
            int kind = mcSheet(lo, px[bgr ? 2 : 0], px[1], px[bgr ? 0 : 2]);
            ORIG(MechPFN_Unmap, ctx, VT_Ctx_Unmap)(ctx, g_fadeStage, 0);
            float a = kind == MC_SHEET_FADE ? lo / 255.0f : 0;
            // (a sheet of the map's haze colour is the menu's by the Esc that brought it; it fades in and out
            // by the clock, at any frame rate: a second and a half covers it)
            vrEscLately();
            const bool escLately = g_escTick && GetTickCount64() - g_escTick < 1500;
            // (The menu's own screens - its options - take the sheet away and bring it back without an Esc: the
            // menu that was up when such a screen came is still up after it.)
            const bool was = g_fadeMenu || (g_fadeKept && g_frame - g_fadeKeptFrame < 90);
            bool menu = mcSheetIsMenu(kind, was, g_escOpens, escLately) && g_vr.menuScale > 0;
            if (menu) g_fadeKept = false;
            { // (not off for a single frame without the sheet: the picture would jump to the HUD's parts and back)
                static int off;
                if (menu)
                    off = 0;
                else if (g_fadeMenu && ++off < 3)
                    menu = true;
            }
            if (g_frame - g_fadeCopyFrame <= 3 && (a > 0) != (g_fadeA > 0))
                logf("hud: the game's fade sheet %s (alpha %.2f, frame %u)", a > 0 ? "begins" : "is gone", a, g_frame);
            if (g_frame - g_fadeCopyFrame <= 3 && menu != g_fadeMenu)
                logf(menu
                         ? "hud: a paused battle's sheet (alpha %.2f, frame %u) - the HUD image as one flat "
                           "screen for its menu"
                         : "hud: the paused battle's sheet is gone (alpha %.2f, frame %u) - the HUD in its parts again",
                     lo / 255.0f, g_frame);
            if (g_frame - g_fadeCopyFrame <= 3) { // not an old battle's last picture
                g_fadeA = a, g_fadePt = at, g_fadeMenu = menu;
                g_fadeKnownFrame = g_frame;
            }
            g_fadePending = false;
        }
    }
    if (!g_fadePending) {
        for (int i = 0; i < 6; ++i) {
            UINT x = (UINT)(g_fadePts[i][0] * g_hudW), y = (UINT)(g_fadePts[i][1] * d.Height);
            D3D11_BOX b = {x, y, 0, x + 1, y + 1, 1};
            ctx->CopySubresourceRegion(g_fadeStage, 0, i, 0, 0, hud, 0, &b);
        }
        g_fadePending = true;
        g_fadeCopyFrame = g_frame;
    }
}

// A band right across the HUD's image (a hint of the game's: core.h, mcWideBand): three columns of the image are
// read back, a frame late and without waiting, like the sheet's points. And a fourth, through the lance list: how
// far down its open orders menu reaches (core.h, mcHangsTo). And a fifth, through the weapon list from the picture's
// top: how far down the list reaches (a mech has more weapons or fewer; mw5.h, mw5WeaponsDown).
static float g_wideBand[2];
static unsigned g_wideFrame = ~0u; // the frame the band was last found in
static void wideProbe(ID3D11DeviceContext *ctx, ID3D11Texture2D *hud) {
    static ID3D11Texture2D *stage;
    static UINT stageN, y0, n, H;
    static bool pending;
    static unsigned copyFrame;
    static std::vector<uint8_t> a[5];
    D3D11_TEXTURE2D_DESC d;
    hud->GetDesc(&d);
    int f = (int)d.Format;
    if (d.SampleDesc.Count != 1 || !((f >= 27 && f <= 31) || (f >= 87 && f <= 88) || (f >= 90 && f <= 93))) return;
    if (pending && stage) {
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(
                ORIG(MechPFN_Map, ctx, VT_Ctx_Map)(ctx, stage, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m)) &&
            m.pData) {
            for (int c = 0; c < 5; ++c) {
                a[c].resize(n);
                for (UINT i = 0; i < n; ++i) a[c][i] = ((const uint8_t *)m.pData)[(size_t)i * m.RowPitch + c * 4 + 3];
            }
            ORIG(MechPFN_Unmap, ctx, VT_Ctx_Unmap)(ctx, stage, 0);
            if (g_frame - copyFrame <= 3 && H) { // the lance orders' menu: from the list's part down
                float lu, lv;
                mw5LanceColumn(&lu, &lv);
                const int from = (int)(lv * H) - (int)y0, to = mcHangsTo(a[3].data(), (int)n, from, (int)(H / 100));
                static bool was, wasOther;
                const bool now = from >= 0 && to > from;
                const float down = now ? ((float)(y0 + to) + 2) / H : 0;
                // (what stands below the menu, or below the part without one: not the menu's)
                const bool other = mcColumnHolds(a[3].data(), (int)n, to, (int)(mw5LanceHoldTo() * H) - (int)y0);
                if (now != was) {
                    if (now)
                        logf("hud: frame %u: the lance orders' menu reaches below the list's part, down to %.3f - the "
                             "part is as long as the menu",
                             g_frame, down);
                    else
                        logf("hud: frame %u: the lance orders' menu is gone", g_frame);
                }
                if (other != wasOther)
                    logf("hud: frame %u: below the lance list %s", g_frame,
                         other ? "stands something else - the far HUD shows those rows" : "nothing else stands now");
                was = now, wasOther = other;
                mw5LanceDown(down, other);
                // the weapon list: the fifth column holds the picture's rows from its top (not from y0)
                const int end = mcHangsTo(a[4].data(), (int)n, 0, (int)(H / 100));
                mw5WeaponsDown(end > 0 ? ((float)end + 2) / H : 0);
            }
            int r0, r1;
            if (g_frame - copyFrame <= 3 && H && mcWideBand(a[0].data(), a[1].data(), a[2].data(), (int)n, &r0, &r1)) {
                if (g_wideFrame == ~0u || g_frame - g_wideFrame > 3)
                    logf("hud: a band right across the picture (rows %u..%u of %u, frame %u) - shown in one piece, far",
                         y0 + r0, y0 + r1, H, g_frame);
                g_wideBand[0] = ((float)(y0 + r0) - 2) / H, g_wideBand[1] = ((float)(y0 + r1) + 2) / H;
                g_wideFrame = g_frame;
            }
            pending = false;
        }
    }
    if (pending) return;
    const UINT top = (UINT)(g_vr.hudTop * d.Height), bottom = min((UINT)(g_vr.hudBottom * d.Height), d.Height);
    if (bottom <= top + 16 || !g_hudW) return;
    if (!stage || stageN != bottom - top) {
        if (stage) stage->Release();
        stage = nullptr;
        D3D11_TEXTURE2D_DESC s = d;
        s.Width = 5, s.Height = stageN = bottom - top, s.MipLevels = 1, s.ArraySize = 1;
        s.Usage = D3D11_USAGE_STAGING, s.BindFlags = 0, s.CPUAccessFlags = D3D11_CPU_ACCESS_READ, s.MiscFlags = 0;
        if (FAILED(g_dev->CreateTexture2D(&s, nullptr, &stage)) || !stage) return;
    }
    float lu, lv;
    mw5LanceColumn(&lu, &lv);
    const float us[4] = {g_vr.hudLeft, 0.5f * (g_vr.hudLeft + g_vr.hudRight), g_vr.hudRight, lu};
    for (UINT c = 0; c < 4; ++c) {
        UINT x = min((UINT)(us[c] * g_hudW), d.Width - 1);
        D3D11_BOX b = {x, top, 0, x + 1, bottom, 1};
        ctx->CopySubresourceRegion(stage, 0, c, 0, 0, hud, 0, &b);
    }
    {
        UINT x = min((UINT)(mw5WeaponsColumn() * g_hudW), d.Width - 1);
        D3D11_BOX b = {x, 0, 0, x + 1, bottom - top, 1};
        ctx->CopySubresourceRegion(stage, 0, 4, 0, 0, hud, 0, &b);
    }
    y0 = top, n = bottom - top, H = d.Height;
    pending = true, copyFrame = g_frame;
}

static void turnNextSet(bool own = false);
static void turnMaskCopy(ID3D11DeviceContext *ctx, int e, uint32_t set);
static void turnForget(XrSwapchain sc); // (world_turn: no layer of the thread's shows this swap chain any more)
static XrSwapchain g_crossSc = XR_NULL_HANDLE;
static std::vector<XrSwapchainImageD3D11KHR> g_crossImg;
static UINT g_crossW, g_crossH, g_crossX, g_crossY;
static bool g_crossShown; // the HUD's image shown now has the part emptied
static bool vrCrossImage(ID3D11DeviceContext *ctx, ID3D11Texture2D *dst, ID3D11Texture2D *src, UINT dstW, UINT dstH) {
    const float *cr = g_vr.cross;
    if (g_vr.crossScale > 0.995f || !g_hudW || !g_hudH || !(cr[2] > cr[0] && cr[3] > cr[1])) return false;
    UINT x0 = (UINT)(cr[0] * g_hudW), y0 = (UINT)(cr[1] * g_hudH), x1 = (UINT)(cr[2] * g_hudW),
         y1 = (UINT)(cr[3] * g_hudH);
    if (x1 > dstW || y1 > dstH || x1 < x0 + 16 || y1 < y0 + 16) return false;
    if (g_hudCamFrame == g_frame)
        for (int i = 0; i < g_hudCamN; ++i) {
            const HudCamRect &r = g_hudCams[i];
            if ((UINT)r.x < x1 && (UINT)(r.x + r.w) > x0 && (UINT)r.y < y1 && (UINT)(r.y + r.h) > y0) return false;
        }
    static ID3D11Texture2D *empty, *partTex; // partTex: the part, readable by a shader (cross.cpp)
    static ID3D11ShaderResourceView *partSrv;
    static DXGI_FORMAT fmt;
    static bool failed;
    D3D11_TEXTURE2D_DESC sd, dd;
    src->GetDesc(&sd);
    dst->GetDesc(&dd);
    if (sd.SampleDesc.Count != 1) return false;
    UINT w = x1 - x0, h = y1 - y0;
    if (g_crossSc == XR_NULL_HANDLE || w != g_crossW || h != g_crossH || fmt != sd.Format) {
        if (failed && w == g_crossW && h == g_crossH && fmt == sd.Format) return false;
        if (empty) empty->Release();
        if (partSrv) partSrv->Release();
        if (partTex) partTex->Release();
        empty = nullptr, partSrv = nullptr, partTex = nullptr;
        turnForget(g_crossSc), recForget(g_crossSc);
        if (g_crossSc != XR_NULL_HANDLE && g_vr.DestroySwapchain) g_vr.DestroySwapchain(g_crossSc);
        g_crossSc = XR_NULL_HANDLE;
        g_crossW = w, g_crossH = h, fmt = sd.Format;
        XrSwapchainCreateInfo ci = {XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        ci.format = g_vr.hudFormat; // as the HUD layer's
        ci.sampleCount = 1, ci.width = w, ci.height = h, ci.faceCount = 1, ci.arraySize = 1, ci.mipCount = 1;
        bool ok = XR_SUCCEEDED(g_vr.CreateSwapchain(g_vr.session, &ci, &g_crossSc));
        uint32_t ni = 0;
        if (ok) ok = XR_SUCCEEDED(g_vr.EnumerateSwapchainImages(g_crossSc, 0, &ni, nullptr)) && ni > 0;
        if (ok) {
            g_crossImg.assign(ni, {XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
            ok = XR_SUCCEEDED(
                g_vr.EnumerateSwapchainImages(g_crossSc, ni, &ni, (XrSwapchainImageBaseHeader *)g_crossImg.data()));
        }
        if (ok && s_tdDev) ok = turnChain(g_crossSc, g_crossImg);
        if (ok) {
            std::vector<uint8_t> zero((size_t)w * h * 4);
            D3D11_SUBRESOURCE_DATA init = {zero.data(), w * 4, 0};
            D3D11_TEXTURE2D_DESC d = {};
            d.Width = w, d.Height = h, d.MipLevels = 1, d.ArraySize = 1, d.Format = fmt, d.SampleDesc.Count = 1;
            d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            ok = SUCCEEDED(g_dev->CreateTexture2D(&d, &init, &empty));
            // (without these two the whole part goes into the cross-hair's image, a target's mark with it)
            if (ok && SUCCEEDED(g_dev->CreateTexture2D(&d, nullptr, &partTex)) && partTex &&
                FAILED(g_dev->CreateShaderResourceView(partTex, nullptr, &partSrv)))
                partSrv = nullptr;
        }
        failed = !ok;
        if (failed) {
            turnForget(g_crossSc), recForget(g_crossSc);
            if (g_crossSc != XR_NULL_HANDLE && g_vr.DestroySwapchain) g_vr.DestroySwapchain(g_crossSc);
            g_crossSc = XR_NULL_HANDLE;
            logf("hud: the cross-hair stays at full size - no image for its own layer (%ux%u, format %d)", w, h,
                 (int)fmt);
            return false;
        }
        logf("hud: the cross-hair at %.2f of its size, as a layer of its own (its part %ux%u, format %d)",
             g_vr.crossScale, w, h, (int)fmt);
    }
    uint32_t idx = 0;
    XrSwapchainImageAcquireInfo ai = {XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    if (XR_FAILED(vrAcquire(g_crossSc, &ai, &idx))) return false;
    XrSwapchainImageWaitInfo wi = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wi.timeout = XR_INFINITE_DURATION;
    vrWaitImage(g_crossSc, &wi);
    D3D11_BOX part = {x0, y0, 0, x1, y1, 1};
    bool split = false;
    if (partSrv) { // by colour: the cross-hair into its image, a target's mark stays in the HUD's
        ctx->CopySubresourceRegion(partTex, 0, 0, 0, 0, src, 0, &part);
        split = crossSplit(ctx, partSrv, g_crossImg[idx].texture, dst, x0, y0, w, h, (DXGI_FORMAT)g_vr.hudFormat);
    }
    if (!split) {
        ctx->CopySubresourceRegion(g_crossImg[idx].texture, 0, 0, 0, 0, src, 0, &part);
        ctx->CopySubresourceRegion(dst, 0, x0, y0, 0, empty, 0, nullptr);
    }
    recImage(g_crossSc, ctx, g_crossImg[idx].texture, false); // (for a video, rec.cpp: while a picture is due)
    XrSwapchainImageReleaseInfo ri = {XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    vrRelease(g_crossSc, &ri);
    g_crossX = x0, g_crossY = y0;
    return true;
}

// ---- frame pacing ----
// Every frame goes to the headset when the game has it. Where the game is slower than the headset's rate, the
// runtime shows each frame for one period or for two, unevenly (1-1-2-1-2...), and the world jerks as the mech
// turns. At half rate (core.h, mcPaceStep) each frame stands two periods: the mod waits until two periods after
// the last xrEndFrame (core.h, mcPaceDue: Virtual Desktop's xrWaitFrame does not keep to its display's periods -
// at 72 Hz its display times came 20 to 26 ms apart, on no grid). And where a runtime's display time is still
// one period after the last frame's, the frame is begun and never ended (the next xrBeginFrame discards it: the
// runtime keeps showing the last frame) and the next period is waited for.
// Whether a frame was late is measured by the time between two xrEndFrame, the runtime's times not trusted.
// What a frame costs is the longer of the processor's work (the waits not counted) and the graphics card's
// (timestamps from the end of the wait to the next Present): at half rate a game held back by the graphics card
// has the card free while it waits, its Present no longer waits - the processor's work alone looked small enough
// for the full rate (7 to 11 ms of a 24 ms frame), and half rate went off and on every second or two.
// [vr] half_rate=1 turns it on; off by default: a game a little under the rate (68 of 72 a second) was halved
// to 36, and every edge doubled as the mech turned. (The measurement below runs either way.)
// [debug] level=1: every 10 s a line "pace:" in the log - the periods each frame stood, the time between two
// xrEndFrame, the work of a frame and the last frames' periods in a row.
static McPace s_pace;
static XrTime s_paceLast;      // the display time of the last submitted frame (0: none)
static LONGLONG s_paceWaitEnd; // when the last frame's wait for the headset ended (perfNow)
static LONGLONG s_paceEndAt;   // when the last xrEndFrame was called
static double s_paceWork;      // ms: this frame's work, the waits for the headset not counted
static bool s_paceHeld;        // this frame was made to wait one more period (half rate)
static XrDuration s_pacePeriod; // ns: the display period the runtime told last
static LONGLONG s_paceOwn;      // the mod's work of the last frame between its wait and xrEndFrame (ticks)
static double s_paceSlept;      // ms: how long this frame was kept back (half rate)
static double s_paceGpu;        // ms: the graphics card's time of the newest frame measured (0: none)
struct PaceStats {
    LONGLONG t0;        // the window began (perfNow)
    unsigned frames, half, held;
    double slept; // ms, all frames together
    double gpuSum, gpuMax;
    unsigned gpuN;
    unsigned stood[6];  // periods between two xrEndFrame, rounded: 0, 1, 2, 3, 4, 5 or more
    unsigned endMs[21]; // the time between two xrEndFrame: 2 ms each, the last one 40 ms or more
    unsigned dispMs[21]; // the time between two frames' display times, the same way (is the period the runtime
                         // tells the one its times step by?)
    double workSum, workMax;
    char row[60]; // the last frames' periods, a ring
    unsigned rowN;
    XrDuration period;
};
static PaceStats s_ps;

static void paceReset() {
    s_pace = {};
    s_paceLast = 0, s_paceWaitEnd = 0, s_paceEndAt = 0;
}

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
// waits until perfNow() reaches t: a timer for the most of it, the last half millisecond by looking
static void paceSleepUntil(LONGLONG t) {
    static HANDLE timer = [] {
        HANDLE h = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        return h ? h : CreateWaitableTimerW(nullptr, TRUE, nullptr); // (a Windows before 10 1803)
    }();
    const LONGLONG f = perfFreq();
    LONGLONG left = t - perfNow();
    if (left > f / 1000 && timer) {
        LARGE_INTEGER due;
        due.QuadPart = -(LONGLONG)((double)(left - f / 2000) * 1e7 / f); // 100 ns, relative
        if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, 100);
    }
    while (perfNow() < t) YieldProcessor();
}

// The graphics card's time of a frame: a timestamp when the wait for the headset has ended (A) and one when the
// game presents its next frame (B), inside a disjoint query (the timestamps' frequency). Four frames in turn: a
// frame's results are read three frames later, without waiting for them.
struct PaceGpu {
    ID3D11Query *dis, *a, *b;
    bool open; // A was written and B not yet
    bool used; // A and B written, not read yet
};
static PaceGpu s_pg[4];
static unsigned s_pgN; // frames marked
static bool s_pgFailed;

static bool paceGpuMake() {
    if (s_pgFailed || !g_dev) return false;
    if (s_pg[0].dis) return true;
    for (PaceGpu &g : s_pg) {
        D3D11_QUERY_DESC d = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
        D3D11_QUERY_DESC t = {D3D11_QUERY_TIMESTAMP, 0};
        if (FAILED(g_dev->CreateQuery(&d, &g.dis)) || FAILED(g_dev->CreateQuery(&t, &g.a)) ||
            FAILED(g_dev->CreateQuery(&t, &g.b))) {
            s_pgFailed = true;
            logf("vr: no timestamps on the graphics card - half rate judges by the processor alone");
            return false;
        }
    }
    return true;
}

// before the wait: B for the frame now presented, and a frame three back read
static void paceGpuEnd(ID3D11DeviceContext *ctx) {
    PaceGpu &g = s_pg[s_pgN % 4];
    if (g.open) {
        ctx->End(g.b);
        ctx->End(g.dis);
        g.open = false, g.used = true;
    }
    PaceGpu &r = s_pg[(s_pgN + 2) % 4]; // (the next but one to be marked: three frames old)
    if (r.used) {
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj;
        UINT64 a, b;
        if (ctx->GetData(r.dis, &dj, sizeof dj, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
            ctx->GetData(r.a, &a, sizeof a, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
            ctx->GetData(r.b, &b, sizeof b, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK) {
            r.used = false;
            if (!dj.Disjoint && dj.Frequency && b >= a) s_paceGpu = (double)(b - a) * 1000 / dj.Frequency;
        }
    }
}

// after the wait: A for the frame the game makes now
static void paceGpuBegin(ID3D11DeviceContext *ctx) {
    PaceGpu &g = s_pg[++s_pgN % 4];
    if (g.used) return; // (not read in three frames: this round goes without)
    ctx->Begin(g.dis);
    ctx->End(g.a);
    g.open = true;
}

static XrResult paceWait(XrFrameState &fs) {
    ID3D11DeviceContext *ctx = nullptr;
    if (paceGpuMake()) g_dev->GetImmediateContext(&ctx);
    if (ctx) paceGpuEnd(ctx);
    LONGLONG t = perfNow();
    s_paceWork = s_paceWaitEnd ? (double)(t - s_paceWaitEnd) * 1000 / perfFreq() : 0;
    s_paceHeld = false;
    s_paceSlept = 0;
    if (s_pace.half && s_paceEndAt && s_pacePeriod > 0) {
        const LONGLONG f = perfFreq(), per = (LONGLONG)((double)s_pacePeriod * f / 1e9);
        LONGLONG due = mcPaceDue(s_paceEndAt, per, s_paceOwn);
        if (due > t && due - t < 2 * per) { // (more: something is off - not kept back)
            paceSleepUntil(due);
            s_paceSlept = (double)(perfNow() - t) * 1000 / f;
        }
    }
    XrResult r = g_vr.WaitFrame(g_vr.session, nullptr, &fs);
    if (XR_SUCCEEDED(r) && s_pace.half && s_paceLast && fs.predictedDisplayPeriod > 0 &&
        mcPaceStand(fs.predictedDisplayTime - s_paceLast, fs.predictedDisplayPeriod) < 2) {
        // early at half rate: this period goes without a new frame
        if (XR_SUCCEEDED(g_vr.BeginFrame(g_vr.session, nullptr))) {
            r = g_vr.WaitFrame(g_vr.session, nullptr, &fs);
            s_paceHeld = true;
        }
    }
    s_paceWaitEnd = perfNow();
    if (ctx) {
        paceGpuBegin(ctx);
        ctx->Release();
    }
    return r;
}

// counts in 2 ms classes, the last one 40 ms or more, as text: "20-22:35 22-24:199 ..."
static void paceBuckets(const unsigned *c, char *out, size_t size) {
    size_t k = 0;
    out[0] = 0;
    for (int i = 0; i < 21 && k < size; ++i)
        if (c[i]) {
            int w = i < 20 ? snprintf(out + k, size - k, "%d-%d:%u ", i * 2, i * 2 + 2, c[i])
                           : snprintf(out + k, size - k, "40+:%u", c[i]);
            if (w < 0) break;
            k += (size_t)w;
        }
}

static void paceLog() {
    PaceStats &s = s_ps;
    double secs = (double)(perfNow() - s.t0) / perfFreq(), per = s.period / 1e6;
    char st[96], em[256], dm[256], row[61];
    snprintf(st, sizeof st, "0:%u 1:%u 2:%u 3:%u 4:%u 5+:%u", s.stood[0], s.stood[1], s.stood[2], s.stood[3],
             s.stood[4], s.stood[5]);
    paceBuckets(s.endMs, em, sizeof em);
    paceBuckets(s.dispMs, dm, sizeof dm);
    unsigned n = s.rowN < 60 ? s.rowN : 60;
    for (unsigned i = 0; i < n; ++i) row[i] = s.row[(s.rowN - n + i) % 60]; // oldest first
    row[n] = 0;
    logf("pace: %.1f s, period %.2f ms (%.1f Hz), %u frames (%.1f a second), at half rate %u, held %u, kept back %.1f ms a frame; "
         "stood %s; "
         "between xrEndFrame ms %s; between display times ms %s; work ms avg %.1f max %.1f; graphics card ms avg %.1f max %.1f; last %s",
         secs, per, per > 0 ? 1000 / per : 0, s.frames, secs > 0 ? s.frames / secs : 0, s.half, s.held,
         s.frames ? s.slept / s.frames : 0, st, em, dm,
         s.frames ? s.workSum / s.frames : 0, s.workMax, s.gpuN ? s.gpuSum / s.gpuN : 0, s.gpuMax, row);
    XrDuration keep = s.period;
    s = {};
    s.period = keep;
    s.t0 = perfNow();
}

// after xrEndFrame of a frame with layers: its display time and period
static void paceEnded(const XrFrameState &fs) {
    LONGLONG now = perfNow();
    // the time since the last xrEndFrame, by the clock, and in periods
    double gapMs = s_paceEndAt ? (double)(now - s_paceEndAt) * 1000 / perfFreq() : -1;
    int stand = gapMs >= 0 ? mcPaceStand((long long)(gapMs * 1e6), fs.predictedDisplayPeriod) : -1;
    s_pacePeriod = fs.predictedDisplayPeriod;
    s_paceOwn = now - s_paceWaitEnd;
    double perMs = fs.predictedDisplayPeriod / 1e6;
    bool was = s_pace.half;
    const double cost = s_paceWork > s_paceGpu ? s_paceWork : s_paceGpu; // (the longer of the two)
    if (gapMs >= 0 && g_vr.halfRate) mcPaceStep(s_pace, gapMs, cost, perMs);
    if (!g_vr.halfRate) s_pace = {};
    if (s_pace.half != was) {
        static unsigned n;
        if (g_dbg || ++n <= 8)
            logf("vr: half rate %s (a frame: processor %.1f ms, graphics card %.1f ms; period %.2f ms)",
                 s_pace.half ? "on" : "off", s_paceWork, s_paceGpu, perMs);
    }
    if (g_dbg) {
        PaceStats &s = s_ps;
        if (!s.t0) s.t0 = now;
        if (s.period != fs.predictedDisplayPeriod) {
            if (s.period) logf("pace: the display period is %.2f ms now", perMs);
            s.period = fs.predictedDisplayPeriod;
        }
        ++s.frames;
        if (s_pace.half) ++s.half;
        if (s_paceHeld) ++s.held;
        s.slept += s_paceSlept;
        if (s_paceGpu > 0) {
            s.gpuSum += s_paceGpu, ++s.gpuN;
            if (s_paceGpu > s.gpuMax) s.gpuMax = s_paceGpu;
        }
        if (stand >= 0) {
            ++s.stood[stand < 5 ? stand : 5];
            s.row[s.rowN++ % 60] = (char)('0' + (stand < 9 ? stand : 9));
        }
        if (s_paceLast) {
            double ms = (fs.predictedDisplayTime - s_paceLast) / 1e6;
            if (ms >= 0) ++s.dispMs[ms < 40 ? (int)(ms / 2) : 20];
        }
        if (s_paceEndAt) {
            double ms = (double)(now - s_paceEndAt) * 1000 / perfFreq();
            ++s.endMs[ms < 40 ? (int)(ms / 2) : 20];
        }
        s.workSum += s_paceWork;
        if (s_paceWork > s.workMax) s.workMax = s_paceWork;
        if (now - s.t0 >= 10 * perfFreq()) paceLog();
    }
    s_paceLast = fs.predictedDisplayTime;
    s_paceEndAt = now;
}

// ---- the world turned on between the game's frames ([vr] world_turn=1) ----
// Below the headset's rate every picture of the game stands two display periods or more, and while the mech turns
// the eye, which follows the world, sees each edge twice. The runtime turns a picture on by itself for the head's
// movement alone. So with world_turn a thread of the mod's own hands the frames to the runtime, one every display
// period (xrWaitFrame, xrBeginFrame, xrEndFrame), and the game's thread only fills the images and tells the
// layers at its Present. For every period the thread draws the eyes' pictures anew ("the turned picture" below):
// the world turned on about the reference pose by what the mech has turned since the picture was drawn - the turn
// between the game's last two frames, carried on by the time (core.h: mcTurnQuat, mcQuatPow, mcTurnFactor) - and
// shifted by its distance as the mech walks; the cockpit, told by a mask (mask.cpp), with its own step alone.
// From the mech's seat only. The HUD's layers stand as they are.
// One lock: the game's thread holds it while it fills the images and tells the layers, the thread from
// xrBeginFrame to xrEndFrame - the runtime never sees half of a frame. Read at the start.
struct TurnSet {
    XrCompositionLayerProjection proj;
    XrCompositionLayerProjectionView pv[2];
    XrCompositionLayerQuad quad[40];
    const XrCompositionLayerBaseHeader *layers[40];
    int8_t at[40]; // what layers[i] is: -1 the projection, else the quad of this number
    uint32_t nl;
    bool hasProj;
    XrPosef pose[2]; // the eyes' poses as the picture was drawn
    bool cockpit;    // the pictures have their masks (mask.cpp): the cockpit is not turned with the world
    bool sway;       // the cockpit's step against the camera between the last two frames is known
    bool walk;       // the camera's way between the last two frames is known
    float way[3];    // that way, in the newer frame's view axes (core.h: mcCamWay), the world's units
    float swayQ[4];  // that step, as a turn about the pilot's eye (sway.cpp; the runtime's view axes)
    bool arms;       // the mech's arms' swing between the last two frames is known (arms.cpp, mask.h)
    float armStep;   // how far the right arm went ahead in it (m; the left arm as far back)
    float armAxis[2][3]; // the way the arms swing along, in each eye's axes (the runtime's: z back)
    bool turn;       // the mech's turn between the last two frames is known
    float step[4];   // that turn (core.h: mcTurnQuat)
    double dtMs;     // the time between the two frames
    bool timed;      // ... is known for this frame
    bool moves;      // what moves in the pictures is told with its own way (mask.h, g_maskMv)
    bool box;        // the box on a target is a picture of its own, laid over the eyes' pictures (markDraw)
    float boxRows[2][12];
    LONGLONG t;      // when the game began the frame of this picture (perfNow)
    XrPosef ref;     // the reference pose the picture is turned about
    unsigned shown;  // display periods this picture has been handed over for
    unsigned frame;  // the game's frame (g_frame)
};
struct TurnStats {
    LONGLONG t0, lastEnd;
    unsigned frames, submits, turned;
    unsigned moved; // periods in which what moves was carried on by its own way
    unsigned masked; // frames of the game with the cockpit's mask
    // the cockpit's step against the camera from a frame to the next (sway.cpp): its turn in degrees, its way in
    // millimetres at the pilot's scale
    unsigned swayN;
    unsigned wayN, wayCut; // frames with the camera's way known; of them, taken for a cut
    double waySum, wayMax; // that way a frame, in the world's units
    double swayDeg, swayDegMax, swayMm, swayMmMax;
    unsigned notReady; // periods in which the graphics card was not done with the game's latest frame
    unsigned dropped;  // frames of the game that another took the place of before they were shown
    unsigned shown[6];  // the periods a picture was shown: 0, 1, 2, 3, 4, 5 or more
    unsigned endMs[21]; // the time between two xrEndFrame of the thread: 2 ms each, the last one 40 ms or more
    double degSum, degMax; // the angle a picture was turned on by, a period
    // where the thread's time goes, ms: in xrWaitFrame, waiting for the lock, in xrBeginFrame, in xrEndFrame
    double waitSum, waitMax, lockSum, lockMax, beginSum, beginMax, endSum, endMax;
};
static const float TURN_COCKPIT_M = 0.7f; // the distance of the cockpit's instruments from the pilot's eye
static TurnSet s_turn;          // what the thread hands over (under the lock)
// The game's frames whose textures the graphics card is not done with yet, the oldest first (under the lock).
// The graphics card is about a frame behind the game: a thread that waited for the newest frame alone never saw
// one done before the next took its place. Two wait at most; a third takes the place of the second (and fills
// the same textures again), so the first always gets through.
struct TurnFrame {
    TurnSet set;
    int tex;        // the set of textures it filled
    bool done;      // the graphics card is done with them (seen by the game's thread, which waits for it)
    UINT64 fence;   // ... or told by the fence reaching this value
    unsigned wrote; // the swap chains it filled (bits, places in s_tc)
};
static TurnFrame s_pq[2];
static int s_pqN;
static bool s_tover;       // the frame in the making fills the textures of the newest frame in waiting again
static int s_tlive = -1;   // the set whose textures were copied to the runtime's images last
static TurnStats s_turnStats;   // (under the lock)
static XrFrameState s_turnFs;   // the thread's latest frame state (under the lock)
static double s_turnLag;        // ms from a frame's beginning to its first period, smoothed (under the lock)
static volatile LONG s_turnSubmits;
static HANDLE s_turnTick;      // set after every frame of the thread
static LONGLONG s_turnFrameT0; // when the game began the frame it presents next (the end of the last Present)

// after a set was copied or layers taken out: its pointers
static void turnFix(TurnSet &s) {
    s.proj.views = s.pv;
    for (uint32_t i = 0; i < s.nl; ++i)
        s.layers[i] = s.at[i] < 0 ? (const XrCompositionLayerBaseHeader *)&s.proj
                                  : (const XrCompositionLayerBaseHeader *)&s.quad[s.at[i]];
}

// under the lock, before a swap chain goes: no layer shows it any more, its textures go
static void turnForget(XrSwapchain sc) {
    if (!s_tdDev || sc == XR_NULL_HANDLE) return;
    for (TurnSet *s : {&s_turn, &s_pq[0].set, &s_pq[1].set}) {
        uint32_t n = 0;
        for (uint32_t i = 0; i < s->nl; ++i) {
            bool uses = s->at[i] < 0 ? (s->pv[0].subImage.swapchain == sc || s->pv[1].subImage.swapchain == sc)
                                     : s->quad[s->at[i]].subImage.swapchain == sc;
            if (uses) {
                if (s->at[i] < 0) s->hasProj = false;
                continue;
            }
            s->at[n++] = s->at[i];
        }
        s->nl = n;
        turnFix(*s);
    }
    TurnChain *c = turnChainOf(sc);
    if (c)
        for (TurnFrame &f : s_pq) f.wrote &= ~(1u << (c - s_tc));
    turnChainDrop(sc);
}

// ---- how well the turn fits ([debug] level=1, in the "turn:" line) ----
// A picture handed over at a time T stands for the world as it was at T less the lag. Where the mech really was
// then is known a frame or two later: between the two frames of the game about that time. What is left between
// that and the turn the thread gave the picture is what the eye sees as a doubled edge - not the amount itself (a
// steady one is only a small delay) but its change from one display period to the next. Reckoned for the picture
// as it was shown and, to compare, as it would have been without the turn. Small turns: their vectors add.
struct JudgeFrame {
    unsigned n;    // the game's frame
    LONGLONG t;    // when the game began it
    float base[12];
};
struct JudgeShown {
    unsigned n;  // the frame whose picture it was
    LONGLONG at; // the time the picture stands for (the time handed over, less the lag)
    float f;     // how far it was turned on, in parts of its frame's step
};
static JudgeFrame s_jf[32];
static unsigned s_jfN;
static JudgeShown s_js[256];
static unsigned s_jsN, s_jsDone;
static bool s_jPrevOk;
static float s_jPrev[2][3]; // what was left a period before: with the turn, without
struct JudgeStats {
    unsigned n;
    double sum[2], mx[2]; // the change of what is left, a period, in degrees: with the turn, without
};
static JudgeStats s_jStats;

static const float *s_turnA = g_camA; // the view's axes in the camera's own coordinates (turnPublish)
static const JudgeFrame *judgeFrame(unsigned n) {
    for (unsigned i = 0; i < 32 && i < s_jfN; ++i) {
        const JudgeFrame &f = s_jf[(s_jfN - 1 - i) % 32];
        if (f.n == n) return &f;
    }
    return nullptr;
}

// the thread, under the lock: a picture handed over
static void judgeShown(unsigned n, LONGLONG at, float f) { s_js[s_jsN++ % 256] = {n, at, f}; }

// the game's thread, under the lock: a frame that could be turned (or one that could not: base = nullptr)
static void judgeFrameIn(unsigned n, LONGLONG t, const float *base) {
    if (!base) {
        s_jfN = 0, s_jPrevOk = false;
        s_jsDone = s_jsN;
        return;
    }
    JudgeFrame &nf = s_jf[s_jfN++ % 32];
    nf.n = n, nf.t = t;
    memcpy(nf.base, base, sizeof nf.base);
    if (s_jsN - s_jsDone > 256) s_jsDone = s_jsN - 256, s_jPrevOk = false;
    // the pictures whose time lies before this frame's beginning: the frames about that time are known now
    for (; s_jsDone != s_jsN; ++s_jsDone) {
        const JudgeShown &sh = s_js[s_jsDone % 256];
        if (sh.at > t) break;
        const JudgeFrame *k = judgeFrame(sh.n), *k0 = judgeFrame(sh.n - 1), *a = nullptr, *b = nullptr;
        for (unsigned i = 0; i + 1 < 32 && i + 1 < s_jfN; ++i) {
            const JudgeFrame &hi = s_jf[(s_jfN - 1 - i) % 32], &lo = s_jf[(s_jfN - 2 - i) % 32];
            if (lo.n + 1 == hi.n && lo.t <= sh.at && sh.at <= hi.t && hi.t > lo.t) a = &lo, b = &hi;
        }
        if (!k || !k0 || !a || !b) {
            s_jPrevOk = false;
            continue;
        }
        float q[4], step[3], toA[3], ab[3], left[2][3];
        mcTurnQuat(k->base, k0->base, s_turnA, q);
        mcQuatRotVec(q, step); // the turn the thread carried on
        mcTurnQuat(a->base, k->base, s_turnA, q);
        mcQuatRotVec(q, toA);
        mcTurnQuat(b->base, a->base, s_turnA, q);
        mcQuatRotVec(q, ab);
        const float u = (float)((double)(sh.at - a->t) / (double)(b->t - a->t));
        for (int i = 0; i < 3; ++i) {
            const float truth = toA[i] + u * ab[i]; // from the picture's frame to where the mech was
            left[0][i] = truth - sh.f * step[i], left[1][i] = truth;
        }
        if (s_jPrevOk) {
            ++s_jStats.n;
            for (int w = 0; w < 2; ++w) {
                const float d[3] = {left[w][0] - s_jPrev[w][0], left[w][1] - s_jPrev[w][1],
                                    left[w][2] - s_jPrev[w][2]};
                const double l = sqrt((double)mcDot3(d, d));
                s_jStats.sum[w] += l;
                if (l > s_jStats.mx[w]) s_jStats.mx[w] = l;
            }
        }
        memcpy(s_jPrev, left, sizeof s_jPrev);
        s_jPrevOk = true;
    }
}

// the thread, under the lock: a swap chain's picture (the set given) into a new image of the runtime's
static void turnCommit(TurnChain &c, int set) {
    uint32_t idx = 0;
    XrSwapchainImageAcquireInfo ai = {XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    XrSwapchainImageWaitInfo wi = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wi.timeout = XR_INFINITE_DURATION;
    XrSwapchainImageReleaseInfo ri = {XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    if (XR_FAILED(g_vr.AcquireSwapchainImage(c.sc, &ai, &idx))) return;
    g_vr.WaitSwapchainImage(c.sc, &wi);
    if (idx < c.real.size()) s_tdCtx->CopyResource(c.real[idx], c.open[set]);
    g_vr.ReleaseSwapchainImage(c.sc, &ri);
    c.last = set;
}

// ---- the turned picture, drawn by the thread ----
// One triangle over each eye's image, every display period, that looks up each pixel in the game's picture where
// the mech's turn (and, by the pixel's distance, its way) says it came from. The cockpit (the picture's mask,
// mask.cpp) is looked up by its own step instead; and where the turn would bring up what lay behind the cockpit -
// nothing was drawn there - the picture stays as it was.
// Drawn, not told by the layer's pose: the cockpit and the world are one picture, and only a part of it turns.
// (Virtual Desktop takes a layer's new pose only with a new image, at that.)
// The pose handed over with the image is the one the game drew the picture with, as before: the runtime turns the
// picture on for the head's own movement, and wants that pose for it. With the head's pose of the frame instead -
// whether the picture was drawn for it or not - the whole view moved in steps of the game's frames (a recording
// of the headset with five ways of handing over in turn, the head turning: 42 to 47 % of the frames standing
// still against 3 to 18 %).
static const char g_turnHlsl[] = R"HLSL(
Texture2D t : register(t0);
Texture2D<float> zt : register(t1); // the picture's mask (mask.h): 1 the cockpit, else 0.9 * MASK_NEAR over the distance
SamplerState sm : register(s0);
cbuffer C : register(b0) {
    float4 m0, m1, m2; // the turn's rows: a ray of the picture shown -> the ray of the picture as it was drawn
    float4 n0, n1, n2; // the same for the cockpit: its own step against the camera, carried on
    float4 tn;         // the tangents of the view's edges: left, right, up, down
    float4 k;          // x above 0.5: the picture has a mask; y above 0.5: the cockpit moves
    float4 tr;         // xyz: the camera's way since the picture was drawn (the eye's axes); w: the distance times
                       // the mask's value, for the world (mask.h; 0: the world is not shifted)
    float4 sw;         // xyz: the right arm's way since the picture was drawn (the eye's axes; the left arm's is
                       // the other way); w above 0.5: the arms swing
    float4 ar;         // the mask's values of the arms (mask.h): the left arm's, the right arm's, the span
    float4 mo;         // what moves (mask.h, g_maskMv): x above 0.5: it is told; y: how many frames' ways it has
                       // gone on since the picture was drawn; z: the smaller copy to look near a place in;
                       // w: the smaller copy a moving thing's way is taken from
    float4 h0, h1, h2; // the box on a target: the HUD picture's pixel a ray of the picture as drawn meets (core.h:
                       // mcMarkRows); h2.w above 0.5: there is a picture of it
};
Texture2D<float4> bx : register(t3); // the box on a target (mark_hlsl.h, ps_patch)
Texture2D mvt : register(t2); // what moves: xy its own way in a frame (parts of the picture, y down), z its distance
                              // (the mask's value), w 1 - else 0
struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; };
V vs(uint id : SV_VertexID) {
    V o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
// The picture's mask - the cockpit, the world's distance - at a place, of the one pixel there: mixed with its
// neighbours' across the cockpit's edge it told a distance that is nobody's, and the world beside a strut was
// shifted wrongly (the struts' edges blurred).
float mask(float2 uv) {
    uint w, h;
    zt.GetDimensions(w, h);
    return zt.Load(int3(min(uv * float2(w, h), float2(w - 1, h - 1)), 0));
}
// what moves at a place of the picture as it was drawn: of the one pixel there
float4 moves(float2 uv) {
    uint w, h;
    mvt.GetDimensions(w, h);
    return mvt.Load(int3(min(uv * float2(w, h), float2(w - 1, h - 1)), 0));
}
// How far the moving thing at a place is (the mask's value; e: what moves tells there). What moves reaches a little
// over the thing's rim, onto the ground behind it: there the thing's own distance, not the ground's.
float thing(float2 uv, float4 e) {
    float a = mask(uv);
    return a < 0.7 * e.z ? e.z : a;
}
// A moving thing's own way about a place of it: the mean of what moves near by (a smaller copy), not the one
// pixel's - the renderer tells each pixel's way a little differently, and with every pixel going its own way the
// thing's picture came out soft.
// (The mean of what moves about the place at about the place's own distance - not a smaller copy's, which mixes
// whatever moves there: where a mech's leg passes before the other, each took a part of the other's way, and at
// 28 pictures a second - three and more periods carried on - their outlines stood twice, seen in the headset's
// recording 2026-12-03.)
float2 ownWay(float2 uv, float4 e) {
    uint w, h;
    mvt.GetDimensions(w, h);
    float2 px = 2 / float2(w, h);
    float a = thing(uv, e);
    float3 s = float3(e.xy, 1);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            if (x == 0 && y == 0) continue;
            float2 p = saturate(uv + float2(x, y) * px);
            float4 m = moves(p);
            if (m.w > 0.5 && abs(thing(p, m) - a) < 0.04 * a) s += float3(m.xy, 1);
        }
    return s.xy / s.z;
}
// the picture as it was drawn at a place, of the one pixel there (not mixed with its neighbours)
float3 texel(float2 uv) {
    uint w, h;
    t.GetDimensions(w, h);
    return t.Load(int3(min(uv * float2(w, h), float2(w - 1, h - 1)), 0)).rgb;
}
// where a ray of the picture shown lies in the picture as it was drawn (a, b, c: the rows of the turn back)
float2 from(float4 a, float4 b, float4 c, float3 d, float2 uv) {
    float3 r = float3(dot(a.xyz, d), dot(b.xyz, d), dot(c.xyz, d));
    if (r.z > -0.01) return uv;
    return saturate(float2((r.x / -r.z - tn.x) / (tn.y - tn.x), (r.y / -r.z - tn.z) / (tn.w - tn.z)));
}
// The world: turned - and, the mech walking, shifted by how near it is. Which pixel of the picture as drawn comes
// to lie at a place of the picture shown depends on that pixel's own distance: looked for in three steps from
// the turn alone.
float2 world(float2 o) {
    float3 d = float3(lerp(tn.x, tn.y, o.x), lerp(tn.z, tn.w, o.y), -1);
    float3 r = float3(dot(m0.xyz, d), dot(m1.xyz, d), dot(m2.xyz, d));
    float2 uv = o;
    if (r.z < -0.01) {
        r /= -r.z;
        uv = saturate(float2((r.x - tn.x) / (tn.y - tn.x), (r.y - tn.z) / (tn.w - tn.z)));
        if (tr.w > 0) {
            for (int n = 0; n < 3; ++n) {
                float a = mask(uv);
                if (a > 0.95 || a < 0.0001) break; // the cockpit, or far away
                float3 x = tr.xyz + r * (tr.w / a);
                if (x.z > -0.01) break;
                uv = saturate(float2((x.x / -x.z - tn.x) / (tn.y - tn.x), (x.y / -x.z - tn.z) / (tn.w - tn.z)));
            }
        }
    }
    return uv;
}
// The same for one distance, the one the mask's value a tells: where the point seen at a place of the picture
// shown, that far away, lay in the picture as it was drawn. (For what moves: its own distance all the way, not
// the distance of whatever lies at the place tried - with the camera going across the view the world behind a
// mech is shifted far less than the mech, and looked for by the world's distance the mech's edge stood twice.)
float2 back(float2 o, float a) {
    float3 d = float3(lerp(tn.x, tn.y, o.x), lerp(tn.z, tn.w, o.y), -1);
    float3 r = float3(dot(m0.xyz, d), dot(m1.xyz, d), dot(m2.xyz, d));
    if (r.z > -0.01) return o;
    r /= -r.z;
    float3 x = r;
    if (tr.w > 0 && a < 0.95 && a > 0.0001) x = tr.xyz + r * (tr.w / a);
    if (x.z > -0.01) return o;
    return saturate(float2((x.x / -x.z - tn.x) / (tn.y - tn.x), (x.y / -x.z - tn.z) / (tn.w - tn.z)));
}
void scene(V i, out float4 o) {
    o = 0;
    float4 here = t.SampleLevel(sm, i.uv, 0);
    float3 d = float3(lerp(tn.x, tn.y, i.uv.x), lerp(tn.z, tn.w, i.uv.y), -1);
    if (k.x > 0.5) { // the cockpit: where it is now
        float2 uc = k.y > 0.5 ? from(n0, n1, n2, d, i.uv) : i.uv;
        if (sw.w > 0.5) {
            // An arm that swings: the point of it seen here was drawn where it was then, by its own distance -
            // looked for in three steps from the cockpit's place (a barrel seen along its length is at many
            // distances within a few pixels).
            float3 rc = float3(lerp(tn.x, tn.y, uc.x), lerp(tn.z, tn.w, uc.y), -1);
            float2 ua = uc;
            bool arm = false;
            for (int n = 0; n < 3; ++n) {
                float a = mask(ua);
                if (a < 0.95 || a > ar.y + ar.z + 0.002) break; // the world, or the cockpit itself
                arm = true;
                bool right = a > ar.y - 0.002;
                float z = ar.z / max(a - (right ? ar.y : ar.x), ar.z * 0.02);
                float3 x = rc * z - (right ? sw.xyz : -sw.xyz);
                if (x.z > -0.01) break;
                ua = saturate(float2((x.x / -x.z - tn.x) / (tn.y - tn.x), (x.y / -x.z - tn.z) / (tn.w - tn.z)));
            }
            // (An arm was drawn here and has gone on: what it gave way to was never drawn. The world right
            // beside the arm stands in for it - with the arm's own picture left there, its edge stood twice.)
            if (mask(ua) > 0.95) uc = ua;
            else if (arm) { o = float4(t.SampleLevel(sm, ua, 0).rgb, 1); return; }
        }
        if (mask(uc) > 0.95) { o = float4(t.SampleLevel(sm, uc, 0).rgb, 1); return; }
    }
    float2 uv = world(i.uv);
    bool carried = false;
    if (mo.x > 0.5) {
        // What moves by its own (another mech, a helicopter; from outside the mech the camera follows): it has
        // gone on by its own way since the picture was drawn, so the point of it seen here was drawn that much
        // back. A place of the thing to begin from:
        //  - where this pixel's picture came from as the world's (a thing was drawn there and has gone on, or is
        //    still there),
        //  - this pixel's own place (a thing that goes with the camera - the mech it follows - stays where it is
        //    while the world behind it is shifted),
        //  - or, by the mean way of what moves near by, where a thing's front would have come from.
        float2 s = uv;
        float4 e = moves(s);
        if (e.w < 0.5) {
            float4 e2 = moves(i.uv);
            if (e2.w > 0.5) s = i.uv, e = e2;
        }
        if (e.w < 0.5) {
            float4 c = mvt.SampleLevel(sm, uv, mo.z);
            if (c.w > 0.004) {
                float2 s2 = back(i.uv - c.xy / c.w * mo.y, c.z / c.w);
                float4 e2 = moves(s2);
                if (e2.w > 0.5) s = s2, e = e2;
            }
        }
        if (e.w > 0.5) {
            // From there three steps, each by the way and the distance of the place just found. A step that
            // leaves the thing: it has gone on from here, and the picture found beside it stands in (as for an
            // arm).
            for (int n = 0; n < 3; ++n) {
                float2 s2 = back(i.uv - ownWay(s, e) * mo.y, thing(s, e));
                s = s2;
                e = moves(s);
                if (e.w < 0.5) break;
            }
            uv = s;
            carried = true;
        }
    }
    // (behind the cockpit nothing was drawn: where the turn would bring that up, the picture stays as it was)
    if (k.x > 0.5 && mask(uv) > 0.95) { o = float4(here.rgb, 1); return; }
    // What has hardly gone from its place is taken pixel by pixel, the rest mixed from its neighbours. (The mech
    // the camera follows is nearly where it was drawn: mixed at every half pixel of a step it stood soft. But
    // not by whether a thing counts as moving: a mech that stands while the camera flies about it - a mission's
    // end - is now a little above that mark and now below, and taken now whole and now mixed it flickered.)
    uint tw, th;
    t.GetDimensions(tw, th);
    float off = length((uv - i.uv) * float2(tw, th));
    float3 c = lerp(texel(uv), t.SampleLevel(sm, uv, 0).rgb, saturate(off - 0.5));
    // ([vr] world_move=2, for looking into it: red what was carried on by its own way, blue what counts as
    // moving where the picture came from but was not)
    if (mo.w > 0.5) {
        float4 m = moves(uv);
        float px = length(m.xy * float2(tw, th)); // its way a frame, pixels
        if (carried) c = lerp(c, px > 4 ? float3(1, 0, 0) : px > 2 ? float3(1, 1, 0) : float3(0, 1, 0), 0.5);
        else if (mo.x > 0.5 && m.w > 0.5) c = lerp(c, float3(0, 0, 1), 0.5);
        // (what moves too slowly in the world to be carried on - a bough in the wind, a part of a mech that
        // stands for a moment -, by its share of the limit: white above 2/3, magenta above 1/3, cyan above 1/6)
        else if (mo.x > 0.5 && m.z > 0.167) c = lerp(c, m.z > 0.667 ? float3(1, 1, 1) : m.z > 0.333 ? float3(1, 0, 1) : float3(0, 1, 1), 0.5);
    }
    o = float4(c, 1);
}
float3 linearOf(float3 c) { return lerp(pow(abs((c + 0.055) / 1.055), 2.4), c / 12.92, step(c, 0.04045)); }
float3 codeOf(float3 c) { return lerp(1.055 * pow(abs(c), 1 / 2.4) - 0.055, c * 12.92, step(c, 0.0031308)); }
// The box on a target lies over the picture in one piece, turned with the world alone: carried on pixel by pixel with
// what is seen under it, it was torn as the mech walked - its edge before a tree near by went with the tree.
float4 ps(V i) : SV_Target {
    float4 c;
    scene(i, c);
    if (h2.w < 0.5) return c;
    float4 at = bx.Load(int3(0, 0, 0));
    if (at.z < 0.5) return c;
    float3 d = float3(lerp(tn.x, tn.y, i.uv.x), lerp(tn.z, tn.w, i.uv.y), -1);
    float3 r = float3(dot(m0.xyz, d), dot(m1.xyz, d), dot(m2.xyz, d));
    float n = dot(h2.xyz, r);
    if (n > -0.001) return c;
    float2 p = float2(dot(h0.xyz, r), dot(h1.xyz, r)) / n - at.xy - 0.5;
    uint w, h;
    bx.GetDimensions(w, h);
    if (any(p < -1) || p.x > w - 1.0 || p.y > h - 2.0) return c;
    int2 q = int2(floor(p));
    float2 f = p - q;
    float4 b = 0;
    for (int y = 0; y <= 1; ++y)
        for (int x = 0; x <= 1; ++x) {
            int2 k = q + int2(x, y);
            if (all(k >= 0)) b += (x ? f.x : 1 - f.x) * (y ? f.y : 1 - f.y) * bx.Load(int3(k + int2(0, 1), 0));
        }
    if (b.a < 0.002) return c;
    return float4(codeOf(linearOf(b.rgb) + linearOf(c.rgb) * (1 - saturate(b.a))), 1); // (as the runtime blends a layer)
}
)HLSL";
static ID3D11VertexShader *s_tdVS;
static ID3D11PixelShader *s_tdPS;
static ID3D11SamplerState *s_tdSm;
static ID3D11RasterizerState *s_tdRaster;
static ID3D11DepthStencilState *s_tdDepth;
static ID3D11Buffer *s_tdCB;
static int s_tdState; // 0: not made yet, 1: ready, -1: failed (the picture goes as it was drawn)

static bool turnDrawMake() {
    if (!g_compile) return false;
    ID3DBlob *code[2] = {}, *err[2] = {};
    // (each call written out: tests/test_shaders.py finds them and compiles the same text with fxc)
    HRESULT hr[2];
    hr[0] = g_compile(g_turnHlsl, sizeof(g_turnHlsl) - 1, "turn", nullptr, nullptr, "vs", "vs_5_0", 1 << 15, 0, &code[0],
                      &err[0]);
    hr[1] = g_compile(g_turnHlsl, sizeof(g_turnHlsl) - 1, "turn", nullptr, nullptr, "ps", "ps_5_0", 1 << 15, 0, &code[1],
                      &err[1]);
    bool ok = true;
    for (int i = 0; i < 2; ++i) {
        if (FAILED(hr[i]) || !code[i]) {
            logf("vr: world_turn - shader %d failed to compile (0x%08lx): %s", i, hr[i],
                 err[i] ? (const char *)err[i]->GetBufferPointer() : "");
            ok = false;
        }
        if (err[i]) err[i]->Release();
    }
    if (ok)
        ok = SUCCEEDED(s_tdDev->CreateVertexShader(code[0]->GetBufferPointer(), code[0]->GetBufferSize(), nullptr,
                                                   &s_tdVS)) &&
             SUCCEEDED(
                 s_tdDev->CreatePixelShader(code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, &s_tdPS));
    for (ID3DBlob *b : code)
        if (b) b->Release();
    if (!ok) return false;
    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID, rd.CullMode = D3D11_CULL_NONE;
    D3D11_DEPTH_STENCIL_DESC dd = {};
    D3D11_BUFFER_DESC cd = {};
    cd.ByteWidth = 240, cd.Usage = D3D11_USAGE_DYNAMIC, cd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    return SUCCEEDED(s_tdDev->CreateSamplerState(&sd, &s_tdSm)) &&
           SUCCEEDED(s_tdDev->CreateRasterizerState(&rd, &s_tdRaster)) &&
           SUCCEEDED(s_tdDev->CreateDepthStencilState(&dd, &s_tdDepth)) &&
           SUCCEEDED(s_tdDev->CreateBuffer(&cd, nullptr, &s_tdCB));
}

// a texture of the thread's device as it is read (the game's picture) or drawn into (a runtime's image): the
// values as they are - a typeless texture gets a view without sRGB on both sides, one that is sRGB itself is
// decoded and encoded again. Made once for a texture.
static ID3D11View *turnView(ID3D11Texture2D *tex, bool target) {
    struct Kept {
        ID3D11Texture2D *tex;
        ID3D11View *view;
    };
    static Kept kept[2][24];
    static int n[2];
    Kept *k = kept[target ? 1 : 0];
    int &cnt = n[target ? 1 : 0];
    for (int i = 0; i < cnt; ++i)
        if (k[i].tex == tex) return k[i].view;
    D3D11_TEXTURE2D_DESC td;
    tex->GetDesc(&td);
    DXGI_FORMAT f = td.Format == DXGI_FORMAT_B8G8R8A8_TYPELESS   ? DXGI_FORMAT_B8G8R8A8_UNORM
                    : td.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS ? DXGI_FORMAT_R8G8B8A8_UNORM
                                                                 : td.Format;
    ID3D11View *v = nullptr;
    if (target) {
        D3D11_RENDER_TARGET_VIEW_DESC d = {};
        d.Format = f, d.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        ID3D11RenderTargetView *r = nullptr;
        if (SUCCEEDED(s_tdDev->CreateRenderTargetView(tex, &d, &r))) v = r;
    } else {
        D3D11_SHADER_RESOURCE_VIEW_DESC d = {};
        d.Format = f, d.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, d.Texture2D.MipLevels = 1;
        ID3D11ShaderResourceView *r = nullptr;
        if (SUCCEEDED(s_tdDev->CreateShaderResourceView(tex, &d, &r))) v = r;
    }
    if (!v) logf("vr: world_turn - no view of a texture (format %d, bind 0x%x)", (int)td.Format, td.BindFlags);
    if (cnt < 24) k[cnt++] = {tex, v};
    return v;
}

// the game's thread, under the lock: an eye's mask of this frame beside the picture it just filled (set)
static bool s_tmaskIn[2]; // done for this frame's picture
static bool s_tmoveIn[2]; // ... and what moves in it
static void turnMaskCopy(ID3D11DeviceContext *ctx, int e, uint32_t set) {
    s_tmaskIn[e] = false, s_tmoveIn[e] = false;
    TurnChain *c = s_tdDev ? turnChainOf(g_vr.sc[e]) : nullptr;
    if (!c || !g_maskOn || set >= TURN_SETS || !c->zstage[set] || !g_maskZ[e] || g_maskFrame[e] != g_frame) return;
    D3D11_TEXTURE2D_DESC a, b;
    g_maskZ[e]->GetDesc(&a);
    c->zstage[set]->GetDesc(&b);
    if (a.Width != b.Width || a.Height != b.Height) return; // (the picture is not the layer's size: no mask)
    ctx->CopyResource(c->zstage[set], g_maskZ[e]);
    s_tmaskIn[e] = true;
    if (!c->vstage[set] || !g_maskMv[e] || g_maskMvFrame[e] != g_frame) return;
    g_maskMv[e]->GetDesc(&a);
    c->vstage[set]->GetDesc(&b);
    if (a.Width != b.Width || a.Height != b.Height) return;
    ctx->CopyResource(c->vstage[set], g_maskMv[e]);
    s_tmoveIn[e] = true;
}

// The thread: what moves in an eye's picture (the set given, of the game's frame given), with smaller copies of
// it - each half as large as the one before, a mean of it. By those the shader finds what moves near a place:
// the way times the share, summed, over the share summed is the mean way of what moves there.
// Null: not there.
static ID3D11Texture2D *s_tmv[2];
static ID3D11ShaderResourceView *s_tmvSrv[2];
static unsigned s_tmvFrame[2] = {~0u, ~0u};
static ID3D11ShaderResourceView *turnMoveLoad(int e, TurnChain &c, int set, unsigned frame) {
    if (set < 0 || set >= TURN_SETS || !c.vopen[set]) return nullptr;
    D3D11_TEXTURE2D_DESC a, b = {};
    c.vopen[set]->GetDesc(&a);
    if (s_tmv[e]) s_tmv[e]->GetDesc(&b);
    if (!s_tmv[e] || a.Width != b.Width || a.Height != b.Height) {
        if (s_tmvSrv[e]) s_tmvSrv[e]->Release(), s_tmvSrv[e] = nullptr;
        if (s_tmv[e]) s_tmv[e]->Release(), s_tmv[e] = nullptr;
        D3D11_TEXTURE2D_DESC d = {};
        d.Width = a.Width, d.Height = a.Height, d.MipLevels = 0, d.ArraySize = 1;
        d.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, d.SampleDesc.Count = 1;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        if (FAILED(s_tdDev->CreateTexture2D(&d, nullptr, &s_tmv[e])) ||
            FAILED(s_tdDev->CreateShaderResourceView(s_tmv[e], nullptr, &s_tmvSrv[e]))) {
            logf("vr: world_turn - no texture of the thread's for what moves: it is not carried on");
            return nullptr;
        }
        s_tmvFrame[e] = ~0u;
    }
    if (!s_tmvSrv[e]) return nullptr;
    if (s_tmvFrame[e] != frame) {
        s_tdCtx->CopySubresourceRegion(s_tmv[e], 0, 0, 0, 0, c.vopen[set], 0, nullptr);
        s_tdCtx->GenerateMips(s_tmvSrv[e]);
        s_tmvFrame[e] = frame;
    }
    return s_tmvSrv[e];
}

// the rows of a turn back, for the shader: a picture drawn at the orientation wq * Q and seen at Q - a ray d of
// the picture as drawn is seen at conj(Q) * wq * Q applied to d, and the other way round the shader looks it up
// (wq: the turn dq, which is told in the reference's axes, in the space's)
static void turnRows(const XrPosef &pose, const XrPosef &ref, const float *dq, float *rows) {
    XrQuaternionf d = {dq[0], dq[1], dq[2], dq[3]};
    XrQuaternionf wq = qmul(qmul(ref.orientation, d), qconj(ref.orientation));
    XrQuaternionf back = qconj(qmul(qmul(qconj(pose.orientation), wq), pose.orientation));
    const XrVector3f cx = qrot(back, {1, 0, 0}), cy = qrot(back, {0, 1, 0}), cz = qrot(back, {0, 0, 1});
    const float v[12] = {cx.x, cy.x, cz.x, 0, cx.y, cy.y, cz.y, 0, cx.z, cy.z, cz.z, 0};
    memcpy(rows, v, sizeof v);
}

// the thread, under the lock: an eye's picture (the set given) into a new image of the runtime's - the world
// turned by dq about the reference (the turn in the runtime's view axes); mask: the picture has one, and the
// cockpit stays - or goes on by dqc, its own step (nullptr: none); way: the camera's way since the picture was
// drawn, in the reference's axes and the world's units (nullptr: none); pose: the eye's, as the picture was drawn
static bool turnDraw(TurnChain &c, int set, const XrPosef &pose, const XrFovf &fov, const XrPosef &ref,
                     const float *dq, bool mask, const float *dqc, const float *way, const float *arm,
                     ID3D11ShaderResourceView *moveSrv, float moveF, const float *box) {
    if (s_tdState == 0) {
        s_tdState = turnDrawMake() ? 1 : -1;
        logf(s_tdState == 1 ? "vr: world_turn - the thread draws the turned picture itself"
                            : "vr: world_turn - no shaders: the picture goes as it was drawn");
    }
    if (s_tdState != 1) return false;
    ID3D11ShaderResourceView *src = (ID3D11ShaderResourceView *)turnView(c.open[set], false);
    if (!src) return false;
    ID3D11ShaderResourceView *zsrc = mask && c.zopen[set] ? (ID3D11ShaderResourceView *)turnView(c.zopen[set], false) : nullptr;
    if (!zsrc) mask = false;
    ID3D11ShaderResourceView *bsrc =
        box && s_mkOpen[set] ? (ID3D11ShaderResourceView *)turnView(s_mkOpen[set], false) : nullptr;
    uint32_t idx = 0;
    XrSwapchainImageAcquireInfo ai = {XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    XrSwapchainImageWaitInfo wi = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wi.timeout = XR_INFINITE_DURATION;
    XrSwapchainImageReleaseInfo ri = {XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    if (XR_FAILED(g_vr.AcquireSwapchainImage(c.sc, &ai, &idx))) return false;
    g_vr.WaitSwapchainImage(c.sc, &wi);
    ID3D11RenderTargetView *rt = idx < c.real.size() ? (ID3D11RenderTargetView *)turnView(c.real[idx], true) : nullptr;
    D3D11_MAPPED_SUBRESOURCE m;
    if (rt && SUCCEEDED(s_tdCtx->Map(s_tdCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        float v[60] = {};
        if (bsrc) memcpy(v + 48, box, 12 * sizeof(float)), v[59] = 1; // (box: core.h, mcMarkRows)
        if (!mask) moveSrv = nullptr;
        // (the copy a sixteenth as large: what moves within some 30 pixels of the picture)
        if (moveSrv) v[44] = 1, v[45] = moveF, v[46] = 4, v[47] = s_tMoveShow ? 1.0f : 0.0f;
        if (mask && arm) v[36] = arm[0], v[37] = arm[1], v[38] = arm[2], v[39] = 1;
        v[40] = MASK_ARM_L, v[41] = MASK_ARM_R, v[42] = MASK_ARM_SPAN;
        if (mask && way) { // into the eye's axes
            const XrVector3f inWorld = qrot(ref.orientation, {way[0], way[1], way[2]});
            const XrVector3f inEye = qrot(qconj(pose.orientation), inWorld);
            v[32] = inEye.x, v[33] = inEye.y, v[34] = inEye.z, v[35] = 0.9f * MASK_NEAR;
        }
        const float still[4] = {0, 0, 0, 1};
        turnRows(pose, ref, dq, v);
        turnRows(pose, ref, dqc ? dqc : still, v + 12);
        v[24] = tanf(fov.angleLeft), v[25] = tanf(fov.angleRight), v[26] = tanf(fov.angleUp);
        v[27] = tanf(fov.angleDown);
        v[28] = mask ? 1.0f : 0.0f, v[29] = mask && dqc ? 1.0f : 0.0f;
        memcpy(m.pData, v, sizeof v);
        s_tdCtx->Unmap(s_tdCB, 0);
        D3D11_TEXTURE2D_DESC td;
        c.real[idx]->GetDesc(&td);
        const D3D11_VIEWPORT vp = {0, 0, (float)td.Width, (float)td.Height, 0, 1};
        const float one[4] = {1, 1, 1, 1};
        s_tdCtx->OMSetRenderTargets(1, &rt, nullptr);
        s_tdCtx->RSSetViewports(1, &vp);
        s_tdCtx->RSSetState(s_tdRaster);
        s_tdCtx->OMSetDepthStencilState(s_tdDepth, 0);
        s_tdCtx->OMSetBlendState(nullptr, one, 0xffffffff);
        s_tdCtx->IASetInputLayout(nullptr);
        s_tdCtx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        s_tdCtx->VSSetShader(s_tdVS, nullptr, 0);
        s_tdCtx->PSSetShader(s_tdPS, nullptr, 0);
        s_tdCtx->PSSetShaderResources(0, 1, &src);
        s_tdCtx->PSSetShaderResources(1, 1, &zsrc);
        s_tdCtx->PSSetShaderResources(2, 1, &moveSrv);
        s_tdCtx->PSSetShaderResources(3, 1, &bsrc);
        s_tdCtx->PSSetSamplers(0, 1, &s_tdSm);
        s_tdCtx->PSSetConstantBuffers(0, 1, &s_tdCB);
        s_tdCtx->Draw(3, 0);
        ID3D11RenderTargetView *none = nullptr;
        ID3D11ShaderResourceView *noSrv = nullptr;
        s_tdCtx->OMSetRenderTargets(1, &none, nullptr); // (the runtime reads the image next)
        s_tdCtx->PSSetShaderResources(0, 1, &noSrv);
        s_tdCtx->PSSetShaderResources(1, 1, &noSrv);
        s_tdCtx->PSSetShaderResources(2, 1, &noSrv);
        s_tdCtx->PSSetShaderResources(3, 1, &noSrv);
    } else if (idx < c.real.size()) {
        s_tdCtx->CopyResource(c.real[idx], c.open[set]);
    }
    g_vr.ReleaseSwapchainImage(c.sc, &ri);
    return true;
}

static DWORD WINAPI turnThread(void *) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    unsigned failed = 0;
    for (;;) {
        if (!s_turnRun) {
            Sleep(5);
            continue;
        }
        XrFrameState fs = {XR_TYPE_FRAME_STATE};
        const LONGLONG t0 = perfNow();
        if (XR_FAILED(g_vr.WaitFrame(g_vr.session, nullptr, &fs))) {
            Sleep(5);
            continue;
        }
        const LONGLONG t1 = perfNow();
        {
            std::lock_guard<std::mutex> lock(s_turnM);
            if (!s_turnRun) continue; // (the session ended meanwhile)
            const LONGLONG t2 = perfNow();
            if (XR_FAILED(g_vr.BeginFrame(g_vr.session, nullptr))) continue;
            // the frames in waiting that the graphics card is done with: the newest of them is shown from now on
            int ready = 0;
            bool eyeNew = false; // an eye has a new picture of the game's
            const UINT64 reached = s_tfenceOpen ? s_tfenceOpen->GetCompletedValue() : 0;
            for (; ready < s_pqN; ++ready) {
                if (s_tfenceOpen && reached != UINT64_MAX && s_pq[ready].fence <= reached) s_pq[ready].done = true;
                if (!s_pq[ready].done) break; // (told by the game's thread: turnWait)
            }
            if (ready) {
                int from[8]; // for every swap chain: the set that holds its newest picture (-1: none new)
                for (int &v : from) v = -1;
                for (int k = 0; k < ready; ++k)
                    for (int i = 0; i < 8; ++i)
                        if (s_pq[k].wrote & (1u << i)) from[i] = s_pq[k].tex;
                for (int i = 0; i < 8; ++i) {
                    TurnChain &c = s_tc[i];
                    if (c.sc == XR_NULL_HANDLE || from[i] < 0) continue;
                    // (an eye's picture goes below, turned as its time asks; the others as they are)
                    if (c.sc == g_vr.sc[0] || c.sc == g_vr.sc[1])
                        c.last = from[i], eyeNew = true;
                    else
                        turnCommit(c, from[i]);
                }
                TurnStats &ts = s_turnStats;
                ++ts.shown[s_turn.shown < 5 ? s_turn.shown : 5]; // the picture that goes
                ts.dropped += ready - 1;
                s_turn = s_pq[ready - 1].set;
                turnFix(s_turn);
                s_tlive = s_pq[ready - 1].tex;
                for (int k = ready; k < s_pqN; ++k) {
                    s_pq[k - ready] = s_pq[k];
                    turnFix(s_pq[k - ready].set);
                }
                s_pqN -= ready;
            } else if (s_pqN) {
                ++s_turnStats.notReady;
            }
            TurnSet &s = s_turn;
            LONGLONG now = perfNow();
            double deg = 0;
            float dq[4] = {0, 0, 0, 1}, dqc[4] = {0, 0, 0, 1}, way[3] = {0, 0, 0};
            bool swayNow = false, walkNow = false, armNow = false, moveNow = false;
            float moveF = 0;
            float armWay[2][3] = {};
            if (s.hasProj) {
                double since = (double)(now - s.t) * 1000 / perfFreq();
                if (s.turn && !s.shown && since < 200)
                    s_turnLag = s_turnLag <= 0 ? since : s_turnLag + 0.05 * (since - s_turnLag);
                float f = s.turn && !s_tnoTurn ? mcTurnFactor(s.dtMs, since - s_turnLag) : 0;
                if (g_dbg && s.turn) judgeShown(s.frame, now - (LONGLONG)(s_turnLag * perfFreq() / 1000), f);
                if (f != 0) {
                    mcQuatPow(s.step, f, dq);
                    deg = 2 * acos(min(1.0, fabs((double)dq[3]))) * 57.29578;
                }
                // the cockpit goes on as far in its own step (a frame without a turn has a time all the same)
                const float fc = s.cockpit && s.sway && !s_tnoTurn ? mcTurnFactor(s.dtMs, since - s_turnLag) : 0;
                if (fc != 0) {
                    mcQuatPow(s.swayQ, fc, dqc);
                    swayNow = true;
                }
                // and the arms as far in their swing
                const float fa = s.cockpit && s.arms && !s_tnoTurn ? mcTurnFactor(s.dtMs, since - s_turnLag) : 0;
                if (fa != 0 && fabsf(s.armStep) > 1e-4f) {
                    for (int e = 0; e < 2; ++e)
                        for (int i = 0; i < 3; ++i) armWay[e][i] = s.armAxis[e][i] * s.armStep * fa;
                    armNow = true;
                }
                // and what moves by its own as far on its way
                if (s.cockpit && s.moves && s.timed && !s_tnoTurn) {
                    moveF = mcTurnFactor(s.dtMs, since - s_turnLag);
                    moveNow = moveF != 0;
                }
                // and the camera as far on its way (where the mask tells how far the world is)
                if (f != 0 && s.walk && s.cockpit && s_tWalk) {
                    way[0] = f * s.way[0], way[1] = f * s.way[1], way[2] = f * s.way[2];
                    walkNow = mcDot3(way, way) > 1e-8f;
                }
            }
            // the eyes' images: anew whenever what they show changes - a new picture of the game's, or its turn
            static bool wasTurned;
            const bool draw = (deg > 0 || swayNow || walkNow || armNow || moveNow || s.box) && s.hasProj;
            if (moveNow) ++s_turnStats.moved;
            if (eyeNew || draw || wasTurned)
                for (int e = 0; e < 2; ++e) {
                    TurnChain *c = turnChainOf(g_vr.sc[e]);
                    if (!c || c->last < 0) continue;
                    if (!(draw && turnDraw(*c, c->last, s.pose[e], s.pv[e].fov, s.ref, dq, s.cockpit,
                                           swayNow ? dqc : nullptr, walkNow ? way : nullptr,
                                           armNow ? armWay[e] : nullptr,
                                           moveNow ? turnMoveLoad(e, *c, c->last, s.frame) : nullptr, moveF,
                                           s.box ? s.boxRows[e] : nullptr)))
                        turnCommit(*c, c->last);
                }
            wasTurned = draw;
            ++s.shown;
            XrFrameEndInfo ei = {XR_TYPE_FRAME_END_INFO};
            ei.displayTime = fs.predictedDisplayTime;
            ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
            ei.layerCount = fs.shouldRender || recRunning() ? s.nl : 0;
            ei.layers = s.layers;
            const LONGLONG t3 = perfNow();
            XrResult r = g_vr.EndFrame(g_vr.session, &ei);
            if (XR_FAILED(r) && ++failed <= 5) logf("vr: xrEndFrame failed in the thread (XrResult %d)", (int)r);
            s_turnFs = fs;
            TurnStats &st = s_turnStats;
            LONGLONG end = perfNow();
            const double k = 1000.0 / perfFreq();
            const double part[4] = {(t1 - t0) * k, (t2 - t1) * k, (now - t2) * k, (end - t3) * k};
            double *sum[4] = {&st.waitSum, &st.lockSum, &st.beginSum, &st.endSum};
            double *mx[4] = {&st.waitMax, &st.lockMax, &st.beginMax, &st.endMax};
            for (int i = 0; i < 4; ++i) {
                *sum[i] += part[i];
                if (part[i] > *mx[i]) *mx[i] = part[i];
            }
            if (st.lastEnd) {
                double ms = (double)(end - st.lastEnd) * 1000 / perfFreq();
                ++st.endMs[ms < 40 ? (int)(ms / 2) : 20];
            }
            st.lastEnd = end;
            ++st.submits;
            if (deg > 0) {
                ++st.turned, st.degSum += deg;
                if (deg > st.degMax) st.degMax = deg;
            }
        }
        InterlockedIncrement(&s_turnSubmits);
        SetEvent(s_turnTick);
    }
}

// at the start, the session made on the thread's device (turnDevice): the thread
static void turnStart() {
    s_turnTick = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE th = s_turnTick ? CreateThread(nullptr, 0, turnThread, nullptr, 0, nullptr) : nullptr;
    if (!th) {
        logf("vr: world_turn - no thread: nothing reaches the headset");
        return;
    }
    CloseHandle(th);
    s_turnOn = true;
    logf("vr: world_turn - a thread of its own hands the frames to the headset, the world turned on with the mech");
}

// the game's thread at its Present: waits for the thread's next frame where none came since the last Present (a
// game faster than the headset is kept to its rate, as xrWaitFrame kept it)
static void turnWait() {
    static LONG seen;
    for (int i = 0; i < 10 && s_turnRun && s_turnSubmits == seen; ++i) WaitForSingleObject(s_turnTick, 5);
    seen = s_turnSubmits;
    // and until the graphics card is done with the frame before: nothing else holds the game back now (the
    // runtime's xrEndFrame did), and the card fell two frames behind - every other frame was never shown, and
    // each picture was 60 ms old when it reached the headset
    for (int i = 0; i < 100 && s_turnRun; ++i) {
        {
            std::lock_guard<std::mutex> lock(s_turnM);
            if (s_tfence) {
                // (With a fence the thread sees by itself what is done, and the game is held back only while
                // two frames wait for the card - until the thread has taken one. Waiting for the frame before
                // cost the interface's way a sixth of its rate: 58 pictures a second where it makes 66 without.
                // And not held back at all, the frame that came third took the second one's place before the
                // card was done with it: 190 of 660 frames in ten seconds were never shown.)
                if (s_pqN < 2) break;
            } else {
                BOOL done = FALSE;
                if (!s_pqN || s_pq[s_pqN - 1].done) break;
                if (g_imm->GetData(s_tq[s_pq[s_pqN - 1].tex], &done, sizeof done, 0) == S_OK) {
                    for (int k = 0; k < s_pqN; ++k) s_pq[k].done = true; // (the ones before it too)
                    break;
                }
            }
        }
        Sleep(1);
    }
}

static void turnLog(const XrFrameState &fs) {
    TurnStats &s = s_turnStats;
    double secs = (double)(perfNow() - s.t0) / perfFreq(), per = fs.predictedDisplayPeriod / 1e6;
    char em[256];
    paceBuckets(s.endMs, em, sizeof em);
    const double n = s.submits ? s.submits : 1;
    logf("turn: %.1f s, period %.2f ms, %u frames of the game (%.1f a second), %u of the thread (%.1f a second); "
         "a picture shown for periods 0:%u 1:%u 2:%u 3:%u 4:%u 5+:%u; between the thread's xrEndFrame ms %s; "
         "turned on in %u periods, %.2f degrees a period (max %.2f), the cockpit's mask in %u frames; %.1f ms from a "
         "frame's start to the headset; "
         "the thread's ms avg (max): xrWaitFrame %.1f (%.1f), for the lock %.1f (%.1f), xrBeginFrame %.1f (%.1f), "
         "xrEndFrame %.1f (%.1f); no new frame of the game ready in %u periods, %u frames of the game never "
         "shown; the world's jump from a period to the next, degrees, in %u periods: %.3f (max %.2f) "
         "with the turn, %.3f (max %.2f) without; the cockpit's step against the camera a frame, in %u frames: "
         "%.3f degrees (max %.2f), %.1f mm (max %.1f); the camera's way a frame, in %u frames: %.3f (max %.2f) of the "
         "world's units, %u taken for cuts",
         secs, per, s.frames, secs > 0 ? s.frames / secs : 0, s.submits, secs > 0 ? s.submits / secs : 0, s.shown[0],
         s.shown[1], s.shown[2], s.shown[3], s.shown[4], s.shown[5], em, s.turned,
         s.turned ? s.degSum / s.turned : 0, s.degMax, s.masked, s_turnLag, s.waitSum / n, s.waitMax, s.lockSum / n, s.lockMax,
         s.beginSum / n, s.beginMax, s.endSum / n, s.endMax, s.notReady, s.dropped, s_jStats.n,
         s_jStats.n ? s_jStats.sum[0] / s_jStats.n : 0, s_jStats.mx[0], s_jStats.n ? s_jStats.sum[1] / s_jStats.n : 0,
         s_jStats.mx[1], s.swayN, s.swayN ? s.swayDeg / s.swayN : 0, s.swayDegMax,
         s.swayN ? s.swayMm / s.swayN : 0, s.swayMmMax, s.wayN, s.wayN ? s.waySum / s.wayN : 0, s.wayMax, s.wayCut);
    if (s.moved) logf("turn: what moves by its own carried on in %u periods", s.moved);
    s_jStats = {};
    LONGLONG keep = s.lastEnd;
    s = {};
    s.lastEnd = keep;
    s.t0 = perfNow();
}

// under the lock: the textures the game's next frame fills - a set no frame in waiting holds and, if there is a
// choice, not the one copied last (the graphics card may still read it); with two in waiting the newest one's
// own: the frame is filled outside the lock (mw4hook's interface) - never a set a frame in waiting holds
static void turnNextSet(bool own) {
    s_twrote = 0;
    s_tover = !own && s_pqN >= 2;
    if (s_tover) {
        s_tset = s_pq[s_pqN - 1].tex;
        return;
    }
    int best = -1;
    for (int i = 0; i < s_tsetN; ++i) {
        bool held = false;
        for (int k = 0; k < s_pqN; ++k) held = held || s_pq[k].tex == i;
        if (held) continue;
        if (best < 0 || best == s_tlive) best = i;
    }
    s_tset = best < 0 ? 0 : best;
}

// the game's thread, under the lock: this frame's layers for the thread. turnable: both eyes' pictures are of
// this frame, drawn from the mech's seat with the game's camera
// base: the game camera's matrix of this frame (3x4, camera -> world); A: the view's axes in the camera's own
// coordinates (core.h: mcTurnQuat)
static void turnPublish(const XrCompositionLayerBaseHeader *const *layers, uint32_t nl, bool turnable,
                        const XrFrameState &fs, const float *base, const float *A) {
    s_turnA = A;
    static float prevBase[12];
    static unsigned prevFrame = ~0u;
    static LONGLONG prevT;
    // this frame's place among the frames in waiting: a new one, or - it filled the newest one's textures again -
    // that one's (if the thread has not taken it meanwhile: then a new one after all, with the same textures)
    TurnFrame *fr = nullptr;
    TurnStats &st = s_turnStats;
    if (!st.t0) st.t0 = perfNow();
    ++st.frames;
    if (s_tover && s_pqN && s_pq[s_pqN - 1].tex == s_tset) {
        fr = &s_pq[s_pqN - 1];
        fr->wrote |= s_twrote; // (what the frame it takes the place of filled and this one did not is still there)
        ++st.dropped;
    } else if (s_pqN < 2) {
        fr = &s_pq[s_pqN++];
        fr->wrote = s_twrote, fr->tex = s_tset;
    } else if (!s_tover) { // (mw4hook's interface: two wait, this frame has textures of its own - the newer goes)
        fr = &s_pq[s_pqN - 1];
        fr->wrote = s_twrote, fr->tex = s_tset;
        ++st.dropped;
    } else { // (cannot be: two wait and this frame filled other textures) - not shown
        ++st.dropped;
        s_twrote = 0;
        return;
    }
    fr->done = false;
    TurnSet &s = fr->set;
    uint32_t nq = 0;
    s.nl = 0, s.hasProj = false, s.turn = false, s.walk = false, s.shown = 0, s.timed = false, s.moves = false, s.box = false;
    for (uint32_t i = 0; i < nl; ++i) {
        if (layers[i]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION && !s.hasProj) {
            s.proj = *(const XrCompositionLayerProjection *)layers[i];
            if (s.proj.viewCount != 2) continue;
            s.pv[0] = s.proj.views[0], s.pv[1] = s.proj.views[1];
            s.proj.views = s.pv;
            s.pose[0] = s.pv[0].pose, s.pose[1] = s.pv[1].pose;
            s.hasProj = true;
            s.at[s.nl++] = -1;
        } else if (layers[i]->type == XR_TYPE_COMPOSITION_LAYER_QUAD && nq < 40) {
            s.quad[nq] = *(const XrCompositionLayerQuad *)layers[i];
            s.at[s.nl++] = (int8_t)nq++;
        }
    }
    turnFix(s);
    // the graphics card is done with this frame's textures when the fence says so, or this query
    fr->fence = 0;
    if (s_tfence)
        s_tctx4->Signal(s_tfence, fr->fence = ++s_tfenceV);
    else
        g_imm->End(s_tq[s_tset]);
    g_imm->Flush();
    s.t = s_turnFrameT0;
    s.frame = g_frame;
    if (g_dbg) judgeFrameIn(g_frame, s.t, turnable && s.hasProj && g_vr.haveRef ? base : nullptr);
    if (g_dbg && turnable) {
        float w[3], d[3];
        if (swayStep(w, d) == 1) {
            const double deg = sqrt((double)mcDot3(w, w)) * 57.29578,
                         mm = sqrt((double)mcDot3(d, d)) * 1000 * g_swayGain / g_vr.cockpitScale;
            ++st.swayN, st.swayDeg += deg, st.swayMm += mm;
            if (deg > st.swayDegMax) st.swayDegMax = deg;
            if (mm > st.swayMmMax) st.swayMmMax = mm;
        }
    }
    // The cockpit's own step (it sways with the mech's steps): its turn, and its way as the turn that moves a point
    // TURN_COCKPIT_M before the pilot by as much - the instruments' distance; nearer and farther parts keep a
    // little of their jump. View space has z forward, the runtime's axes z back: a turn's vector changes sign in
    // x and y.
    s.sway = false;
    if (turnable && s.hasProj && g_maskOn && g_swayValid) {
        float w[3], d[3];
        if (swayStep(w, d) == 1) {
            const float D = TURN_COCKPIT_M * g_vr.cockpitScale / (g_swayGain > 0.01f ? g_swayGain : 1.0f);
            const float rv[3] = {-(w[0] - d[1] / D), -(w[1] + d[0] / D), w[2]};
            const float a = sqrtf(mcDot3(rv, rv));
            if (a > 1e-6f && a < 0.05f) {
                const float k2 = sinf(a / 2) / a;
                s.swayQ[0] = rv[0] * k2, s.swayQ[1] = rv[1] * k2, s.swayQ[2] = rv[2] * k2, s.swayQ[3] = cosf(a / 2);
                s.sway = true;
            }
        }
    }
    s.cockpit = turnable && s.hasProj && g_maskOn && g_maskFrame[0] == g_frame && g_maskFrame[1] == g_frame &&
                s_tmaskIn[0] && s_tmaskIn[1];
    s.moves = s.cockpit && s_tmoveIn[0] && s_tmoveIn[1];
    s.box = s.hasProj && s_mkBoxFrame == g_frame;
    if (s.box) memcpy(s.boxRows, s_mkRows, sizeof s.boxRows);
    // The arms' swing (arms.cpp): how far they went since the frame before, and along which way in each eye's
    // axes - the shapes' forward axis as mw5.cpp drew them (view space has z forward, the runtime's axes z back).
    static unsigned armFrame = ~0u;
    static float armSw;
    const bool armsHere = s.cockpit && g_m5ArmFrame[0] == g_frame && g_m5ArmFrame[1] == g_frame;
    s.arms = armsHere && armFrame + 1 == g_frame;
    if (s.arms) {
        s.armStep = g_m5ArmSw[0] - armSw;
        for (int e = 0; e < 2; ++e)
            s.armAxis[e][0] = g_m5ArmM[e][2], s.armAxis[e][1] = g_m5ArmM[e][6], s.armAxis[e][2] = -g_m5ArmM[e][10];
    }
    if (armsHere) armFrame = g_frame, armSw = g_m5ArmSw[0];
    if (s.cockpit) ++st.masked;
    s.ref = g_vr.ref;
    if (turnable && s.hasProj && g_vr.haveRef) {
        if (prevFrame + 1 == g_frame && prevT && s.t > prevT) {
            mcTurnQuat(base, prevBase, A, s.step);
            s.dtMs = (double)(s.t - prevT) * 1000 / perfFreq();
            s.timed = true;
            // (more than 3 of the world's units in a frame: a cut, not a way)
            mcCamWay(base, prevBase, A, s.way);
            // (From outside the mech moves, and the camera with it: shifted by the camera's way as if it stood,
            // it doubled whenever that way lay across the view - the pilot looking to the side, a mission's
            // intro. And turned with the world alone it jumped three times as far as left alone. So where it is
            // not known what moves, the world is turned and not shifted, and what is nearer than
            // [vr] world_outside - the mech, the ground around it - stays as it was drawn. That distance is a
            // fixed one: told from the camera's way sideways over its turn it was a steady 26 for a Mad Cat in
            // a test's plan, but 15 to 75 in a battle - too near, and the mech turned.)
            const bool cut = mcDot3(s.way, s.way) >= 9.0f;
            // (But where the mask knows what moves - mask.h - those things stay, and the rest of the world is
            // shifted as from the seat.)
            s.walk = !cut && ((g_mechSeated && !g_mechSeat.outside) || maskMoveKnown());
            if (g_dbg) {
                const double l = sqrt((double)mcDot3(s.way, s.way));
                ++st.wayN, st.waySum += l;
                if (l > st.wayMax) st.wayMax = l;
                if (cut) ++st.wayCut;
            }
            // (more than 20 degrees in a frame: a cut to another view, not a turn)
            s.turn = (s.step[3] > 0.985f || s.step[3] < -0.985f) && s.dtMs >= MC_TURN_DT_MIN &&
                     s.dtMs <= MC_TURN_DT_MAX;
        }
        memcpy(prevBase, base, sizeof prevBase);
        prevFrame = g_frame, prevT = s.t;
    }
    if (g_dbg && perfNow() - st.t0 >= 10 * perfFreq()) turnLog(fs);
}

// The mod's keys for the seat, the sizes and the far HUD: once a frame, on the mod's own way and with mw4hook's
// interface alike.
static void vrKeys() {
    aaKeys(); // (the filters' own: Ctrl+F2 .. F4, aa.cpp)
    fpsKey(); // (Ctrl+F6, note.cpp)
    { // Ctrl+Home: the game camera becomes the head's current pose
        static bool was;
        // (with Alt: a monitor's picture is turned, mw5.cpp)
        bool down = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000) &&
                    (GetAsyncKeyState(VK_HOME) & 0x8000);
        if (down && !was) {
            g_vr.baseP00 = g_vr.baseP11 = 0;
            g_vr.recenter = true;
            Beep(900, 60);
        }
        was = down;
    }
    { // Ctrl + Up / Down: seat forward / back, Ctrl + Right / Left: seat up / down, 5 cm a press; saved at once
        static bool was[4];
        // with Shift: the near HUD panels up / down / right / left, 2 cm a press
        bool mod = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000),
             shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        const int keys[4] = {VK_UP, VK_DOWN, VK_RIGHT, VK_LEFT};
        for (int k = 0; k < 4; ++k) {
            bool down = mod && (GetAsyncKeyState(keys[k]) & 0x8000);
            if (down && !was[k]) {
                MechValues mv = vrValues();
                if (shift) {
                    if (k == 0) mv.panelY += 0.02f;
                    if (k == 1) mv.panelY -= 0.02f;
                    if (k == 2) mv.panelX += 0.02f;
                    if (k == 3) mv.panelX -= 0.02f;
                } else {
                    if (k == 0) mv.seatFwd += 0.05f;
                    if (k == 1) mv.seatFwd -= 0.05f;
                    if (k == 2) mv.seatUp += 0.05f;
                    if (k == 3) mv.seatUp -= 0.05f;
                }
                vrStoreValues(mv);
                if (shift)
                    logf("vr: panels %.2f m right, %.2f m up (saved)", mv.panelX, mv.panelY);
                else
                    logf("vr: seat %.2f m forward, %.2f m up (saved)", mv.seatFwd, mv.seatUp);
                Beep((k < 2 ? 700 : 1000) + (shift ? 300 : 0), 40);
            }
            was[k] = down;
        }
    }
    { // Ctrl+F10: this cockpit fits as it is - its values become its own profile, and the measure for the others
        static bool was;
        bool down = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_F10) & 0x8000);
        if (down && !was) {
            bool ok = mechStore(vrValues());
            logf(ok ? "mech: profile %d set by hand (the values in use)"
                    : "mech: no cockpit recognised now - nothing stored",
                 g_mechCur + 1);
            Beep(ok ? 1200 : 300, ok ? 60 : 200);
            if (ok) vrReadIni();
        }
        was = down;
    }
    { // Ctrl+Ins / Ctrl+Del: cockpit scale up / down by 5 % (larger = the cockpit looks smaller);
        // with Shift: the world's scale (larger = the world looks smaller, the ground nearer). Saved at once
        static bool was[2];
        bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000),
             shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        const int keys[2] = {VK_INSERT, VK_DELETE};
        for (int k = 0; k < 2; ++k) {
            bool down = ctrl && (GetAsyncKeyState(keys[k]) & 0x8000);
            if (down && !was[k]) {
                float w = (shift ? g_vr.worldScale : g_vr.cockpitScale) * (k == 0 ? 1.05f : 1 / 1.05f);
                if (w < 0.2f) w = 0.2f;
                if (w > 10.0f) w = 10.0f;
                if (shift) {
                    wchar_t b[32];
                    swprintf(b, 32, L"%.3f", w);
                    WritePrivateProfileStringW(L"vr", L"world_scale", b, (g_dir + L"mw4vr.ini").c_str());
                    vrReadIni();
                } else {
                    MechValues mv = vrValues();
                    mv.cockpitScale = w;
                    vrStoreValues(mv);
                }
                logf("vr: %s scale %.3f (saved)", shift ? "world" : "cockpit", w);
                Beep((shift ? 300 : 600) + (int)(w * 200 > 1400 ? 1400 : w * 200), 50);
            }
            was[k] = down;
        }
    }
    // Ctrl+PgUp: HUD farther, Ctrl+PgDn: nearer, Ctrl+End: at infinity; saved to mw4vr.ini at once
    {
        static bool was[3];
        bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
                    !(GetAsyncKeyState(VK_MENU) & 0x8000); // (with Alt: the cockpit mesh, mw5.cpp)
        const int keys[3] = {VK_PRIOR, VK_NEXT, VK_END};
        for (int k = 0; k < 3; ++k) {
            bool down = ctrl && (GetAsyncKeyState(keys[k]) & 0x8000);
            if (down && !was[k]) {
                float d = g_vr.hudDistance;
                if (k == 2)
                    d = 0;
                else if (d <= 0.1f)
                    d = k == 0 ? 0 : 200.0f; // from infinity, nearer starts at 200 m
                else
                    d = k == 0 ? d * 1.25f : d / 1.25f;
                if (d > 250.0f) d = 0; // beyond 250 m: infinity
                if (d != 0 && d < 1.0f) d = 1.0f;
                wchar_t b[32];
                swprintf(b, 32, L"%.2f", d);
                WritePrivateProfileStringW(L"vr", L"hud_distance_m", b, (g_dir + L"mw4vr.ini").c_str());
                vrReadIni(); // recomputes the shift from the saved value
                if (d == 0)
                    logf("vr: HUD at infinity (saved)");
                else
                    logf("vr: HUD at %.2f m (saved)", d);
                Beep(d == 0 ? 400 : 500 + (int)(d * 4 > 800 ? 800 : d * 4), 60);
            }
            was[k] = down;
        }
    }
    { // Ctrl+F9: the labels of both eyes' passes of the next frame -> mw4vr_labels.txt (diagnosis)
        static bool was;
        bool down = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_F9) & 0x8000);
        if (down && !was) {
            g_lblDump = true;
            Beep(900, 40);
        }
        was = down;
    }
}

void vrOnPresent(IDXGISwapChain *swap, int eye) {
    if (!g_vr.tried) {
        g_vr.tried = true;
        std::wstring p = g_dir + L"mw4vr.ini";
        if (!GetPrivateProfileIntW(L"vr", L"enabled", 0, p.c_str())) return;
        g_vrInitRunning = true; // the runtime's own D3D11 device must not be hooked
        g_vr.ok = vrInit(swap);
        g_vrInitRunning = false;
        if (g_vr.ok) {
            g_vrActive = true;
            g_eyeMode = 3; // alternate the eyes from now on
            if (s_tdDev) turnStart();
        } else {
            logf("vr: not started");
        }
    }
    if (!g_vr.ok) return;
    static DWORD lastIni;
    static int lastMech = -2;
    static bool lastMw5;
    // the [vr] values can be tuned while playing; another mech's values at once
    if (GetTickCount() - lastIni >= 2000 || lastMech != g_mechCur || lastMw5 != g_mechMw5) {
        lastIni = GetTickCount();
        lastMech = g_mechCur;
        lastMw5 = g_mechMw5; // (a cockpit of ours has a seat of its own)
        vrReadIni();
    }
    vrKeys();
    vrPollEvents();
    padFrame();
    e2eKeysStep(); // a test run's keys (e2e.cpp)
    if (!g_vr.running) return;

    // the pose the finished frame was rendered with (chosen by buildK from the poses located last time)
    g_srcCamActive = g_srcCam && g_camHooked && g_camCal;
    int renderedEye =
        g_srcCamActive ? (g_camEyeFrame == g_frame ? g_camEye : -1) : (g_kOn && g_kFrame == g_frame ? g_kEye : -1);
    XrPosef renderedPose = renderedEye >= 0 ? g_vr.used[renderedEye] : XrPosef{};
    bool renderedOk = renderedEye >= 0 && g_vr.usedOk[renderedEye];

    XrFrameState fs = {XR_TYPE_FRAME_STATE};
    DWORD waitT0 = GetTickCount();
    // (with world_turn the thread waits for the headset and begins and ends its frames; from here to the layers
    // told, this thread holds the lock)
    std::unique_lock<std::mutex> turnLock(s_turnM, std::defer_lock);
    if (s_turnOn) {
        {
            PerfScope perf(PF_WAIT);
            turnWait();
        }
        g_presWait = GetTickCount() - waitT0;
        turnLock.lock();
        // (chosen now and not when the last frame was told: then that frame still waited, with the one before it,
        // and the choice was always "the newest one's again" - every other frame was never shown)
        turnNextSet();
        fs = s_turnFs;
    } else {
        XrResult waited;
        {
            PerfScope perf(PF_WAIT);
            waited = paceWait(fs);
        }
        g_presWait = GetTickCount() - waitT0;
        if (!vrCheck(waited, "xrWaitFrame")) return;
        if (!vrCheck(g_vr.BeginFrame(g_vr.session, nullptr), "xrBeginFrame")) return;
    }
    // the layers are made while the runtime shows them - and while a video runs (rec.cpp), which is made of them:
    // a headset that nobody wears asks for no pictures
    const bool show = fs.shouldRender || recRunning();
    bool track = g_vr.tracking && g_P00 > 0 && g_P11 > 0;
    g_vrTracking = track;
    if (g_P00 > 0 && g_P11 > 0 && g_in3DSeen && (g_vr.baseP00 <= 0 || g_P00 < g_vr.baseP00 * 0.995f)) {
        g_vr.baseP00 = g_P00;
        g_vr.baseP11 = g_P11;
        logf("vr: layers span %.1f x %.1f degrees (the game's widest view)", 2 * atanf(1 / g_P00) * 57.29578f,
             2 * atanf(1 / g_P11) * 57.29578f);
    }
    g_hudLayerOn = track && g_srcCamActive && g_vr.hudLayer && g_vr.hudSc != XR_NULL_HANDLE && !g_menuMode;
    if (g_hudLayerOn) g_hudPx = 0;

    // the frame just finished goes to its eye (to both when it was rendered without an offset)
    ID3D11Texture2D *bb = nullptr;
    ID3D11DeviceContext *ctx = nullptr;
    g_dev->GetImmediateContext(&ctx);
    // (a test run, e2e.cpp, looks at the eyes' images also while the runtime wants none: a headset on nobody's head
    // loses the focus after some seconds, and the run stood still until somebody touched it)
    vrHoldStep();
    fadeKeep();
    const bool rec = recBegin(); // this frame's picture goes into the video (rec.cpp)
    if ((show || g_e2eOn) && SUCCEEDED(swap->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&bb)) && bb && ctx) {
        D3D11_TEXTURE2D_DESC bd;
        bb->GetDesc(&bd);
        D3D11_BOX box = {0, 0, 0, min(bd.Width, g_vr.w), min(bd.Height, g_vr.h), 1};
        bool bothNow = g_camBothFrame == g_frame && g_eyeTexFrame[0] == g_frame && g_eyeTexFrame[1] == g_frame;
        // a menu or a film is one flat picture: into both eyes' images at once. Taking turns, the screen in the
        // headset (it shows the left image) ran a frame behind the desktop - and showed the old scene for as long
        // as the game then took to bring its next frame
        if (g_menuMode || (g_srcCamActive && g_camEyeFrame != g_frame)) eye = -1;
        for (int e = 0; e < 2; ++e) {
            if (!bothNow && eye >= 0 && e != eye) continue;
            uint32_t idx = 0;
            XrSwapchainImageAcquireInfo ai = {XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
            if (XR_FAILED(vrAcquire(g_vr.sc[e], &ai, &idx))) continue;
            XrSwapchainImageWaitInfo wi = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            wi.timeout = XR_INFINITE_DURATION;
            vrWaitImage(g_vr.sc[e], &wi);
            if (bothNow) {
                D3D11_BOX eb = {0, 0, 0, min(g_eyeTexW, g_vr.w), min(g_eyeTexH, g_vr.h), 1};
                aaApply(ctx, g_eyeTex[e]); // the edges smoothed (aa.cpp)
                ID3D11Texture2D *black = g_holdA >= 1 ? vrHoldBlack(ctx, g_eyeTex[e]) : nullptr;
                ctx->CopySubresourceRegion(g_vr.img[e][idx].texture, 0, 0, 0, 0, black ? black : g_eyeTex[e], 0, &eb);
                turnMaskCopy(ctx, e, idx);
                if (rec) recImage(g_vr.sc[e], ctx, black ? black : g_eyeTex[e], true);
                if (track && g_vr.usedOk[e]) {
                    g_vr.layerPose[e] = g_vr.used[e];
                    g_vr.layerFov[e] = g_vr.usedFov[e];
                    g_vr.layerOk[e] = true;
                }
            } else {
                // ([vr] menu_3d: each eye has a picture of the menu of its own, lab.cpp)
                ID3D11Texture2D *pic = g_menuMode ? labEye(e, bb) : bb;
                ctx->CopySubresourceRegion(g_vr.img[e][idx].texture, 0, 0, 0, 0, pic, 0, &box);
                if (rec) recImage(g_vr.sc[e], ctx, pic, false);
            }
            if (!bothNow && track && renderedOk && e == renderedEye) {
                g_vr.layerPose[e] = renderedPose;
                g_vr.layerFov[e] = g_vr.usedFov[e];
                g_vr.layerOk[e] = true;
            }
            XrSwapchainImageReleaseInfo ri = {XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            vrRelease(g_vr.sc[e], &ri);
            g_vr.have[e] = true;
        }
        // a test run's line for this frame (e2e.cpp); one flat picture (a menu's screen) has no pair of eyes
        if (bothNow)
            e2eFrame(ctx, g_eyeTex[0], g_eyeTex[1]);
        else if (g_menuMode)
            e2eFrame(ctx, bb, nullptr);
        // diagnosis pictures (shot.cpp): what went to the eyes just now, and the HUD layer's image
        shotFrame(ctx, bothNow ? g_eyeTex[0] : bb, bothNow ? g_eyeTex[1] : nullptr,
                  (g_hudLayerOn && g_hudTex && g_hudDrawnFrame == g_frame) ? g_hudTex : nullptr,
                  bothNow ? "both eyes of this frame" : "one picture, no eye pair in this frame");
    }
    // the HUD drawn in this frame
    if (ctx && g_hudLayerOn && g_hudTex && g_hudDrawnFrame == g_frame) mw5HighlightDraw(ctx); // the chosen part's frame
    if (ctx && g_hudLayerOn && g_hudTex && g_hudDrawnFrame == g_frame)
        // for the own cockpit's monitors - not while a paused battle's menu is up or coming up: the HUD's image
        // is that menu then (a dark blue sheet), and the monitors keep what they showed when the battle stopped
        if (!g_fadeMenu && !(vrEscLately() && g_escOpens)) mw5HudCopy(ctx, g_hudTex);
    if (ctx && g_hudLayerOn && g_hudTex && g_hudDrawnFrame == g_frame) fadeProbe(ctx, g_hudTex);
    if (ctx && g_hudLayerOn && g_hudTex && g_hudDrawnFrame == g_frame) wideProbe(ctx, g_hudTex);
    if (ctx && show && g_hudLayerOn && g_hudTex && g_hudDrawnFrame == g_frame) {
        uint32_t idx = 0;
        XrSwapchainImageAcquireInfo ai = {XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        if (XR_SUCCEEDED(vrAcquire(g_vr.hudSc, &ai, &idx))) {
            XrSwapchainImageWaitInfo wi = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            wi.timeout = XR_INFINITE_DURATION;
            vrWaitImage(g_vr.hudSc, &wi);
            D3D11_BOX hb = {0, 0, 0, min(g_hudTexW, hudWideW(g_vr.w)), min(g_hudH, g_vr.h), 1};
            ctx->CopySubresourceRegion(g_vr.hudImg[idx].texture, 0, 0, 0, 0, g_hudTex, 0, &hb);
            // (not under a paused battle's menu: it lies where the cross-hair is, and would be taken apart with it)
            g_crossShown = !g_fadeMenu && vrCrossImage(ctx, g_vr.hudImg[idx].texture, g_hudTex, hb.right, hb.bottom);
            noteDraw(ctx, g_vr.hudImg[idx].texture, min(g_hudW, g_vr.w), hb.bottom); // a note of ours (note.cpp)
            fpsDraw(ctx, g_vr.hudImg[idx].texture, min(g_hudW, g_vr.w), hb.bottom);
            if (g_holdA > 0) { // the black sheet's pixels (the HUD is not shown from this image meanwhile)
                uint32_t px[HOLD_PX * HOLD_PX];
                for (uint32_t &p : px) p = (uint32_t)(g_holdA * 255.0f + 0.5f) << 24;
                D3D11_BOX pb = {0, 0, 0, HOLD_PX, HOLD_PX, 1};
                ctx->UpdateSubresource(g_vr.hudImg[idx].texture, 0, &pb, px, HOLD_PX * 4, 0);
            }
            helpDraw(ctx, g_vr.hudImg[idx].texture, min(g_hudW, g_vr.w), hb.bottom, g_vr.hudLeft, g_vr.hudRight,
                     g_vr.hudTop, g_vr.hudBottom);
            // a video (rec.cpp) gets the image as it is now; its red light is for the headset alone
            if (rec) recImage(g_vr.hudSc, ctx, g_vr.hudImg[idx].texture, false);
            recLight(ctx, g_vr.hudImg[idx].texture, min(g_hudW, g_vr.w), hb.bottom);
            XrSwapchainImageReleaseInfo ri = {XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            vrRelease(g_vr.hudSc, &ri);
            if (!g_vr.hudHave)
                logf("vr: HUD layer running (edge strips at %.1f m, the middle at %.1f m)", g_vr.hudNear,
                     g_vr.hudDistance);
            g_vr.hudHave = true;
        }
    }
    if (bb) bb->Release();
    if (ctx) ctx->Release();

    XrCompositionLayerQuad quads[2] = {};
    XrCompositionLayerQuad hq[32] = {};
    const XrCompositionLayerBaseHeader *layers[40];
    uint32_t nl = 0;
    XrCompositionLayerProjectionView pv[2] = {{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW},
                                              {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
    XrCompositionLayerProjection proj = {XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    bool battle = !g_srcCamActive || (g_camEyeFrame != ~0u && g_frame - g_camEyeFrame < 30 && !g_menuMode);
    mechOnPresent(battle && track && g_srcCamActive, g_vr.baseP00 > 0 && g_P00 > g_vr.baseP00 * 1.05f);
    XrCompositionLayerQuad menuQ = {XR_TYPE_COMPOSITION_LAYER_QUAD};
    if (track && !battle && show && g_vr.have[0]) {
        // menus and films: the frame went to both eyes' images; one of them as a screen 3 m away
        float D = 3.0f, W = 3.6f;
        menuQ.space = g_vr.space;
        menuQ.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
        menuQ.subImage.swapchain = g_vr.sc[0];
        menuQ.subImage.imageRect.extent = {(int32_t)g_vr.w, (int32_t)g_vr.h};
        XrQuaternionf rq = g_vr.haveRef ? g_vr.ref.orientation : XrQuaternionf{0, 0, 0, 1};
        XrVector3f rp = g_vr.haveRef ? g_vr.ref.position : XrVector3f{0, 0, 0};
        XrVector3f o = qrot(rq, {0, 0, -D});
        menuQ.pose.orientation = rq;
        menuQ.pose.position = {rp.x + o.x, rp.y + o.y, rp.z + o.z};
        menuQ.size = {W, W * g_vr.h / (float)g_vr.w};
        // ([vr] menu_3d: each eye has its own picture of the menu, lab.cpp - the screen shows each eye its own. With
        // one image for both, the relief was gone from the first battle on: from then on the head is tracked, and
        // the menus go this way.)
        // The two images are shown as they are where the head is not tracked (below): each on a screen of its own
        // before its eye, ipd_m apart, [vr] screen_width wide and screen_distance away - the pictures are made for
        // that screen (lab.cpp), and on one screen of another size, with both images in one place, the relief was
        // there but weaker than before the first battle. The screens stand in the room, at the reference.
        static XrCompositionLayerQuad menuR;
        if (labEyes2() && g_vr.have[1]) {
            const float Dm = g_vr.distance > 0.1f ? g_vr.distance : 2.5f, Wm = g_vr.width > 0.1f ? g_vr.width : W;
            menuQ.size = {Wm, Wm * g_vr.h / (float)g_vr.w};
            menuR = menuQ;
            menuQ.eyeVisibility = XR_EYE_VISIBILITY_LEFT;
            menuR.eyeVisibility = XR_EYE_VISIBILITY_RIGHT;
            menuR.subImage.swapchain = g_vr.sc[1];
            const XrVector3f ol = qrot(rq, {-0.5f * g_vr.ipd, 0, -Dm}), orr = qrot(rq, {0.5f * g_vr.ipd, 0, -Dm});
            menuQ.pose.position = {rp.x + ol.x, rp.y + ol.y, rp.z + ol.z};
            menuR.pose.position = {rp.x + orr.x, rp.y + orr.y, rp.z + orr.z};
            layers[nl++] = (const XrCompositionLayerBaseHeader *)&menuQ;
            layers[nl++] = (const XrCompositionLayerBaseHeader *)&menuR;
        } else
            layers[nl++] = (const XrCompositionLayerBaseHeader *)&menuQ;
    }
    if (track && battle && show && g_vr.layerOk[0] && g_vr.layerOk[1] && g_vr.have[0] && g_vr.have[1]) {
        for (int e = 0; e < 2; ++e) {
            pv[e].pose = g_vr.layerPose[e];
            // the mech turned since this eye's image was drawn: the image turns with it (about the reference),
            // so both eyes show the world in one place again
            if (g_vr.mechReproject && g_camBothFrame != g_frame && g_srcCamActive && renderedEye >= 0 &&
                e != renderedEye && g_camEyeBaseOk[0] && g_camEyeBaseOk[1] && g_vr.haveRef) {
                const float *Bn = g_camEyeBase[renderedEye], *Be = g_camEyeBase[e], *A = g_camA;
                float Dl[9], T1[9], Dv[9];
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j)
                        Dl[i * 3 + j] = Bn[0 * 4 + i] * Be[0 * 4 + j] + Bn[1 * 4 + i] * Be[1 * 4 + j] +
                                        Bn[2 * 4 + i] * Be[2 * 4 + j];
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j)
                        T1[i * 3 + j] =
                            A[0 * 3 + i] * Dl[0 * 3 + j] + A[1 * 3 + i] * Dl[1 * 3 + j] + A[2 * 3 + i] * Dl[2 * 3 + j];
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j)
                        Dv[i * 3 + j] =
                            T1[i * 3 + 0] * A[0 * 3 + j] + T1[i * 3 + 1] * A[1 * 3 + j] + T1[i * 3 + 2] * A[2 * 3 + j];
                const float sg[3] = {1, 1, -1};
                float Dx[9];
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j) Dx[i * 3 + j] = sg[i] * Dv[i * 3 + j] * sg[j];
                XrQuaternionf dq = qfromm(Dx);
                if (dq.w > 0.94f || dq.w < -0.94f) { // less than 40 degrees: a turn, not a cut
                    XrQuaternionf rq = g_vr.ref.orientation;
                    XrQuaternionf wq = qmul(qmul(rq, dq), qconj(rq));
                    XrVector3f dp = {pv[e].pose.position.x - g_vr.ref.position.x,
                                     pv[e].pose.position.y - g_vr.ref.position.y,
                                     pv[e].pose.position.z - g_vr.ref.position.z};
                    XrVector3f np = qrot(wq, dp);
                    pv[e].pose.orientation = qmul(wq, pv[e].pose.orientation);
                    pv[e].pose.position = {g_vr.ref.position.x + np.x, g_vr.ref.position.y + np.y,
                                           g_vr.ref.position.z + np.z};
                }
            }
            pv[e].fov = g_vr.layerFov[e];
            pv[e].subImage.swapchain = g_vr.sc[e];
            pv[e].subImage.imageRect.extent = {(int32_t)g_vr.w, (int32_t)g_vr.h};
        }
        proj.space = g_vr.space;
        proj.viewCount = 2;
        proj.views = pv;
        layers[nl++] = (const XrCompositionLayerBaseHeader *)&proj;
    }
    for (int e = 0; e < 2 && !track; ++e) {
        if (!g_vr.have[e] || !show) continue;
        XrCompositionLayerQuad &q = quads[e];
        q.type = XR_TYPE_COMPOSITION_LAYER_QUAD;
        q.space = g_vr.space;
        q.eyeVisibility = e == 0 ? XR_EYE_VISIBILITY_LEFT : XR_EYE_VISIBILITY_RIGHT;
        q.subImage.swapchain = g_vr.sc[e];
        q.subImage.imageRect.extent = {(int32_t)g_vr.w, (int32_t)g_vr.h};
        q.pose.orientation.w = 1;
        // each eye's quad centred in front of that eye: what both images show at the same place lies at infinity
        q.pose.position = {(e == 0 ? -0.5f : 0.5f) * g_vr.ipd, 0.0f, -g_vr.distance};
        q.size = {g_vr.width, g_vr.width * g_vr.h / (float)g_vr.w};
        layers[nl++] = (const XrCompositionLayerBaseHeader *)&q;
    }
    // the HUD: three strips of its image as quads fixed to the mech (the reference pose), each spanning
    // the game's field of view from there - the top and bottom strips (panels, radar) near, in the
    // cockpit; the middle (cross-hair, target marks) far ahead
    if (nl && battle && g_hudLayerOn && g_vr.hudHave && g_vr.haveRef && show && g_hudDrawnFrame + 3 >= g_frame) {
        // rectangles of the HUD image (u0 v0 u1 v1): the far middle first, then the near frame around it -
        // top and bottom strips over the whole width, the side columns between them
        float T = g_vr.hudTop, B = g_vr.hudBottom, L = g_vr.hudLeft, R = g_vr.hudRight;
        float far_ = g_vr.hudDistance > 0.1f ? g_vr.hudDistance : 200.0f;
        // the cockpit's sway for the near frame: view space (z forward, game metres) -> the runtime's (z back, metres)
        XrQuaternionf swq = {0, 0, 0, 1};
        XrVector3f swt = {0, 0, 0};
        if (g_swayValid) {
            const float sg[3] = {1, 1, -1};
            float Rx[9];
            for (int a = 0; a < 3; ++a)
                for (int c = 0; c < 3; ++c) Rx[a * 3 + c] = sg[a] * g_swayR[a * 3 + c] * sg[c];
            swq = qfromm(Rx);
            float k = g_swayGain / g_vr.cockpitScale;
            swt = {g_swayT[0] * k, g_swayT[1] * k, -g_swayT[2] * k};
        }
        float p0 = g_vr.baseP00 > 0 ? g_vr.baseP00 : g_P00, p1 = g_vr.baseP11 > 0 ? g_vr.baseP11 : g_P11;
        // which parts of the HUD image are shown where (core.h)
        McHud hd = {};
        hd.T = T, hd.B = B, hd.L = L, hd.R = R;
        // the HUD image's right edge: beyond 1 where the layer texture is wider than the picture (hud.cpp)
        hd.UR = hudWide() ? (float)min(g_hudTexW, hudWideW(g_vr.w)) / (float)g_hudW : 1.0f;
        if (g_hudCamFrame == g_frame && g_hudW && g_hudH)
            for (int i = 0; i < g_hudCamN && i < MC_CAMS; ++i) { // the small cameras' windows
                const HudCamRect &r = g_hudCams[i];
                float *o = hd.cam[hd.nCam++];
                o[0] = (float)r.x / g_hudW, o[1] = (float)r.y / g_hudH, o[2] = (float)(r.x + r.w) / g_hudW,
                o[3] = (float)(r.y + r.h) / g_hudH;
            }
        hd.margin = g_vr.zoomWinMargin;
        // the own cockpit's monitors show the near frame, its glass what no monitor shows; the rest stays, far
        static GlassItem gi[MC_GLASSES];
        int ng = mw5GlassItems(gi);
        hd.screens = mw5ScreensOn() || ng > 0;
        if (hd.screens) {
            hd.nSpan = mw5ScreensOn() ? mw5TopSpans(T, hd.span) : 0;
            hd.leftAlt = mw5ScreensOn() ? mw5LeftAltBottom(L) : 0; // the lance orders' menu is on a monitor
            mw5MonitorLists(hd, T);
            for (int g = 0; g < ng; ++g) {
                float *r = gi[g].rc;
                if (r[2] >= 1.0f && hd.UR > r[2])
                    r[2] = hd.UR; // at the picture's right edge: with what the wide HUD adds there
                memcpy(hd.glass[hd.nGlass++], r, sizeof hd.glass[0]);
                mcTopSpan(hd.span, hd.nSpan, r, T);
                if (r[1] < T) { // the lists with what hangs below them (the lance menu, the weapons): not the far
                                // columns' any more
                    // one that reaches below the strip and into the middle (the weapon list's frame begins left of
                    // hud_right): the middle ends where it begins - middle and columns are shown alike here
                    if (r[3] > T + 0.01f && r[0] > 0.5f && r[0] < hd.R) hd.R = r[0];
                    if (r[3] > T + 0.01f && r[2] < 0.5f && r[2] > hd.L) hd.L = r[2];
                    hd.leftAlt = mcLeftAlt(r, hd.L, hd.leftAlt);
                    hd.rightAlt = mcRightAlt(r, hd.R, hd.rightAlt);
                }
            }
            hd.leftAlt = max(hd.leftAlt, mw5LanceHold()); // (a menu just opened: mw5.h)
        }
        memcpy(hd.twist, g_vr.twist, sizeof hd.twist);
        hd.twistDv = g_vr.twistDv;
        if (g_wideFrame != ~0u && g_frame - g_wideFrame <= 3) // (core.h: not with a window in its rows)
            hd.wide[0] = g_wideBand[0], hd.wide[1] = g_wideBand[1];
        static McRects hq_;
        // (beside the world's layer; and the cross-hair's own layer, where there is one, takes a place too)
        mcHudRects(hd, hq_, MC_SHOWN - (g_crossShown && g_crossSc != XR_NULL_HANDLE ? 1 : 0));
        { // (told when it changes: a band found is not always a band shown)
            static int was = -1;
            const int now = !(hd.wide[1] > hd.wide[0]) ? 0 : mcWideFree(hd) ? 1 : 2;
            if (now != was && (now || was > 0))
                logf("hud: frame %u: the band is %s (%d parts, %d windows, %d on the glass)", g_frame,
                     now == 1 ? "shown in one piece"
                     : now    ? "left cut up - a window lies in its rows"
                              : "gone",
                     hq_.n, hd.nCam, hd.nGlass);
            was = now;
        }
        float(*rc)[5] = hq_.rc;
        int nr = hq_.n;
        // a battle's first pictures (the answer comes a frame late, and the first frame can last long): no HUD yet
        // held back, or coming up: our black sheet over the whole view - unless the game's own fade sheet is the
        // darker one by now (a battle that begins with a flight around the mech fades in for seconds)
        if (g_holdA > 0 && !(g_holdA < 1 && g_fadeA > g_holdA)) {
            rc[0][0] = 2.0f / g_vr.w, rc[0][1] = 2.0f / g_vr.h, rc[0][2] = (HOLD_PX - 2.0f) / g_vr.w,
            rc[0][3] = (HOLD_PX - 2.0f) / g_vr.h, rc[0][4] = 5;
            nr = 1;
        } else if (g_fadeStage && (g_fadeKnownFrame == ~0u || g_frame - g_fadeKnownFrame > 4))
            nr = 0;
        else if (g_fadeA > 0) { // the game's fade sheet: over the whole view, the HUD not
            float du = 3.0f / g_vr.w, dv = 3.0f / g_vr.h;
            rc[0][0] = g_fadePts[g_fadePt][0] - du, rc[0][1] = g_fadePts[g_fadePt][1] - dv,
            rc[0][2] = g_fadePts[g_fadePt][0] + du, rc[0][3] = g_fadePts[g_fadePt][1] + dv, rc[0][4] = 5;
            nr = 1;
        } else if (g_fadeMenu) { // a paused battle's menu: the whole HUD image, one screen
            // Not an image that still has the HUD under the sheet (the menu's first frames, before the sheet's draw is
            // found): the cross-hair and its marks stood there, blue, for a moment. Nothing is shown for those frames -
            // but the menu is not held back for ever where the sheet's draw cannot be found.
            static unsigned since = ~0u, lastMenu = ~0u;
            if (lastMenu == ~0u || g_frame - lastMenu > 1) since = g_frame;
            lastMenu = g_frame;
            nr = 0;
            if (g_sheetCleanFrame == g_hudDrawnFrame || g_frame - since > 12) {
                rc[0][0] = 0, rc[0][1] = 0, rc[0][2] = 1, rc[0][3] = 1, rc[0][4] = 6;
                nr = 1;
            }
        }
        { // Esc was pressed a moment ago: the menu of a paused battle comes up. Its sheet fades in from nothing, and
            // until it can be told (some frames) the menu's lines stood small in the far middle with the cross-hair, in
            // wrong colours. No HUD for those moments; without a menu after them it is there again.
            if (vrEscLately() && !g_fadeMenu && !(g_fadeA > 0)) nr = 0;
        }
        // The keys' page (help.cpp) lies in the far middle of the HUD's picture - and over whatever part of the
        // HUD has its place there. Cut up like the HUD, the page had holes where such a part is shown elsewhere
        // (the radar on a monitor), and the cross-hair's layer and the compass stood before its text. While it is
        // up: the page alone, as one piece. (The monitors keep their pictures: they are not made of this image.)
        UINT pageBox[4];
        const bool page = nr > 0 && !(g_fadeA > 0) && !g_fadeMenu && !(g_holdA > 0) && helpBox(pageBox);
        if (page) {
            rc[0][0] = (float)pageBox[0] / g_vr.w, rc[0][1] = (float)pageBox[1] / g_vr.h;
            rc[0][2] = (float)pageBox[2] / g_vr.w, rc[0][3] = (float)pageBox[3] / g_vr.h, rc[0][4] = MC_FAR;
            nr = 1;
        }
        bool crossNow = g_crossShown && g_crossSc != XR_NULL_HANDLE && nr > 0 && !(g_fadeA > 0) && !g_fadeMenu &&
                        !(g_holdA > 0) && !page;
        for (int i = 0; i < nr; ++i) {
            float u0 = rc[i][0], v0 = rc[i][1], u1 = rc[i][2], v1 = rc[i][3];
            bool isFar = rc[i][4] == 1 || rc[i][4] >= 3, opaque = rc[i][4] == 2 || rc[i][4] == 3;

            if (rc[i][4] != 5 && (u1 - u0 < 0.005f || v1 - v0 < 0.005f)) continue;
            // what every runtime shows at least (Virtual Desktop: no more); with more, xrEndFrame fails and the picture
            // stands still. One is kept for the cross-hair.
            if (nl >= VR_LAYERS - (crossNow ? 1u : 0u)) {
                static bool told;
                if (!told) logf("vr: more than %u layers - %d parts of the HUD left out", (unsigned)VR_LAYERS, nr - i);
                told = true;
                break;
            }
            if (rc[i][4] >=
                MC_GLASS) { // on the cockpit's glass: where its part's middle is seen from the seat, facing the seat
                bool solid = rc[i][4] >= MC_GLASS_OPAQUE;
                const GlassItem &it = gi[(int)rc[i][4] - (solid ? MC_GLASS_OPAQUE : MC_GLASS)];
                float gp[3], gq[4], gd = it.fixed ? far_ : it.dist;
                mcGlassPose(it.right, it.up, gd, gp, gq);
                float mu = mcGlassScale(it.width, gd, it.base[2] - it.base[0]), mv = mu * (float)g_vr.h / (float)g_vr.w;
                XrQuaternionf lq = {gq[0], gq[1], gq[2], gq[3]};
                XrVector3f off = qrot(lq, XrVector3f{mu * 0.5f * (u0 + u1 - it.base[0] - it.base[2]),
                                                     -mv * 0.5f * (v0 + v1 - it.base[1] - it.base[3]), 0});
                XrVector3f local = {gp[0] + off.x, gp[1] + off.y, gp[2] + off.z};
                XrQuaternionf qo = qmul(g_vr.ref.orientation, lq);
                if (g_swayValid && !it.fixed) { // it moves with the cockpit
                    XrVector3f l2 = qrot(swq, local);
                    local = {l2.x + swt.x, l2.y + swt.y, l2.z + swt.z};
                    qo = qmul(g_vr.ref.orientation, qmul(swq, lq));
                }
                XrVector3f wpos = qrot(g_vr.ref.orientation, local);
                XrCompositionLayerQuad &q = hq[i];
                q.type = XR_TYPE_COMPOSITION_LAYER_QUAD;
                q.layerFlags = solid ? 0 : XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
                q.space = g_vr.space;
                q.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
                q.subImage.swapchain = g_vr.hudSc;
                q.subImage.imageRect.offset = {(int32_t)(u0 * g_vr.w), (int32_t)(v0 * g_vr.h)};
                q.subImage.imageRect.extent = {(int32_t)((u1 - u0) * g_vr.w), (int32_t)((v1 - v0) * g_vr.h)};
                q.pose.orientation = qo;
                q.pose.position = {g_vr.ref.position.x + wpos.x, g_vr.ref.position.y + wpos.y,
                                   g_vr.ref.position.z + wpos.z};
                q.size = {mu * (u1 - u0), mv * (v1 - v0)};
                layers[nl++] = (const XrCompositionLayerBaseHeader *)&q;
                continue;
            }
            float D = isFar ? far_ : g_vr.hudNear;
            float sc =
                isFar ? 1.0f : g_vr.hudPanelScale; // the middle spans the game's view: marks stay on their targets
            XrCompositionLayerQuad &q = hq[i];
            q.type = XR_TYPE_COMPOSITION_LAYER_QUAD;
            q.layerFlags = opaque ? 0 : XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
            q.space = g_vr.space;
            q.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
            q.subImage.swapchain = g_vr.hudSc;
            q.subImage.imageRect.offset = {(int32_t)(u0 * g_vr.w), (int32_t)(v0 * g_vr.h)};
            q.subImage.imageRect.extent = {(int32_t)((u1 - u0) * g_vr.w), (int32_t)((v1 - v0) * g_vr.h)};
            float W = sc * 2 * D / p0, H = sc * 2 * D / p1;
            XrVector3f local = {0.5f * W * ((u0 + u1) - 1), 0.5f * H * (1 - (v0 + v1)), -D};
            XrQuaternionf qo = g_vr.ref.orientation;
            if (!isFar) local.x += g_vr.panelX, local.y += g_vr.panelY;
            // The torso mark belongs to the cross-hair. While that is shown smaller in a layer of its own, the mark
            // is as much smaller and as much nearer to it - one sight, not a large mark under a small cross-hair.
            // Otherwise it is shown higher, clear of the dashboard.
            const bool twistSmall = rc[i][4] == 4 && crossNow && g_vr.crossScale < 0.995f && g_vr.w && g_vr.h;
            if (twistSmall) {
                const float cu = (g_crossX + 0.5f * g_crossW) / g_vr.w, cv = (g_crossY + 0.5f * g_crossH) / g_vr.h;
                const float cx = 0.5f * W * (2 * cu - 1), cy = 0.5f * H * (1 - 2 * cv);
                local.x = cx + (local.x - cx) * g_vr.crossScale, local.y = cy + (local.y - cy) * g_vr.crossScale;
            } else if (rc[i][4] == 4) {
                local.y -= g_vr.twistDv * H;
            }
            if (!isFar && g_swayValid) { // the near frame moves with the cockpit
                XrVector3f l2 = qrot(swq, local);
                local = {l2.x + swt.x, l2.y + swt.y, l2.z + swt.z};
                qo = qmul(g_vr.ref.orientation, swq);
            }
            XrVector3f wpos = qrot(g_vr.ref.orientation, local);
            q.pose.orientation = qo;
            q.pose.position = {g_vr.ref.position.x + wpos.x, g_vr.ref.position.y + wpos.y,
                               g_vr.ref.position.z + wpos.z};
            // the zoom window smaller, about its centre
            float ws = rc[i][4] == 3 ? g_vr.zoomWinScale : twistSmall ? g_vr.crossScale : 1.0f;
            q.size = {W * (u1 - u0) * ws, H * (v1 - v0) * ws};
            if (rc[i][4] ==
                6) { // straight ahead of the mech, as far as the near panels: nothing of the cockpit before it
                float Dm = g_vr.hudNear, Wm = g_vr.menuScale * 2 * Dm / p0, Hm = g_vr.menuScale * 2 * Dm / p1;
                XrVector3f c = qrot(g_vr.ref.orientation, XrVector3f{0, 0, -Dm});
                q.pose.orientation = g_vr.ref.orientation;
                q.pose.position = {g_vr.ref.position.x + c.x, g_vr.ref.position.y + c.y, g_vr.ref.position.z + c.z};
                q.size = {Wm, Hm};
            }
            if (rc[i][4] == 5) { // straight ahead of the mech, many times the view
                XrVector3f c = qrot(g_vr.ref.orientation, XrVector3f{0, 0, -D});
                q.pose.position = {g_vr.ref.position.x + c.x, g_vr.ref.position.y + c.y, g_vr.ref.position.z + c.z};
                q.size = {40 * D, 40 * D};
            }
            layers[nl++] = (const XrCompositionLayerBaseHeader *)&q;
        }
        static XrCompositionLayerQuad cq;
        if (crossNow &&
            nl < VR_LAYERS) { // the cross-hair: where its part lies in the far middle, smaller about its own middle
            cq = {XR_TYPE_COMPOSITION_LAYER_QUAD};
            float u0 = (float)g_crossX / g_vr.w, v0 = (float)g_crossY / g_vr.h,
                  u1 = (float)(g_crossX + g_crossW) / g_vr.w, v1 = (float)(g_crossY + g_crossH) / g_vr.h;
            float W = 2 * far_ / p0, H = 2 * far_ / p1;
            XrVector3f wpos =
                qrot(g_vr.ref.orientation, XrVector3f{0.5f * W * ((u0 + u1) - 1), 0.5f * H * (1 - (v0 + v1)), -far_});
            cq.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
            cq.space = g_vr.space;
            cq.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
            cq.subImage.swapchain = g_crossSc;
            cq.subImage.imageRect.extent = {(int32_t)g_crossW, (int32_t)g_crossH};
            cq.pose.orientation = g_vr.ref.orientation;
            cq.pose.position = {g_vr.ref.position.x + wpos.x, g_vr.ref.position.y + wpos.y,
                                g_vr.ref.position.z + wpos.z};
            cq.size = {W * (u1 - u0) * g_vr.crossScale, H * (v1 - v0) * g_vr.crossScale};
            layers[nl++] = (const XrCompositionLayerBaseHeader *)&cq;
        }
    }
    if (rec) recFrame(g_imm, layers, nl); // what the headset is about to show, into the video (rec.cpp)
    XrTime nextShown; // when the frame the game renders now is shown first
    if (s_turnOn) {
        // the thread hands them over, from its next frame on
        // (From the mech's seat, and with [vr] world_outside from outside too - the third person, a mission's
        // intro and end: there the world is turned with the camera, not shifted, and what is near stays,
        // turnPublish.)
        bool turnable = battle && track && g_srcCamActive && !g_menuMode &&
                        ((g_mechSeated && !g_mechSeat.outside) || s_tOutside > 0) && g_camBothFrame == g_frame &&
                        g_camEyeFrame == g_frame && g_camEyeBaseOk[0];
        turnPublish(layers, nl, turnable, fs, g_camEyeBase[0], g_camA);
        // (the latest frame of the thread is about a period ahead of now; a frame of the game reaches the headset
        // s_turnLag after it began)
        XrDuration lag = (XrDuration)(s_turnLag * 1e6);
        if (lag < fs.predictedDisplayPeriod) lag = fs.predictedDisplayPeriod;
        if (lag > 4 * fs.predictedDisplayPeriod) lag = 4 * fs.predictedDisplayPeriod;
        nextShown = fs.predictedDisplayTime + lag;
        turnLock.unlock();
        paceReset();
    } else {
        XrFrameEndInfo ei = {XR_TYPE_FRAME_END_INFO};
        ei.displayTime = fs.predictedDisplayTime;
        ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        ei.layerCount = nl;
        ei.layers = layers;
        XrResult endR;
        {
            PerfScope perf(PF_END);
            endR = g_vr.EndFrame(g_vr.session, &ei);
        }
        bool ended = vrCheck(endR, "xrEndFrame");
        if (ended && nl > 0)
            paceEnded(fs);
        else
            paceReset(); // nothing shown: the next frame begins anew
        // (shown one period later - two at half rate)
        nextShown = fs.predictedDisplayTime + fs.predictedDisplayPeriod * (s_pace.half ? 2 : 1);
    }
    // poses for the next frame (rendered now)
    if (track && fs.predictedDisplayTime > 0)
        vrLocate(nextShown);
    else
        g_vrPoseOk[0] = g_vrPoseOk[1] = false;
    s_turnFrameT0 = perfNow();
    if (++g_vr.frames == 1) logf("vr: first frame submitted");
}

// after buildK: the pose this frame is rendered with, for its layer at the next Present
void vrAfterBuildK() {
    if (!g_vr.ok) return;
    bool src = g_srcCamActive && g_eyeMode;
    if (!src && !g_kOn) return;
    int only = src ? (eyeSign() > 0 ? 1 : 0) : g_kEye;
    for (int e = 0; e < 2; ++e) {
        if (!(src && g_doubleDraw) && e != only) continue; // both eyes may be drawn in the coming frame
        g_vr.usedOk[e] = g_vrTracking && g_vrPoseOk[e] && g_vr.nextOk[e];
        if (!g_vr.usedOk[e]) continue;
        g_vr.used[e] = g_vr.next[e];
        if (g_srcCamActive) { // drawn with the game's projection
            float p0 = g_vr.baseP00 > 0 ? g_vr.baseP00 : g_P00, p1 = g_vr.baseP11 > 0 ? g_vr.baseP11 : g_P11;
            float zs = (g_vr.baseP00 > 0 && g_P00 > g_vr.baseP00 * 1.05f) ? g_vr.zoomScale : 1.0f; // zoomed in
            float ax = atanf(zs / p0), ay = atanf(zs / p1);
            g_vr.usedFov[e] = {-ax, ax, ay, -ay};
        } else {
            g_vr.usedFov[e] = {atanf(g_vrFov[e][0]), atanf(g_vrFov[e][1]), atanf(g_vrFov[e][2]), atanf(g_vrFov[e][3])};
        }
    }
}

// ---------------------------------------------------------------------------------------------
// mw4hook's own interface (api.cpp): the renderer draws both eyes into our swap chains' images itself. Here is
// the session for that, a frame's beginning (the wait for the headset's rhythm, the eyes' views, the images) and
// its end (the images go to the headset).

// [vr] enabled=3: mw4hook reads its window's kind (mw4hook.ini, [display] mode) at the start, before anybody knows
// whether a headset is there - and the two want it differently: on the monitor the picture over the whole screen
// (borderless), in the headset a window of the shape the HUD's parts are laid out for (windowed, [display]
// resolution). A window made larger afterwards keeps the resolution's shape (tried: 2160 x 2160 on a screen of
// 3840 x 2160). So where the kind is the other one's, it is written and the game started anew, once: the first
// frame, an intro at most is lost. [vr] auto_display=0: not. Not in a run started by code (a test's).
static void vrAutoDisplay(bool headset, const std::wstring &ini) {
    wchar_t t[32];
    if (g_e2eOn || GetEnvironmentVariableW(L"MW4HOOK_IA", t, 32) || GetLastError() != ERROR_ENVVAR_NOT_FOUND) return;
    if (!GetPrivateProfileIntW(L"vr", L"auto_display", 1, ini.c_str())) return;
    const std::wstring hook = g_dir + L"mw4hook.ini";
    const wchar_t *want = headset ? L"windowed" : L"borderless", *other = headset ? L"borderless" : L"windowed";
    GetPrivateProfileStringW(L"display", L"mode", L"", t, 32, hook.c_str());
    if (_wcsicmp(t, other) != 0) return; // (as wanted already, or a kind of the user's own: left alone)
    if (GetEnvironmentVariableW(L"MW4VR_RESTARTED", t, 32)) {
        logf("vr: [vr] auto_display - mw4hook.ini's [display] mode is still '%ls' after a start anew: left as it is",
             other);
        return;
    }
    wchar_t exe[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    if (!WritePrivateProfileStringW(L"display", L"mode", want, hook.c_str())) {
        logf("vr: [vr] auto_display - mw4hook.ini cannot be written (error %lu): the window stays '%ls'", GetLastError(),
             other);
        return;
    }
    std::wstring cmd = GetCommandLineW();
    STARTUPINFOW si = {sizeof si};
    PROCESS_INFORMATION pi = {};
    SetEnvironmentVariableW(L"MW4VR_RESTARTED", L"1");
    if (!CreateProcessW(exe, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        logf("vr: [vr] auto_display - mw4hook.ini's [display] mode is '%ls' now, but the game could not be started "
             "anew (error %lu): it takes effect at the next start",
             want, GetLastError());
        return;
    }
    logf("vr: [vr] auto_display - %s: mw4hook.ini's [display] mode set from '%ls' to '%ls', the game starts anew",
         headset ? "a headset is there" : "no headset", other, want);
    CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    TerminateProcess(GetCurrentProcess(), 0);
}

static bool s_apiAuto; // [vr] render_height=auto: the eyes' pictures as large as the runtime recommends
bool vrApiInit(ID3D11Device *dev, ID3D11DeviceContext *ctx) {
    if (g_vr.tried) return g_vr.ok;
    g_vr.tried = true;
    const std::wstring ini = g_dir + L"mw4vr.ini";
    const int enabled = GetPrivateProfileIntW(L"vr", L"enabled", 0, ini.c_str());
    if (!enabled) return false;
    g_dev = dev, g_imm = ctx;
    fastUnstickStart();
    if (!g_compile) { // (on the mod's own way the shaders' hook finds it; a cockpit of ours needs it here as well)
        wchar_t sys[MAX_PATH];
        GetSystemDirectoryW(sys, MAX_PATH);
        wcscat_s(sys, L"\\d3dcompiler_47.dll");
        if (HMODULE m = LoadLibraryW(sys)) g_compile = fastCompiler(m);
    }
    if (enabled == 3) logf("vr: [vr] enabled=3 - a headset is looked for; without one the game is played on the monitor");
    if (enabled == 2) { // on the monitor: the settings a cockpit of ours goes by, and no headset's runtime
        vrReadIni();
        logf("vr: [vr] enabled=2 - on the monitor: no headset is looked for, a cockpit of ours is drawn into the "
             "game's own picture");
        return false;
    }
    // an eye's picture: as high as [vr] render_height says, and as wide (0: 2600); auto, or none given: what the
    // runtime recommends - the resolution set in Virtual Desktop or SteamVR -, as on the mod's own way
    wchar_t rh[32];
    GetPrivateProfileStringW(L"vr", L"render_height", L"auto", rh, 32, ini.c_str());
    int side = _wtoi(rh);
    g_vrInitRunning = true; // (the runtime's own Direct3D device comes through our proxy as well)
    if (_wcsicmp(rh, L"auto") == 0) {
        side = vrRecommendedHeight();
        s_apiAuto = side >= 400 && s_recW >= 400;
        logf(s_apiAuto ? "vr: render_height=auto - %d lines an eye, as the VR runtime recommends"
                       : "vr: render_height=auto - no size from the VR runtime (%d): 2600 lines",
             side);
    }
    if (side < 512 || side > 8192) side = 2600;
    g_vr.ok = vrInitSized((UINT)side, (UINT)side);
    g_vrInitRunning = false;
    if (enabled == 3) vrAutoDisplay(g_vr.ok, ini);
    if (g_vr.ok) {
        g_vrActive = true;
        if (s_tdDev) turnStart(); // ([vr] world_turn: a thread of our own hands the frames over)
    } else if (enabled == 3) {
        // [vr] enabled=3, by itself: no headset answered - a runtime without one, or none at all - so the game is
        // played on the monitor, as with enabled=2. (Decided once, at the first frame: a headset switched on
        // later is not looked for again.)
        g_flat = true;
        g_labOn = 0; // (a menu is the game's flat picture there)
        vrReadIni();
        logf("vr: [vr] enabled=3 - no headset was found (the lines above tell why): on the monitor, a cockpit of ours "
             "is drawn into the game's own picture");
    } else {
        logf("vr: not started");
    }
    return g_vr.ok;
}

// [vr] world_turn on the interface's way: the game camera's matrix of the frame that begins (api.cpp; null: no
// camera) - by its turn and its way from frame to frame the thread carries the picture on. The interface's view
// (4x4, the world -> the eye's space: x right, y up, -z ahead) as the camera's matrix into the world, its axes
// the mod's (z ahead).
static float s_apiBase[12];
static bool s_apiBaseOk;
static const float s_apiA[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
void vrApiCamera(const float *v) {
    s_apiBaseOk = v != nullptr;
    if (!v) return;
    for (int i = 0; i < 3; ++i) {
        s_apiBase[i * 4 + 0] = v[i], s_apiBase[i * 4 + 1] = v[4 + i], s_apiBase[i * 4 + 2] = -v[8 + i];
        s_apiBase[i * 4 + 3] = -(v[i] * v[3] + v[4 + i] * v[7] + v[8 + i] * v[11]);
    }
}

bool vrApiCameraNow(float *m) { return s_apiBaseOk ? memcpy(m, s_apiBase, sizeof s_apiBase) != nullptr : false; }

static XrFrameState g_apiFs;
float vrRate() { return g_apiFs.predictedDisplayPeriod > 0 ? 1e9f / (float)g_apiFs.predictedDisplayPeriod : 0; }
unsigned g_vrEyesFrame = 0x80000000u;
static bool g_apiWanted;              // a picture is wanted: by the runtime, or by a test run
static bool g_apiBegun, g_apiHeld[2]; // the frame is begun; an eye's image is acquired
static ID3D11Texture2D *g_apiTex[2];  // ... and this is it
static XrPosef g_apiPose[2];
static XrFovf g_apiFov[2];
float g_apiTan[4][4];
static bool g_apiHoldPatch;                     // the HUD's image of this frame has the black sheet's pixels
static float g_apiHoldA;

static void vrApiRelease() {
    for (int e = 0; e < 2; ++e) {
        if (!g_apiHeld[e]) continue;
        XrSwapchainImageReleaseInfo ri = {XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        vrRelease(g_vr.sc[e], &ri);
        g_apiHeld[e] = false;
    }
}

// The eyes' pictures span the headset's own view here, the mod's own way spans the wider side of each axis to both
// sides: with as many pixels the picture here was a fifth finer a degree, and the renderer's passes over it a
// quarter dearer - a tenth of the frame rate below the own way's. So the pictures are as much smaller as their
// view is narrower (core.h: mcEyeSide), as sharp as the own way's at the same [vr] render_height. Once, before
// the first image is taken: the headset's view is known only with the first poses. false: no pictures any more.
static bool vrApiEyeSize() {
    static bool done;
    if (done || !g_vr.tracking) return true;
    done = true;
    UINT w = 0, h = 0;
    for (int e = 0; e < 2; ++e) {
        const XrFovf &f = g_vr.rawFov[e];
        w = max(w, (UINT)mcEyeSide(g_vr.w, tanf(f.angleLeft), tanf(f.angleRight)));
        h = max(h, (UINT)mcEyeSide(g_vr.h, tanf(f.angleDown), tanf(f.angleUp)));
    }
    // (render_height=auto: the runtime's size is for the headset's own view already)
    if (s_apiAuto) w = (s_recW + 1) & ~1u, h = (s_recH + 1) & ~1u;
    if (g_vr.DestroySwapchain && !s_turnOn) insetSize(&w, &h, (DXGI_FORMAT)g_vr.hudFormat);
    if (!g_vr.DestroySwapchain || (w == g_vr.eyeW && h == g_vr.eyeH)) return true;
    std::lock_guard<std::mutex> lock(s_turnM); // (world_turn: the thread is not between xrBeginFrame and xrEndFrame)
    for (int e = 0; e < 2; ++e) {
        turnForget(g_vr.sc[e]), recForget(g_vr.sc[e]);
        g_vr.DestroySwapchain(g_vr.sc[e]);
        g_vr.sc[e] = XR_NULL_HANDLE;
    }
    g_vr.eyeW = w, g_vr.eyeH = h;
    const bool ok = vrEyeChains(g_vr.hudFormat); // (the eyes' swap chains have the HUD's format)
    logf(s_apiAuto ? "vr: the eyes' pictures are %u x %u now, as the VR runtime recommends (render_height=auto; "
                     "%u x %u)%s"
                   : "vr: the eyes' pictures are %u x %u now, as sharp as the mod's own way at %u x %u (the "
                     "headset's view is narrower than what that way draws)%s",
         w, h, g_vr.w, g_vr.h, ok ? "" : " - NOT made: no pictures");
    if (!ok) g_vr.ok = false;
    return ok;
}

// [vr] host_renew (seconds, 0 as the mod comes: never): WinlatorXR copies the eyes into swap chains of its own. Where
// it waits longer than some 11 ms for one of their images it goes on without ever releasing it
// (XrFramebufferAcquire/-Release in its framebuffer.c), and from then on that eye shows an older picture with the
// newest pose: it judders with every turn of the head until the app is closed - the left eye, whose turn is first. The
// app makes both chains anew as soon as the eyes' size changes. So two columns and two lines are left out of what it is
// handed, or handed over again, in turn, every so many seconds: nothing tells the mod when an image was lost, and the
// change costs a frame less than 10 ms here (measured).
static int s_hostRenew;  // seconds
static bool s_hostTrim;  // the two columns and lines are left out now
static DWORD s_hostAt;   // the last change
static void hostRenew(const char *why) {
    s_hostTrim = !s_hostTrim;
    s_hostAt = GetTickCount();
    static unsigned n;
    if (++n <= 5 || n % 100 == 0)
        logf("vr: frame %u: the eyes are handed over %s two columns and lines, so that the app makes its images anew (%s; "
             "time %u)", g_frame, s_hostTrim ? "without" : "with", why, n);
}
static void hostTrim(XrCompositionLayerProjectionView &v) {
    if (!s_hostTrim) return;
    XrExtent2Di &to = v.subImage.imageRect.extent;
    if (to.width < 16 || to.height < 16) return;
    const float kx = (float)(to.width - 2) / to.width, ky = (float)(to.height - 2) / to.height;
    const float l = tanf(v.fov.angleLeft), r = tanf(v.fov.angleRight), u = tanf(v.fov.angleUp), d = tanf(v.fov.angleDown);
    v.fov.angleRight = atanf(l + (r - l) * kx);
    v.fov.angleDown = atanf(u + (d - u) * ky);
    to.width -= 2, to.height -= 2;
}

static void hostRenewRead() {
    s_hostRenew = (int)GetPrivateProfileIntW(L"vr", L"host_renew", 0, (g_dir + L"mw4vr.ini").c_str());
}

// [vr] menus_in_eyes=1 (0 as the mod comes): a headset on its own (WinlatorXR) switches to VR with the first eyes'
// pictures it gets, and a menu was a screen for the runtime to show: flat, with VR coming on at each mission's start,
// where for a second or two the desktop stood there split in two. With it a menu, a film, the loading and the dark
// before a battle are drawn into the eyes' pictures as well (needs [vr] layers_in_eyes), about them it is black.
bool vrMenusInEyes() {
    static int on = -1;
    if (on < 0) {
        const std::wstring ini = g_dir + L"mw4vr.ini";
        on = GetPrivateProfileIntW(L"vr", L"menus_in_eyes", 0, ini.c_str()) != 0 &&
             GetPrivateProfileIntW(L"vr", L"layers_in_eyes", 0, ini.c_str()) != 0;
    }
    return on && !s_turnOn && g_vr.tracking;
}
static XrCompositionLayerQuad s_flatQ[2]; // the last menu's or loading's screens, and their frame
static uint32_t s_flatN;
static unsigned s_flatFrame = 0x80000000u;
static XrView s_menuView[2];
static unsigned s_menuViewFrame = ~0u;
// where the menus' screens stand: ahead of where the head looked, level, when the menus began (after each battle anew)
static XrPosef s_menuRef;
static bool s_menuRefOk;
static XrTime s_menuSpaceAt; // the runtime's last recentring that is followed
static void vrMenuView(XrTime when) {
    XrView v[2];
    if (!vrViewsAt(when, v)) return;
    const XrVector3f &a = v[0].pose.position, &b = v[1].pose.position;
    const float apart = (b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y) + (b.z - a.z) * (b.z - a.z);
    if (!(apart > 1e-4f) || !(v[0].fov.angleRight > v[0].fov.angleLeft)) return; // (the runtime tells no place yet)
    if (g_vr.spaceChange && when >= g_vr.spaceChangeAt && s_menuSpaceAt != g_vr.spaceChangeAt)
        s_menuSpaceAt = g_vr.spaceChangeAt, s_menuRefOk = false;
    if (!s_menuRefOk) {
        const XrVector3f f = qrot(v[0].pose.orientation, XrVector3f{0, 0, -1});
        const float yaw = atan2f(-f.x, -f.z);
        s_menuRef.orientation = {0, sinf(yaw / 2), 0, cosf(yaw / 2)};
        s_menuRef.position = {(a.x + b.x) / 2, (a.y + b.y) / 2, (a.z + b.z) / 2};
        s_menuRefOk = true;
    }
    for (int e = 0; e < 2; ++e) {
        s_menuView[e] = v[e];
        if (!g_vrFovOk) g_vr.rawFov[e] = v[e].fov; // (vrApiEyeSize goes by it)
    }
    s_menuViewFrame = g_frame;
}
// the seat's reference, or the menus' own
static XrPosef vrMenuRef() {
    if (s_menuRefOk) return s_menuRef;
    return g_vr.haveRef ? g_vr.ref : XrPosef{{0, 0, 0, 1}, {0, 0, 0}};
}

// the screen a menu was shown on last, for a controller to point at: between the eyes
static XrCompositionLayerQuad s_pointQ;
static unsigned s_pointFrame = 0x80000000u;
static void vrPointKeep(const XrCompositionLayerQuad *q, uint32_t eyes) {
    s_pointQ = q[0], s_pointFrame = g_frame;
    if (eyes < 2) return;
    const XrVector3f &a = q[0].pose.position, &b = q[1].pose.position;
    s_pointQ.pose.position = {(a.x + b.x) / 2, (a.y + b.y) / 2, (a.z + b.z) / 2};
}
bool vrMenuPoint(XrSpace hand, float *x, float *y) {
    static PFN_xrLocateSpace locate;
    if (!locate) {
        PFN_xrVoidFunction f = nullptr;
        if (!g_vr.gipa || XR_FAILED(g_vr.gipa(g_vr.instance, "xrLocateSpace", &f)) || !f) return false;
        locate = (PFN_xrLocateSpace)f;
    }
    if (g_frame - s_pointFrame > 3) return false;
    XrSpaceLocation at = {XR_TYPE_SPACE_LOCATION};
    if (!g_apiFs.predictedDisplayTime || XR_FAILED(locate(hand, g_vr.space, g_apiFs.predictedDisplayTime, &at))) return false;
    const XrSpaceLocationFlags need = XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
    static int was = -1, told; // (a controller laid aside has no place)
    const int placed = (at.locationFlags & need) == need;
    if (placed != was && told++ < 6)
        logf("controllers: the right one's aim %s", placed ? "has a place" : "has no place - the stick moves the pointer");
    was = placed;
    if (!placed) return false;
    const XrPosef &h = at.pose, &q = s_pointQ.pose;
    const float from[3] = {h.position.x, h.position.y, h.position.z}, to[3] = {q.position.x, q.position.y, q.position.z};
    const float aim[4] = {h.orientation.x, h.orientation.y, h.orientation.z, h.orientation.w};
    const float turn[4] = {q.orientation.x, q.orientation.y, q.orientation.z, q.orientation.w};
    float uv[2];
    if (!mcRayScreen(from, aim, to, turn, s_pointQ.size.width, s_pointQ.size.height, uv))
        return false;
    if (uv[0] < -0.15f || uv[0] > 1.15f || uv[1] < -0.15f || uv[1] > 1.15f) return false; // (well beside it: not meant)
    *x = uv[0], *y = uv[1];
    return true;
}

int vrApiBegin(MW4Eye *eyes, bool camera) {
    {
        static DWORD lastIni; // the settings are read again now and then, as on the mod's own way
        static int lastMech = -2;
        static bool lastMw5;
        DWORD now = GetTickCount();
        const bool other = lastMech != g_mechCur || lastMw5 != g_mechMw5;
        const bool again = g_vrIniAgain;
        g_vrIniAgain = false;
        if (now - lastIni > 2000 || other || again) {
            lastIni = now, lastMech = g_mechCur, lastMw5 = g_mechMw5;
            if (vrIniDue() || other || again) vrReadIni(), insetRead(), hostRenewRead(), padRead();
        }
    }
    if (g_vr.ok) vrKeys();
    vrPollEvents();
    padFrame();
    g_apiBegun = false;
    if (!g_vr.ok || !g_vr.running) return 0;
    g_apiFs = {XR_TYPE_FRAME_STATE};
    XrTime shown; // when the frame that begins is shown first
    if (s_turnOn) {
        // [vr] world_turn: the thread waits for the headset and begins and ends its frames. The renderer draws
        // this frame's eyes into textures no frame in waiting holds - the lock is not held meanwhile, as it is
        // on the mod's own way, where the pictures are only copied at Present. (The wait for the headset's rhythm
        // and for the graphics card: at the frame's end, vrApiEnd.)
        std::lock_guard<std::mutex> lock(s_turnM);
        turnNextSet(true);
        g_apiFs = s_turnFs;
        XrDuration lag = (XrDuration)(s_turnLag * 1e6);
        if (lag < g_apiFs.predictedDisplayPeriod) lag = g_apiFs.predictedDisplayPeriod;
        if (lag > 4 * g_apiFs.predictedDisplayPeriod) lag = 4 * g_apiFs.predictedDisplayPeriod;
        shown = g_apiFs.predictedDisplayTime + lag;
        s_turnFrameT0 = perfNow();
        if (g_apiFs.predictedDisplayTime <= 0) return 0; // (the thread has not had its first frame yet)
    } else {
        XrResult waited;
        {
            PerfScope perf(PF_WAIT);
            waited = paceWait(g_apiFs);
        }
        if (!vrCheck(waited, "xrWaitFrame")) return 0;
        if (!vrCheck(g_vr.BeginFrame(g_vr.session, nullptr), "xrBeginFrame")) return 0;
        shown = g_apiFs.predictedDisplayTime;
    }
    g_apiBegun = true;
    {
        static bool told;
        if (!told)
            logf("vr: the runtime's frames are %.2f ms apart (%.1f a second)", g_apiFs.predictedDisplayPeriod / 1e6,
                 g_apiFs.predictedDisplayPeriod > 0 ? 1e9 / (double)g_apiFs.predictedDisplayPeriod : 0.0);
        told = true;
    }
    e2eYawNow(); // (a test run draws whether the runtime wants a picture or not: nobody wears the headset then)
    // (and a video is made whether the headset is worn or not, rec.cpp)
    g_apiWanted = g_apiFs.shouldRender || g_e2eOn || recRunning();
    // The eyes' poses - and with the first of them the seat's reference - only for a frame with a camera: in the
    // menus before, the runtime told poses without a place yet (a test run sat a metre beside its cockpit).
    if (g_apiWanted && camera) vrLocate(shown);
    // A menu's frame: where the head is, and no more, for the menus in depth - what lies behind their screen is
    // seen from there. (Not vrLocate: it would take the seat's reference from a pose told in a menu.)
    if (g_apiWanted && vrMenusInEyes()) vrMenuView(shown);
    if (g_apiWanted && !camera && g_labOn) vrMenuHead(shown);
    // [vr] tracking=0: the fixed screen. The eyes stay where the seat's reference is, eye_offset_m to each side
    // (game metres); the head moves nothing.
    if (!g_vr.tracking && g_apiWanted && camera && g_vr.haveRef && g_vrPoseOk[0] && g_vrPoseOk[1])
        for (int e = 0; e < 2; ++e) {
            const float dx = (e ? 1.0f : -1.0f) * g_vr.eyeOffset / (g_vr.worldScale > 0.01f ? g_vr.worldScale : 1.0f);
            const XrVector3f side = qrot(g_vr.ref.orientation, XrVector3f{dx, 0, 0});
            XrPosef p = g_vr.ref;
            p.position = {p.position.x + side.x, p.position.y + side.y, p.position.z + side.z};
            g_vr.next[e] = p;
            vrPoseToGame(p, g_vrR[e], g_vrT[e], g_vrRaw[e]);
        }
    const bool poses = g_apiWanted && camera && g_vrPoseOk[0] && g_vrPoseOk[1] && g_vr.haveRef;
    { // why a battle's frame has no eyes: told when it changes
        static int was = -1;
        const int why = !g_apiWanted ? 1 : !camera ? 3 : !poses ? 2 : 0;
        if (why != was)
            logf("vr: frame %u: %s", g_frame,
                 why == 1   ? "the runtime wants no picture (the headset is not worn, or asleep)"
                 : why == 2 ? "the runtime tells no pose of the eyes"
                 : why == 3 ? "no camera in this frame (a menu, loading)"
                            : "eyes and camera are there - both eyes are drawn");
        was = why;
    }
    if (!poses || !camera) return 1;
    if (!vrApiEyeSize()) return 1;
    const XrQuaternionf ri = qconj(g_vr.ref.orientation);
    for (int e = 0; e < 2; ++e) {
        XrSwapchainImageAcquireInfo ai = {XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        uint32_t idx = 0;
        if (XR_FAILED(vrAcquire(g_vr.sc[e], &ai, &idx))) {
            vrApiRelease();
            return 1;
        }
        g_apiHeld[e] = true;
        XrSwapchainImageWaitInfo wi = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        wi.timeout = XR_INFINITE_DURATION;
        if (XR_FAILED(vrWaitImage(g_vr.sc[e], &wi))) {
            vrApiRelease();
            return 1;
        }
        // The eye against the seat (our reference): the runtime's axes are the interface's (x right, y up, -z
        // ahead). The head's way from the reference counts times world_scale; the seat moves the eyes up and ahead.
        const XrPosef &pose = g_vr.next[e];
        const XrQuaternionf q = qmul(ri, pose.orientation);
        const XrVector3f d =
            qrot(ri, XrVector3f{pose.position.x - g_vr.ref.position.x, pose.position.y - g_vr.ref.position.y,
                                pose.position.z - g_vr.ref.position.z});
        const float x = q.x, y = q.y, z = q.z, w = q.w;
        float *m = eyes[e].fromCamera;
        m[0] = 1 - 2 * (y * y + z * z), m[1] = 2 * (x * y - z * w), m[2] = 2 * (x * z + y * w);
        m[4] = 2 * (x * y + z * w), m[5] = 1 - 2 * (x * x + z * z), m[6] = 2 * (y * z - x * w);
        m[8] = 2 * (x * z - y * w), m[9] = 2 * (y * z + x * w), m[10] = 1 - 2 * (x * x + y * y);
        m[3] = d.x * g_vr.worldScale;
        m[7] = d.y * g_vr.worldScale + g_vr.seatUp;
        m[11] = d.z * g_vr.worldScale - g_vr.seatFwd;
        m[12] = m[13] = m[14] = 0, m[15] = 1;
        // The view: the headset's own, its tangents times [vr] fov_scale - the layer is shown with the same. On
        // the fixed screen: what the screen spans, seen from screen_distance.
        XrFovf f = g_vr.rawFov[e];
        float *t = g_apiTan[e];
        if (g_vr.tracking) {
            const float k = g_vr.fovScale;
            t[0] = tanf(f.angleLeft) * k, t[1] = tanf(f.angleRight) * k;
            t[2] = tanf(f.angleUp) * k, t[3] = tanf(f.angleDown) * k;
        } else {
            const float half = 0.5f * g_vr.width / (g_vr.distance > 0.1f ? g_vr.distance : 2.5f);
            t[0] = t[3] = -half, t[1] = t[2] = half;
        }
        f = {atanf(t[0]), atanf(t[1]), atanf(t[2]), atanf(t[3])};
        eyes[e].tanLeft = t[0], eyes[e].tanRight = t[1], eyes[e].tanUp = t[2], eyes[e].tanDown = t[3];
        eyes[e].colour = g_apiTex[e] = g_vr.img[e][idx].texture;
        eyes[e].format = (DXGI_FORMAT)g_vr.hudFormat; // (the eyes' swap chains have the HUD's format)
        eyes[e].arraySlice = 0;
        g_apiPose[e] = pose, g_apiFov[e] = f;
    }
    return 2;
}

ID3D11Texture2D *vrApiEyeTex(int e) { return g_apiHeld[e] ? g_apiTex[e] : nullptr; }

// A picture of the game's shown as a flat layer (a menu's screen, the HUD): a swap chain of the picture's size,
// made when the first one comes and anew when the size changes.
struct ApiScreen {
    XrSwapchain sc = XR_NULL_HANDLE;
    std::vector<XrSwapchainImageD3D11KHR> img;
    UINT w = 0, h = 0;
};
static ApiScreen g_apiFlat, g_apiFlatR, g_apiHudSc;
// the picture into the screen's next image; false: not shown this frame
// hud: 1 - the HUD's picture: notes and the page of keys are written into it; 2 - and the cross-hair is taken
// out of it first, into its own image (vrCrossImage)
// The HUD's picture of a battle's frame is kept: a paused battle's menu comes in the same picture, over the HUD as
// it stood - the cross-hair under the menu, as large as the menu's screen makes it. Paused, only what differs from
// the picture kept is the menu's (cross.cpp, crossMenu): that goes into a picture of our own, shown in the HUD's place.
static ID3D11Texture2D *vrApiMenuOnly(ID3D11DeviceContext *ctx, ID3D11Texture2D *src, bool paused) {
    static ID3D11Texture2D *kept, *menu, *srvOf;
    static ID3D11ShaderResourceView *keptSrv, *srcSrv;
    D3D11_TEXTURE2D_DESC d, k = {};
    src->GetDesc(&d);
    if (kept) kept->GetDesc(&k);
    if (!(d.BindFlags & D3D11_BIND_SHADER_RESOURCE) || d.SampleDesc.Count != 1) return src;
    const bool same = kept && k.Width == d.Width && k.Height == d.Height && k.Format == d.Format;
    if (!paused) {
        if (!same) {
            IUnknown *old[] = {keptSrv, kept, menu};
            for (IUnknown *u : old)
                if (u) u->Release();
            kept = menu = nullptr, keptSrv = nullptr;
            if (FAILED(g_dev->CreateTexture2D(&d, nullptr, &kept)) || !kept) return src;
            if (FAILED(g_dev->CreateShaderResourceView(kept, nullptr, &keptSrv))) keptSrv = nullptr;
            D3D11_TEXTURE2D_DESC m = d;
            m.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            if (FAILED(g_dev->CreateTexture2D(&m, nullptr, &menu))) menu = nullptr;
        }
        ctx->CopyResource(kept, src);
        return src;
    }
    if (!same || !keptSrv || !menu) return src; // (another screen in another shape - the options: whole)
    if (srvOf != src) {
        if (srcSrv) srcSrv->Release();
        srcSrv = nullptr, srvOf = src;
        if (FAILED(g_dev->CreateShaderResourceView(src, nullptr, &srcSrv))) srcSrv = nullptr;
    }
    return srcSrv && crossMenu(ctx, srcSrv, keptSrv, menu, d.Width, d.Height) ? menu : src;
}

static void markOut(ID3D11DeviceContext *ctx, ID3D11Texture2D *image);
static bool vrApiPut(ApiScreen &s, ID3D11DeviceContext *ctx, ID3D11Texture2D *src, const char *what, int hud = 0) {
    D3D11_TEXTURE2D_DESC d;
    src->GetDesc(&d);
    if (s.sc == XR_NULL_HANDLE || s.w != d.Width || s.h != d.Height) {
        turnForget(s.sc), recForget(s.sc);
        if (s.sc != XR_NULL_HANDLE && g_vr.DestroySwapchain) g_vr.DestroySwapchain(s.sc);
        s.sc = XR_NULL_HANDLE, s.w = s.h = 0;
        XrSwapchainCreateInfo ci = {XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        ci.format = g_vr.hudFormat;
        ci.sampleCount = 1, ci.width = d.Width, ci.height = d.Height;
        ci.faceCount = 1, ci.arraySize = 1, ci.mipCount = 1;
        uint32_t ni = 0;
        if (!vrCheck(g_vr.CreateSwapchain(g_vr.session, &ci, &s.sc), "xrCreateSwapchain (a screen)")) return false;
        g_vr.EnumerateSwapchainImages(s.sc, 0, &ni, nullptr);
        s.img.assign(ni, {XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
        if (XR_FAILED(g_vr.EnumerateSwapchainImages(s.sc, ni, &ni, (XrSwapchainImageBaseHeader *)s.img.data())) ||
            (s_tdDev && !turnChain(s.sc, s.img))) {
            if (g_vr.DestroySwapchain) g_vr.DestroySwapchain(s.sc);
            s.sc = XR_NULL_HANDLE;
            return false;
        }
        s.w = d.Width, s.h = d.Height;
        logf("vr: a screen for %s, %u x %u (the picture's format %d)", what, s.w, s.h, (int)d.Format);
    }
    XrSwapchainImageAcquireInfo ai = {XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    uint32_t idx = 0;
    if (XR_FAILED(vrAcquire(s.sc, &ai, &idx))) return false;
    XrSwapchainImageWaitInfo wi = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wi.timeout = XR_INFINITE_DURATION;
    const bool ok = XR_SUCCEEDED(vrWaitImage(s.sc, &wi));
    if (ok) ctx->CopySubresourceRegion(s.img[idx].texture, 0, 0, 0, 0, src, 0, nullptr);
    if (hud) g_crossShown = ok && hud == 2 && vrCrossImage(ctx, s.img[idx].texture, src, s.w, s.h);
    if (ok && hud) markOut(ctx, s.img[idx].texture);
    if (hud) g_apiHoldPatch = false;
    if (ok && hud && g_apiHoldA > 0 && s.w > HOLD_PX && s.h > HOLD_PX) { // (the black sheet's pixels, as vrOnPresent)
        uint32_t px[HOLD_PX * HOLD_PX];
        for (uint32_t &p : px) p = (uint32_t)(g_apiHoldA * 255.0f + 0.5f) << 24;
        D3D11_BOX pb = {0, 0, 0, HOLD_PX, HOLD_PX, 1};
        ctx->UpdateSubresource(s.img[idx].texture, 0, &pb, px, HOLD_PX * 4, 0);
        g_apiHoldPatch = true;
    }
    if (ok && hud) { // a note of ours (note.cpp) and the page of keys (help.cpp) are written into the HUD's image
        noteDraw(ctx, s.img[idx].texture, s.w, s.h);
        if (hud) fpsDraw(ctx, s.img[idx].texture, s.w, s.h);
        helpDraw(ctx, s.img[idx].texture, s.w, s.h, g_vr.hudLeft, g_vr.hudRight, g_vr.hudTop, g_vr.hudBottom);
    }
    if (ok) { // for a video (rec.cpp, while a picture is due); its red light in the headset alone
        recImage(s.sc, ctx, s.img[idx].texture, false);
        if (hud) recLight(ctx, s.img[idx].texture, s.w, s.h);
    }
    XrSwapchainImageReleaseInfo ri = {XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    vrRelease(s.sc, &ri);
    return ok;
}
// a screen's layer: ahead of the seat (our reference), dist away and width wide
static void vrApiQuad(XrCompositionLayerQuad &q, const ApiScreen &s, float dist, float width, float height,
                      bool blend) {
    q = {XR_TYPE_COMPOSITION_LAYER_QUAD};
    q.layerFlags = blend ? XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT : 0;
    q.space = g_vr.space;
    q.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    q.subImage.swapchain = s.sc;
    q.subImage.imageRect.extent = {(int32_t)s.w, (int32_t)s.h};
    const XrPosef ref = vrMenuRef();
    const XrVector3f ahead = qrot(ref.orientation, XrVector3f{0, 0, -dist});
    q.pose.orientation = ref.orientation;
    q.pose.position = {ref.position.x + ahead.x, ref.position.y + ahead.y, ref.position.z + ahead.z};
    q.size = {width, height};
}

// Which part of the HUD's picture goes where (core.h, mcHudRects), with the cockpit of ours as it is now: what its
// monitors show is left out, what lies on its glass is told (gi: MC_GLASSES of them). cam: the small cameras'
// windows of this frame. shown: no more parts than that.
static void vrHudParts(const float (*cam)[4], int nCam, McRects &rects, GlassItem *gi, int shown) {
    McHud h = {};
    h.T = g_vr.hudTop, h.B = g_vr.hudBottom, h.L = g_vr.hudLeft, h.R = g_vr.hudRight, h.UR = 1;
    for (int i = 0; i < nCam && i < MC_CAMS; ++i) memcpy(h.cam[h.nCam++], cam[i], sizeof h.cam[0]);
    h.margin = g_vr.zoomWinMargin;
    if (g_wideFrame != ~0u && g_frame - g_wideFrame <= 3) h.wide[0] = g_wideBand[0], h.wide[1] = g_wideBand[1];
    // a cockpit of our own: its monitors show the near frame, its glass what no monitor shows; the rest stays, far
    const int ng = mw5GlassItems(gi);
    h.screens = mw5ScreensOn() || ng > 0;
    if (h.screens) {
        const float T = h.T;
        h.nSpan = mw5ScreensOn() ? mw5TopSpans(T, h.span) : 0;
        h.leftAlt = mw5ScreensOn() ? mw5LeftAltBottom(h.L) : 0;
        mw5MonitorLists(h, T);
        for (int g = 0; g < ng; ++g) {
            float *r = gi[g].rc;
            if (r[2] > h.UR)
                r[2] = h.UR; // (a part's rectangle may reach past the picture's edge: the picture ends there)
            memcpy(h.glass[h.nGlass++], r, sizeof h.glass[0]);
            mcTopSpan(h.span, h.nSpan, r, T);
            if (r[1] < T) {
                if (r[3] > T + 0.01f && r[0] > 0.5f && r[0] < h.R) h.R = r[0];
                if (r[3] > T + 0.01f && r[2] < 0.5f && r[2] > h.L) h.L = r[2];
                h.leftAlt = mcLeftAlt(r, h.L, h.leftAlt);
                h.rightAlt = mcRightAlt(r, h.R, h.rightAlt);
            }
        }
        h.leftAlt = max(h.leftAlt, mw5LanceHold()); // (a menu just opened: mw5.h)
    }
    memcpy(h.twist, g_vr.twist, sizeof h.twist);
    h.twistDv = g_vr.twistDv;
    // (the page of keys lies in the far middle: nothing of that is moved or taken out while it is up - the torso
    // mark's part, shown higher, took a piece out of the page's lower end)
    if (g_helpOn) h.twistDv = 0, h.wide[0] = h.wide[1] = 0;
    mcHudRects(h, rects, shown);
}

// ---- [vr] mark_move: the box on a target goes with the world ----
// With world_turn the eyes' pictures are carried on between the game's frames and the HUD's layers stand. The
// cross-hair belongs there; the box on the target does not: as the mech turned, the target slid on under it and the
// box jumped after it with the game's next frame. (The renderer does not name it among the HUD's parts, and a layer
// of its own would need a new image every display period - Virtual Desktop takes a layer's pose only with one.) So
// the box is taken out of the HUD's image and handed to the thread as a small picture of its own: that lays it over the
// eyes' pictures, where its layer would show it, turned as far as the world is. (Drawn into the eyes' pictures before
// that, it was torn: those are carried on by each pixel's distance, and its edge before a tree near by went with the
// tree.) A picture for a video or a file has it drawn in - the thread's work is not in those.
static unsigned s_markFrame = ~0u; // the frame whose box is shown by the eyes' pictures
static bool markPatch(ID3D11DeviceContext *ctx) {
    static bool failed;
    if (failed || s_tdState != 1 || !s_tdDev || s_tset < 0 || s_tset >= TURN_SETS) return false;
    if (!s_mkRtv[s_tset]) {
        D3D11_TEXTURE2D_DESC d = {};
        d.Width = d.Height = CROSS_MARK_PX, d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, d.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        IDXGIResource *res = nullptr;
        HANDLE h = nullptr;
        ID3D11Texture2D *&own = s_mkStage[s_tset];
        const bool ok = SUCCEEDED(g_dev->CreateTexture2D(&d, nullptr, &own)) && own &&
                        SUCCEEDED(own->QueryInterface(__uuidof(IDXGIResource), (void **)&res)) && res &&
                        SUCCEEDED(res->GetSharedHandle(&h)) && h &&
                        SUCCEEDED(s_tdDev->OpenSharedResource(h, __uuidof(ID3D11Texture2D), (void **)&s_mkOpen[s_tset])) &&
                        SUCCEEDED(g_dev->CreateRenderTargetView(own, nullptr, &s_mkRtv[s_tset]));
        if (res) res->Release();
        if (!ok) {
            failed = true;
            logf("hud: no shared picture for the box on a target - it is drawn into the eyes' pictures");
            return false;
        }
    }
    return crossMarkPatch(ctx, s_mkRtv[s_tset]);
}
static bool vrCrossWanted(const ApiEnd &end) {
    // Not under a paused battle's menu, not with a small camera's window in the part, not while the page of keys is up.
    if (end.paused || g_helpOn || !g_vr.tracking || !g_vr.hudLayer || end.hold > 0) return false;
    for (int c = 0; c < end.nCam; ++c)
        if (mcMeet(g_vr.cross, end.cam[c][0], end.cam[c][1], end.cam[c][2], end.cam[c][3])) return false;
    return true;
}
// Into the eyes' pictures, while these are held. Only from the mech's seat; with a glance of the game's it stays in
// the HUD's parts, which are turned for it (vrApiHud).
// into: this frame's pictures go into a file as well (a shot, a video)
static void markDraw(ID3D11DeviceContext *ctx, ID3D11Texture2D *hud, const ApiEnd &end, bool into) {
    static int want = -1;
    if (want < 0) want = GetPrivateProfileIntW(L"vr", L"mark_move", 1, (g_dir + L"mw4vr.ini").c_str()) != 0;
    if (!want || !s_turnOn || !hud || !vrCrossWanted(end) || g_fadeA > 0 || !g_apiWanted || !g_vr.haveRef ||
        !(end.p00 > 0 && end.p11 > 0) || !g_mechSeated || g_mechSeat.outside || apiGlanceTaken() != 0)
        return;
    // the HUD picture's corners, where vrApiHud has the far parts
    const float D = g_vr.hudDistance > 0.1f ? g_vr.hudDistance : 200.0f, W = 2 * D / end.p00, H = 2 * D / end.p11;
    bool ok = crossMarkFind(ctx, hud);
    const bool own = ok && !into && markPatch(ctx);
    D3D11_TEXTURE2D_DESC hd;
    hud->GetDesc(&hd);
    for (int e = 0; own && e < 2; ++e) {
        const XrQuaternionf in = qconj(g_vr.ref.orientation), q = qmul(in, g_apiPose[e].orientation);
        const XrVector3f x = qrot(q, {1, 0, 0}), y = qrot(q, {0, 1, 0}), z = qrot(q, {0, 0, 1}),
                         o = qrot(in, XrVector3f{g_apiPose[e].position.x - g_vr.ref.position.x,
                                                 g_apiPose[e].position.y - g_vr.ref.position.y,
                                                 g_apiPose[e].position.z - g_vr.ref.position.z});
        const float R[9] = {x.x, y.x, z.x, x.y, y.y, z.y, x.z, y.z, z.z}, from[3] = {o.x, o.y, o.z};
        mcMarkRows(R, from, D, W, H, (float)hd.Width, (float)hd.Height, s_mkRows[e]);
    }
    if (own) s_mkBoxFrame = g_frame;
    for (int e = 0; ok && !own && e < 2; ++e) {
        const XrFovf &f = g_apiFov[e];
        const float tn[4] = {tanf(f.angleLeft), tanf(f.angleRight), tanf(f.angleUp), tanf(f.angleDown)};
        const XrQuaternionf back = qconj(g_apiPose[e].orientation);
        float at[3][4];
        for (int j = 0; ok && j < 3; ++j) {
            const XrVector3f w = qrot(g_vr.ref.orientation,
                                      XrVector3f{j == 1 ? 0.5f * W : -0.5f * W, j == 2 ? -0.5f * H : 0.5f * H, -D});
            const XrVector3f v = qrot(back, XrVector3f{g_vr.ref.position.x + w.x - g_apiPose[e].position.x,
                                                       g_vr.ref.position.y + w.y - g_apiPose[e].position.y,
                                                       g_vr.ref.position.z + w.z - g_apiPose[e].position.z});
            const float p[3] = {v.x, v.y, v.z};
            ok = mcMarkPoint(p, tn, at[j]);
        }
        ok = ok && crossMarkDraw(ctx, g_apiTex[e], at);
    }
    if (ok) s_markFrame = g_frame;
    static int told = -1;
    if (told != (int)ok) {
        told = ok;
        logf(ok ? "hud: frame %u: the box on a target goes on with the world"
                : "hud: frame %u: the box on a target could not be taken out of the HUD - it stays there",
             g_frame);
    }
}
// ... and out of the HUD layer's image (the cross-hair's part has been taken out of it already)
static void markOut(ID3D11DeviceContext *ctx, ID3D11Texture2D *image) {
    if (s_markFrame != g_frame) return;
    float part[4] = {};
    if (g_crossShown) {
        part[0] = (float)g_crossX, part[1] = (float)g_crossY;
        part[2] = (float)(g_crossX + g_crossW), part[3] = (float)(g_crossY + g_crossH);
    }
    crossMarkOut(ctx, image, part);
}

// [vr] enabled=2, on the monitor: a paused battle's menu. The renderer's picture (into) holds the menu over the HUD
// as it stood, darkened - all of the HUD flat over a cockpit whose monitors show it too. It gets the menu alone,
// as the headset's screen does. copy: the HUD's picture of this frame, each frame's (a battle's is kept for the
// pause). false: into is as it was (a battle's frame; a screen of another shape - the options').
bool vrFlatMenu(ID3D11DeviceContext *ctx, ID3D11Texture2D *into, ID3D11Texture2D *copy, bool paused) {
    ID3D11Texture2D *menu = vrApiMenuOnly(ctx, copy, paused);
    if (!paused || menu == copy || !into) return false;
    D3D11_TEXTURE2D_DESC a, b;
    into->GetDesc(&a), menu->GetDesc(&b);
    if (a.Width != b.Width || a.Height != b.Height || a.Format != b.Format || a.SampleDesc.Count != 1) return false;
    ctx->CopyResource(into, menu);
    return true;
}

// [vr] enabled=2, on the monitor: the HUD's picture (into; hud is a copy of it) keeps what the cockpit's monitors
// do not show, each part where the game has it - the torso mark higher, clear of the dashboard, as in the headset.
// What lies on the cockpit's glass in the headset lies there here too: a rectangle in the cockpit, seen through the
// game's camera - it turns with a glance and sways with the steps as the cockpit does. (Flat, where the game has
// it, it was the game's whole HUD again over a cockpit made to show it: found with a cockpit whose parts are all
// on its glass.) The renderer lays the picture over the game's own after that. copy: the HUD's picture as it was
// drawn, hud: the same for a shader. false: not done, the picture is as it was.
bool vrFlatHud(ID3D11DeviceContext *ctx, ID3D11Texture2D *into, ID3D11Texture2D *copy, ID3D11ShaderResourceView *hud,
               const float (*cam)[4], int nCam) {
    // (how long the weapon list and the lance orders' menu are, a hint's band: read from the picture as for the
    // headset - a monitor's part is as long as its list, and the rest of the list does not stay in the picture)
    wideProbe(ctx, copy);
    static GlassItem gi[MC_GLASSES];
    static McRects rects;
    static CrossPart part[MC_RECTS];
    static CrossQuad quad[MC_RECTS];
    vrHudParts(cam, nCam, rects, gi, MC_RECTS);
    float cm[12], pv[4];
    const bool seen = mw5FlatView(cm, pv); // (no cockpit drawn - the page of keys is up: the parts stay flat)
    D3D11_TEXTURE2D_DESC d;
    copy->GetDesc(&d);
    // A part's place and width are the headset's, where the head turns to it: on a screen it is a small thing at
    // the picture's edge. [vr] flat_glass: so many times as wide, and so many degrees higher, for all of them
    // (read again every two seconds - it is set by eye, with the game running). A third number: heat and speed,
    // which stand beside the cross-hair, so many degrees higher still - made wider they grow downwards too, and
    // the speed's bars (the jump jets' among them) reached into the weapon groups under the cross-hair's right.
    static float wider = 1.5f, higher = 4.0f, bars = 1.5f;
    static unsigned readFrame = ~0u;
    if (readFrame == ~0u || g_frame - readFrame >= 240) {
        const bool first = readFrame == ~0u;
        readFrame = g_frame;
        wchar_t t[64];
        GetPrivateProfileStringW(L"vr", L"flat_glass", L"", t, 64, (g_dir + L"mw4vr.ini").c_str());
        float a, b, c = 1.5f;
        if (swscanf_s(t, L"%f %f %f", &a, &b, &c) >= 2 && a >= 0.25f && a <= 4 && fabsf(b) <= 30 && fabsf(c) <= 30) {
            if (!first && (a != wider || b != higher || c != bars))
                logf("hud: [vr] flat_glass read again - the glass's parts %.2f times as wide, %.1f degrees higher, "
                     "heat and speed %.1f more",
                     a, b, c);
            wider = a, higher = b, bars = c;
        }
        if (first)
            logf("hud: on the monitor the parts on the cockpit's glass are %.2f times as wide and %.1f degrees higher "
                 "than in the headset, heat and speed %.1f degrees more ([vr] flat_glass)",
                 wider, higher, bars);
    }
    int np = 0, nq = 0;
    for (int i = 0; i < rects.n; ++i) {
        const float *r = rects.rc[i];
        if (r[4] < MC_GLASS || !seen) {
            part[np++] = {r[0], r[1], r[2], r[3], r[4] == MC_FAR_UP ? g_vr.twistDv : 0};
            continue;
        }
        if (r[2] - r[0] < 0.005f || r[3] - r[1] < 0.005f) continue;
        const bool solid = r[4] >= MC_GLASS_OPAQUE;
        const GlassItem &it = gi[(int)r[4] - (solid ? MC_GLASS_OPAQUE : MC_GLASS)];
        float gp[3], gq[4];
        mcGlassPose(it.right, it.up + higher + (it.fixed ? bars : 0), it.dist, gp, gq);
        const float mu = mcGlassScale(it.width * wider, it.dist, it.base[2] - it.base[0]),
                    mv = mu * (float)d.Height / (float)d.Width;
        const XrQuaternionf lq = {gq[0], gq[1], gq[2], gq[3]};
        CrossQuad &q = quad[nq];
        bool ahead = true;
        for (int k = 0; k < 4; ++k) {
            // (the runtime's axes, z back, as the headset's layers have them -> the game's, z ahead)
            const XrVector3f o = qrot(lq, XrVector3f{mu * ((k & 1 ? r[2] : r[0]) - 0.5f * (it.base[0] + it.base[2])),
                                                     -mv * ((k & 2 ? r[3] : r[1]) - 0.5f * (it.base[1] + it.base[3])),
                                                     0});
            const float s[3] = {gp[0] + o.x, gp[1] + o.y, -(gp[2] + o.z)};
            // (fixed: with the cross-hair, which stays where the game draws it - straight before the camera, not
            // through the cockpit's place, which sways and turns with a glance)
            static const float still[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
            const float *m = it.fixed ? still : cm;
            const float x = m[0] * s[0] + m[1] * s[1] + m[2] * s[2] + m[3],
                        y = m[4] * s[0] + m[5] * s[1] + m[6] * s[2] + m[7],
                        z = m[8] * s[0] + m[9] * s[1] + m[10] * s[2] + m[11];
            if (z < 0.05f) ahead = false; // (behind the head, a glance away from it: not in the picture)
            q.p[k][0] = pv[0] * x + pv[2] * z, q.p[k][1] = pv[1] * y + pv[3] * z, q.p[k][2] = 0.5f * z, q.p[k][3] = z;
        }
        if (!ahead) continue;
        q.uv[0] = r[0], q.uv[1] = r[1], q.uv[2] = r[2], q.uv[3] = r[3];
        q.solid = solid;
        ++nq;
    }
    return crossFlat(ctx, into, hud, part, np, quad, nq);
}

// The HUD's parts as layers fixed to the seat (core.h, mcHudRects, says which part of the picture goes where): the
// middle far ahead, as wide as the game camera's view - a mark on a target lies on the target; the frame around
// it (panels, radar) near and smaller; the cross-hair's part far, smaller about its own middle. A paused
// battle's menu: the whole picture as one screen, near. With a cockpit of our own: its monitors and its glass
// (they sway with it), the windows of small cameras.
static bool g_apiScreenWhole; // paused, and the picture is no menu over the HUD: a screen of its own (the options)
static uint32_t vrApiHud(XrCompositionLayerQuad *hq, uint32_t room, const ApiEnd &end) {
    const float p0 = end.p00, p1 = end.p11;
    const float far_ = g_vr.hudDistance > 0.1f ? g_vr.hudDistance : 200.0f;
    XrPosef ref = g_vr.ref;
    uint32_t n = 0;
    auto quad = [&](float u0, float v0, float u1, float v1, XrVector3f local, float w, float h, bool blend) {
        XrCompositionLayerQuad &q = hq[n++];
        q = {XR_TYPE_COMPOSITION_LAYER_QUAD};
        q.layerFlags = blend ? XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT : 0;
        q.space = g_vr.space;
        q.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
        q.subImage.swapchain = g_apiHudSc.sc;
        q.subImage.imageRect.offset = {(int32_t)(u0 * g_apiHudSc.w), (int32_t)(v0 * g_apiHudSc.h)};
        q.subImage.imageRect.extent = {(int32_t)((u1 - u0) * g_apiHudSc.w), (int32_t)((v1 - v0) * g_apiHudSc.h)};
        const XrVector3f wpos = qrot(ref.orientation, local);
        q.pose.orientation = ref.orientation;
        q.pose.position = {ref.position.x + wpos.x, ref.position.y + wpos.y, ref.position.z + wpos.z};
        q.size = {w, h};
    };
    if (g_helpOn) { // the page of keys alone: no part of the HUD about it, before it or behind it
        float rc[4];
        helpRect(g_vr.hudLeft, g_vr.hudRight, g_vr.hudTop, g_vr.hudBottom, rc);
        if (const float wide = helpWide()) {
            quad(rc[0], rc[1], rc[2], rc[3], XrVector3f{0, 0, -3}, wide,
                 wide * (float)g_apiHudSc.h / (float)g_apiHudSc.w, false);
            return n;
        }
        const float W = 2 * far_ / p0, H = 2 * far_ / p1;
        quad(rc[0], rc[1], rc[2], rc[3],
             XrVector3f{0.5f * W * ((rc[0] + rc[2]) - 1), 0.5f * H * (1 - (rc[1] + rc[3])), -far_}, W * (rc[2] - rc[0]),
             H * (rc[3] - rc[1]), false);
        return n;
    }
    // a battle's pictures coming up: our black sheet over the whole view and no HUD - unless the game's own fade
    // sheet is the darker one by now (as on the mod's own way)
    if (g_apiHoldPatch && !(g_fadeA > g_apiHoldA)) {
        quad(2.0f / g_apiHudSc.w, 2.0f / g_apiHudSc.h, (HOLD_PX - 2.0f) / g_apiHudSc.w, (HOLD_PX - 2.0f) / g_apiHudSc.h,
             XrVector3f{0, 0, -far_}, 40 * far_, 40 * far_, true);
        return n;
    }
    // The fixed screen ([vr] tracking=0): the whole HUD on it, as wide as the game camera's view is there.
    if (!g_vr.tracking) {
        const float D = g_vr.distance > 0.1f ? g_vr.distance : 2.5f;
        quad(0, 0, 1, 1, XrVector3f{0, 0, -D}, 2 * D / p0, 2 * D / p1, true);
        return n;
    }
    if (end.paused && (g_vr.menuScale > 0 || g_apiScreenWhole)) {
        // 3 m ahead, as wide as the game camera's view: beyond the cockpit, and the cross-hair under the menu no
        // larger than the game shows it. (At the near panels' distance and half as large again, as on the mod's own
        // way, it came too near and showed a cross-hair six times the battle's.) [vr] menu_scale: its size against
        // that (1.5, the default, is this size); 0: no screen, the menu stays in the HUD's parts.
        const float D = 3.0f;
        // (the picture's own shape: the options' screen opened from the menu is 4 : 3 whatever the window's is)
        // A screen opened from the menu (the options) fills its picture: as wide as the view it stood too near to
        // be taken in at a glance. It is shown as the menus before a battle are - 3.6 m wide, 3 m away.
        const float W = g_apiScreenWhole ? 3.6f : g_vr.menuScale / 1.5f * 2 * D / p0;
        quad(0, 0, 1, 1, XrVector3f{0, 0, -D}, W,
             g_apiHudSc.w ? W * (float)g_apiHudSc.h / (float)g_apiHudSc.w : 2 * D / p1, !g_apiScreenWhole);
        return n;
    }
    // [vr] hud_layer=0: the HUD is not taken apart. The whole picture goes with the head, far ahead, as the game
    // draws it into its own picture: before the head as this frame's eyes were told.
    if (!g_vr.hudLayer && !(g_fadeA > 0)) {
        const XrPosef &l = g_apiPose[0], &r = g_apiPose[1];
        ref.orientation = l.orientation;
        ref.position = {0.5f * (l.position.x + r.position.x), 0.5f * (l.position.y + r.position.y),
                        0.5f * (l.position.z + r.position.z)};
        quad(0, 0, 1, 1, XrVector3f{0, 0, -far_}, 2 * far_ / p0, 2 * far_ / p1, true);
        return n;
    }
    // The game's fade sheet (a mission fading into a film, or in from black) lies in the HUD's picture, over all
    // of it: shown in the HUD's parts it darkened those alone - panes of shadow on the monitors and the glass.
    // While it is there (fadeProbe finds it), a patch of the sheet alone is shown, over the whole view, and no HUD.
    if (g_fadeA > 0) {
        const float du = 3.0f / g_apiHudSc.w, dv = 3.0f / g_apiHudSc.h;
        const float *pt = g_fadePts[g_fadePt];
        quad(pt[0] - du, pt[1] - dv, pt[0] + du, pt[1] + dv, XrVector3f{0, 0, -far_}, 40 * far_, 40 * far_, true);
        return n;
    }
    // the cockpit's sway for what is fixed to the cockpit - the glass, the near frame: view space (z forward, game
    // metres) -> the runtime's (z back, metres), as on the mod's own way
    XrQuaternionf swq = {0, 0, 0, 1};
    XrVector3f swt = {0, 0, 0};
    const bool sway = g_swayValid && g_swayOn;
    if (sway) {
        const float sg[3] = {1, 1, -1};
        float Rx[9];
        for (int a = 0; a < 3; ++a)
            for (int c = 0; c < 3; ++c) Rx[a * 3 + c] = sg[a] * g_swayR[a * 3 + c] * sg[c];
        swq = qfromm(Rx);
        const float k = g_swayGain / g_vr.cockpitScale;
        swt = {g_swayT[0] * k, g_swayT[1] * k, -g_swayT[2] * k};
    }
    auto swayed = [&](XrVector3f l) {
        if (!sway) return l;
        const XrVector3f r = qrot(swq, l);
        return XrVector3f{r.x + swt.x, r.y + swt.y, r.z + swt.z};
    };
    static GlassItem gi[MC_GLASSES];
    static McRects rects;
    vrHudParts(end.cam, end.nCam, rects, gi, (int)room);
    const float glance = apiGlanceTaken(); // (about the upright axis; the runtime's axes: x right, y up, z back)
    const XrQuaternionf glanceQ = {0, sinf(0.5f * glance), 0, cosf(0.5f * glance)};
    // A glance of the game's to a side is taken out of the eyes (api.cpp): the pilot looks there himself. The
    // game aims there, and drew the cross-hair and the marks on targets for its turned camera: the far middle
    // lies where that camera looks - seen when the pilot looks there, and each mark on its target. What is
    // read rather than aimed with stays ahead: the top strip, the side columns, a hint's band. With monitors
    // the middle and the columns are one part, right across the picture: for a glance the middle is cut out
    // of it, as far as there are layers for the pieces (core.h, mcTurnedRects). (Left whole and ahead, the
    // cross-hair stayed there, and only the torso mark went to the side.)
    static McRects shown;
    float mid[4] = {}; // (no glance: empty, nothing is cut)
    if (glance != 0) mid[0] = g_vr.hudLeft, mid[1] = g_vr.hudTop, mid[2] = g_vr.hudRight, mid[3] = g_vr.hudBottom;
    const float noBand[2] = {-1, -1};
    const bool band = g_wideFrame != ~0u && g_frame - g_wideFrame <= 3;
    const int lost = mcTurnedRects(rects, mid, band ? g_wideBand : noBand, (int)room, shown);
    static int lostTold;
    if (lost > lostTold) {
        lostTold = lost;
        logf("hud: %d parts for %u layers - %d of them left out", shown.n + lost, room, lost);
    }
    for (int i = 0; i < shown.n; ++i) {
        const float *r = shown.rc[i];
        const float u0 = r[0], v0 = r[1], u1 = r[2], v1 = r[3];
        if (r[4] >= MC_GLASS) { // on the cockpit's glass: where its part's middle is seen from the seat, facing it
            const bool solid = r[4] >= MC_GLASS_OPAQUE;
            const GlassItem &it = gi[(int)r[4] - (solid ? MC_GLASS_OPAQUE : MC_GLASS)];
            float gp[3], gq[4];
            const float gd = it.fixed ? far_ : it.dist; // (fixed: with the cross-hair - state.h)
            mcGlassPose(it.right, it.up, gd, gp, gq);
            const float mu = mcGlassScale(it.width, gd, it.base[2] - it.base[0]),
                        mv = mu * (float)g_apiHudSc.h / (float)g_apiHudSc.w;
            const XrQuaternionf lq = {gq[0], gq[1], gq[2], gq[3]};
            const XrVector3f off = qrot(lq, XrVector3f{mu * 0.5f * (u0 + u1 - it.base[0] - it.base[2]),
                                                       -mv * 0.5f * (v0 + v1 - it.base[1] - it.base[3]), 0});
            const XrVector3f at = {gp[0] + off.x, gp[1] + off.y, gp[2] + off.z};
            quad(u0, v0, u1, v1, it.fixed ? at : swayed(at), mu * (u1 - u0), mv * (v1 - v0), !solid);
            hq[n - 1].pose.orientation = qmul(ref.orientation, sway && !it.fixed ? qmul(swq, lq) : lq);
            continue;
        }
        const bool nearPart = r[4] == MC_NEAR || r[4] == MC_NEAR_OPAQUE;
        const bool opaque = r[4] == MC_NEAR_OPAQUE || r[4] == MC_FAR_OPAQUE; // (a small camera's window)
        const float D = nearPart ? g_vr.hudNear : far_, sc = nearPart ? g_vr.hudPanelScale : 1.0f;
        const float W = sc * 2 * D / p0, H = sc * 2 * D / p1;
        const bool aimed = mcAimed(r[4]); // where the game's glance looks
        XrVector3f local = {0.5f * W * ((u0 + u1) - 1), 0.5f * H * (1 - (v0 + v1)), -D};
        if (nearPart) local.x += g_vr.panelX, local.y += g_vr.panelY;
        // (the torso mark: with the cross-hair shown smaller, as much smaller and nearer to it - as on the mod's
        // own way; otherwise higher, clear of the dashboard)
        const bool twistSmall = r[4] == MC_FAR_UP && g_crossShown && g_crossSc != XR_NULL_HANDLE &&
                                !(g_fadeA > 0) && g_vr.crossScale < 0.995f && g_apiHudSc.w && g_apiHudSc.h;
        if (twistSmall) {
            const float cu = ((float)g_crossX + 0.5f * (float)g_crossW) / (float)g_apiHudSc.w,
                        cv = ((float)g_crossY + 0.5f * (float)g_crossH) / (float)g_apiHudSc.h;
            const float cx = 0.5f * W * (2 * cu - 1), cy = 0.5f * H * (1 - 2 * cv);
            local.x = cx + (local.x - cx) * g_vr.crossScale, local.y = cy + (local.y - cy) * g_vr.crossScale;
        } else if (r[4] == MC_FAR_UP) {
            local.y -= g_vr.twistDv * H;
        }
        const float shrink = r[4] == MC_FAR_SMALL || twistSmall ? g_vr.crossScale
                             : r[4] == MC_FAR_OPAQUE            ? g_vr.zoomWinScale
                                                                : 1.0f;
        if (aimed) local = qrot(glanceQ, local);
        quad(u0, v0, u1, v1, nearPart ? swayed(local) : local, W * (u1 - u0) * shrink,
             H * (v1 - v0) * shrink, !opaque);
        if (nearPart && sway) hq[n - 1].pose.orientation = qmul(ref.orientation, swq);
        if (aimed) hq[n - 1].pose.orientation = qmul(ref.orientation, glanceQ);
    }
    return n;
}

// ---- [vr] turn_between: one picture more, half way between two of the game's (between.cpp) ----
static struct {
    bool ok = false;                        // the last frame's picture may be shown once more, turned
    XrSwapchain sc[2] = {};                 // its own images, as large as the eyes'
    std::vector<XrSwapchainImageD3D11KHR> img[2];
    int made = 0;                           // 1: they are there, -1: they could not be made
    XrCompositionLayerProjection proj = {}; // the last frame's layer
    XrCompositionLayerProjectionView pv[2] = {};
    ID3D11Texture2D *tex[2] = {};           // its pictures (the runtime's images, filled again only three frames later)
    float tn[2][4] = {};                    // its views, before the app's images were trimmed
    UINT w = 0, h = 0;
    XrPosef ref = {};
    float base[12] = {};                    // the game camera's matrix of that frame
    LONGLONG at = 0;                        // when it was handed over
    float dt = 0;                           // ms from a frame to the next, smoothed
    float waited = 0;                       // how long the picture between waited for the graphics chip (inset_auto)
    unsigned shown = 0, frames = 0;         // for the log
    double deg = 0;
} s_btw;

static void betweenKeep(bool ok, const XrCompositionLayerProjection &proj, const XrCompositionLayerProjectionView *pv) {
    if (!betweenOn()) return;
    const LONGLONG now = perfNow();
    const float ms = s_btw.at ? (float)((double)(now - s_btw.at) * 1000 / (double)perfFreq()) : 0;
    if (ms > 5 && ms < 100) s_btw.dt = s_btw.dt > 0 ? s_btw.dt + 0.2f * (ms - s_btw.dt) : ms;
    s_btw.at = now;
    ID3D11ShaderResourceView *ck[2];
    s_btw.ok = ok && s_apiBaseOk && g_mechSeated && !g_mechSeat.outside && g_vr.haveRef && betweenMasks(0, false, ck) &&
               betweenMasks(1, false, ck);
    if (!s_btw.ok) return;
    s_btw.proj = proj;
    s_btw.w = g_vr.eyeW, s_btw.h = g_vr.eyeH;
    insetUsed(&s_btw.w, &s_btw.h);
    for (int e = 0; e < 2; ++e) {
        s_btw.pv[e] = pv[e];
        s_btw.tex[e] = g_apiTex[e];
        const XrFovf &f = g_apiFov[e];
        const float tn[4] = {tanf(f.angleLeft), tanf(f.angleRight), tanf(f.angleUp), tanf(f.angleDown)};
        memcpy(s_btw.tn[e], tn, sizeof tn);
    }
    s_btw.ref = g_vr.ref;
    memcpy(s_btw.base, s_apiBase, sizeof s_btw.base);
    if (++s_btw.frames >= 600) {
        logf("between: %u of %u frames had a picture more after them, turned by %.2f degrees in the mean", s_btw.shown, s_btw.frames,
             s_btw.shown ? s_btw.deg / s_btw.shown : 0);
        s_btw.frames = s_btw.shown = 0, s_btw.deg = 0;
    }
}

static bool betweenChains() {
    if (s_btw.made) return s_btw.made > 0;
    s_btw.made = -1;
    for (int e = 0; e < 2; ++e) {
        XrSwapchainCreateInfo ci = {XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        ci.format = g_vr.hudFormat;
        ci.sampleCount = ci.faceCount = ci.arraySize = ci.mipCount = 1;
        ci.width = g_vr.eyeW, ci.height = g_vr.eyeH;
        if (!vrCheck(g_vr.CreateSwapchain(g_vr.session, &ci, &s_btw.sc[e]), "xrCreateSwapchain (between)")) return false;
        uint32_t n = 0;
        g_vr.EnumerateSwapchainImages(s_btw.sc[e], 0, &n, nullptr);
        s_btw.img[e].assign(n, {XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
        if (!n || XR_FAILED(g_vr.EnumerateSwapchainImages(s_btw.sc[e], n, &n, (XrSwapchainImageBaseHeader *)s_btw.img[e].data())))
            return false;
    }
    s_btw.made = 1;
    logf("between: images of %u x %u for the pictures between", g_vr.eyeW, g_vr.eyeH);
    return true;
}

static const float BETWEEN_DEG = 0.12f; // (a pixel and a half in the middle: less is not seen)
bool vrApiTurns() {
    static float was[12];
    static unsigned frame = ~0u, wasFrame = ~0u;
    static bool turns;
    if (frame == g_frame) return turns;
    float q[4] = {0, 0, 0, 1};
    if (s_apiBaseOk && wasFrame + 1 == g_frame) mcTurnQuat(s_apiBase, was, s_apiA, q);
    turns = 2 * acosf(fminf(1.0f, fabsf(q[3]))) / MC_RAD >= BETWEEN_DEG;
    if (s_apiBaseOk) memcpy(was, s_apiBase, sizeof was), wasFrame = g_frame;
    frame = g_frame;
    return turns;
}

void vrApiBetween(ID3D11DeviceContext *ctx) {
    if (!s_btw.ok || !g_apiBegun || s_turnOn || !betweenOn() || !s_apiBaseOk || !(s_btw.dt > 18)) return;
    const float since = (float)((double)(perfNow() - s_btw.at) * 1000 / (double)perfFreq());
    if (since < 0.42f * s_btw.dt) return;
    s_btw.ok = false; // (once)
    if (since > 0.85f * s_btw.dt && !g_shotBetween) return; // (too late: the next picture is as good as there)
    float step[4], dq[4];
    mcTurnQuat(s_apiBase, s_btw.base, s_apiA, step);
    const float deg = 2 * acosf(fminf(1.0f, fabsf(step[3]))) / MC_RAD;
    if (deg < BETWEEN_DEG || deg > 20) return; // (nothing to see, or a cut)
    mcQuatPow(step, fminf(fmaxf(since / s_btw.dt, 0.4f), 0.6f), dq);
    if (!betweenChains()) return;
    PerfScope perf(PF_OURS);
    XrCompositionLayerProjectionView pv[2] = {s_btw.pv[0], s_btw.pv[1]};
    ID3D11Texture2D *at[2] = {};
    for (int e = 0; e < 2; ++e) {
        uint32_t i = 0;
        XrSwapchainImageAcquireInfo ai = {XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        XrSwapchainImageWaitInfo wi = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        wi.timeout = XR_INFINITE_DURATION;
        XrSwapchainImageReleaseInfo ri = {XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        if (XR_FAILED(g_vr.AcquireSwapchainImage(s_btw.sc[e], &ai, &i))) return;
        g_vr.WaitSwapchainImage(s_btw.sc[e], &wi);
        float rows[12];
        turnRows(s_btw.pv[e].pose, s_btw.ref, dq, rows);
        const bool ok = i < s_btw.img[e].size() &&
                        betweenDraw(ctx, s_btw.tex[e], s_btw.img[e][i].texture, rows, s_btw.tn[e], s_btw.w, s_btw.h);
        at[e] = ok ? s_btw.img[e][i].texture : nullptr;
        if (e && at[0] && at[1] && g_shotBetween) {
            g_shotOne = 1;
            shotFrame(ctx, at[0], at[1], nullptr, "the picture between");
            g_shotBetween = false;
        }
        g_vr.ReleaseSwapchainImage(s_btw.sc[e], &ri);
        if (!ok) return;
        pv[e].subImage.swapchain = s_btw.sc[e];
    }
    gpuMark(ctx, "the picture between");
    XrCompositionLayerProjection proj = s_btw.proj;
    proj.views = pv;
    const XrCompositionLayerBaseHeader *layer = (const XrCompositionLayerBaseHeader *)&proj;
    XrFrameEndInfo ei = {XR_TYPE_FRAME_END_INFO};
    ei.displayTime = g_apiFs.predictedDisplayTime;
    ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    ei.layerCount = 1;
    ei.layers = &layer;
    const LONGLONG t0 = perfNow();
    const XrResult r = g_vr.EndFrame(g_vr.session, &ei);
    s_btw.waited = (float)((double)(perfNow() - t0) * 1000 / (double)perfFreq());
    const XrResult b = g_vr.BeginFrame(g_vr.session, nullptr); // (the frame in the making goes on)
    static unsigned told;
    if ((XR_FAILED(r) || XR_FAILED(b)) && told++ < 3) logf("between: xrEndFrame %d, xrBeginFrame %d", (int)r, (int)b);
    ++s_btw.shown, s_btw.deg += deg;
}

// the layers of the frame that ended last (they live in vrApiEnd's own storage)
static const XrCompositionLayerBaseHeader *g_apiLayers[VR_LAYERS];
static uint32_t g_apiLayerN;
// [vr] menus_in_eyes: this frame's screens (none: black) drawn into the eyes' images, and the layer that shows them
// told in their place. false: the layers stay as they are.
static bool vrMenuEyes(ID3D11DeviceContext *ctx, const XrCompositionLayerBaseHeader **layers, uint32_t *nl) {
    if (s_menuViewFrame == ~0u || g_frame - s_menuViewFrame > 60) return false;
    g_vrEyesFrame = g_frame; // (main.cpp puts the runtime's window in front by it)
    // Not before that window is in front: the picture split for the two eyes stood on the flat screen else.
    static HWND front;
    static DWORD since;
    if (!since) {
        if (!front || !IsWindow(front)) front = FindWindowW(L"OpenXR Simulator", nullptr);
        static DWORD asked;
        if (!asked) asked = GetTickCount() | 1;
        const bool there = !front || GetForegroundWindow() == front;
        if (!there && GetTickCount() - asked < 3000) return false;
        since = GetTickCount() | 1;
        logf("vr: frame %u: [vr] menus_in_eyes - menus and loading are handed over as the eyes' pictures (%s)", g_frame,
             !front  ? "no window of the runtime's"
             : there ? "its window is in front"
                     : "its window did NOT come to the front");
    }
    if (!vrApiEyeSize()) return false;
    for (int e = 0; e < 2; ++e) {
        XrSwapchainImageAcquireInfo ai = {XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        uint32_t idx = 0;
        if (XR_FAILED(vrAcquire(g_vr.sc[e], &ai, &idx))) {
            vrApiRelease();
            return false;
        }
        g_apiHeld[e] = true;
        XrSwapchainImageWaitInfo wi = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        wi.timeout = XR_INFINITE_DURATION;
        if (XR_FAILED(vrWaitImage(g_vr.sc[e], &wi))) {
            vrApiRelease();
            return false;
        }
        g_apiTex[e] = g_vr.img[e][idx].texture;
    }
    static XrCompositionLayerProjectionView pv[2];
    static XrCompositionLayerProjection proj;
    proj = {XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    // (at the images' whole size: what a quality step saves there is for the battle, a menu has no need of it)
    const UINT useW = g_vr.eyeW, useH = g_vr.eyeH;
    for (int e = 0; e < 2; ++e) {
        pv[e] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
        pv[e].pose = s_menuView[e].pose;
        pv[e].fov = s_menuView[e].fov;
        pv[e].subImage.swapchain = g_vr.sc[e];
        pv[e].subImage.imageRect.extent = {(int32_t)useW, (int32_t)useH};
    }
    proj.space = g_vr.space;
    proj.viewCount = 2;
    proj.views = pv;
    const bool ok = recCompose(ctx, layers, *nl, &proj, g_apiTex, true);
    vrApiRelease();
    if (!ok) return false;
    if (s_hostRenew > 0 && GetTickCount() - s_hostAt > (DWORD)s_hostRenew * 1000) hostRenew("host_renew");
    for (XrCompositionLayerProjectionView &v : pv) hostTrim(v);
    layers[0] = (const XrCompositionLayerBaseHeader *)&proj;
    *nl = 1;
    return true;
}

void vrApiEnd(ID3D11DeviceContext *ctx, const ApiEnd &end) {
    // ([vr] world_turn: from here to the layers told this thread holds the lock - the other images are filled, swap
    // chains made anew)
    std::unique_lock<std::mutex> turnLock(s_turnM, std::defer_lock);
    if (s_turnOn) {
        // The wait for the thread's next frame and for the graphics card to be done with the frame before this
        // one - here, with this frame's draws handed to the card already, as on the mod's own way. (At the
        // frame's beginning it waited for the frame just ended: the card stood idle while the game made the next
        // one, a frame took the processor's time and the card's one after the other - 34 pictures a second
        // where there were 50 without world_turn.)
        {
            PerfScope perf(PF_WAIT);
            turnWait();
        }
        turnLock.lock();
    }
    const bool drawn = end.stereo && g_apiHeld[0] && g_apiHeld[1];
    ID3D11Texture2D *hud = drawn && end.hud ? vrApiMenuOnly(ctx, end.hud, end.paused) : end.hud;
    g_apiScreenWhole = end.paused && hud == end.hud;
    // ([vr] menu_scale=0: the menu is left over the HUD as the game draws it, in the HUD's parts; the fixed screen
    // and the HUD that goes with the head show the whole picture anyway)
    if (end.paused && !g_apiScreenWhole && (g_vr.menuScale <= 0 || !g_vr.tracking || !g_vr.hudLayer)) hud = end.hud;
    g_apiHoldA = drawn ? end.hold : 0;
    // the eyes' pictures are finished: their edges smoothed (aa.cpp), before a diagnosis picture or the video takes them
    // (Also while a mission's first pictures are held back, dark: they are not shown, but what the mod makes at
    // its first picture is made then - the smoothing's targets here, the HUD's screen and the turned picture's
    // shaders below. Made in the first picture shown, the picture stood for a moment right after it came up.)
    for (int e = 0; drawn && !insetOn() && e < 2; ++e) aaApply(ctx, g_apiTex[e]); // (else: inset.cpp)
    const bool rec = g_apiBegun && recBegin();
    if (drawn && !end.dark) markDraw(ctx, hud, end, rec || shotDue());
    if (drawn && end.dark && s_turnOn && s_tdDev && s_tdState == 0) { // (under the thread's lock, as the thread)
        s_tdState = turnDrawMake() ? 1 : -1;
        logf(s_tdState == 1 ? "vr: world_turn - the turned picture's shaders are made while the picture is held back"
                            : "vr: world_turn - no shaders: the picture goes as it was drawn");
    }
    if (drawn || end.flat)
        // (a menu in depth has a picture for each eye too, lab.cpp: both are taken)
        shotFrame(ctx, drawn ? g_apiTex[0] : end.flat, drawn ? g_apiTex[1] : end.flatR, drawn ? hud : nullptr,
                  drawn ? "both eyes, the renderer's own" : end.flatR ? "both eyes, a menu in depth" : "one flat picture");
    // This frame's picture goes into the video (rec.cpp): the eyes' images are copied while they are still held -
    // once released they are the runtime's.
    for (int e = 0; rec && drawn && !end.dark && e < 2; ++e) recImage(g_vr.sc[e], ctx, g_apiTex[e], false);
    // ([vr] layers_in_eyes: the eyes' images stay held until the frame's screens are drawn into them, below)
    static int mergeWant = -1;
    if (mergeWant < 0) {
        mergeWant = (int)GetPrivateProfileIntW(L"vr", L"layers_in_eyes", 0, (g_dir + L"mw4vr.ini").c_str()) != 0;
        g_recMerge = mergeWant != 0;
    }
    const bool merge = mergeWant && !s_turnOn && g_apiBegun && drawn && !end.dark && g_vr.tracking;
    if (!merge) vrApiRelease();
    if (!g_apiBegun) return;
    g_apiBegun = false;
    static XrCompositionLayerProjectionView pv[2];
    static XrCompositionLayerProjection proj;
    static XrCompositionLayerQuad hq[VR_LAYERS];
    const XrCompositionLayerBaseHeader **layers = g_apiLayers;
    uint32_t nl = 0;
    pv[0] = pv[1] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
    proj = {XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    if (drawn && !end.dark) {
        static XrCompositionLayerQuad sq[2];
        if (g_vr.tracking) {
            UINT useW = g_vr.eyeW, useH = g_vr.eyeH;
            insetUsed(&useW, &useH);
            for (int e = 0; e < 2; ++e) {
                pv[e].pose = g_apiPose[e];
                pv[e].fov = g_apiFov[e];
                pv[e].subImage.swapchain = g_vr.sc[e];
                pv[e].subImage.imageRect.extent = {(int32_t)useW, (int32_t)useH};
            }
            g_vrEyesFrame = g_frame;
            proj.space = g_vr.space;
            proj.viewCount = 2;
            proj.views = pv;
            layers[nl++] = (const XrCompositionLayerBaseHeader *)&proj;
        } else {
            // the fixed screen: each eye's picture on a screen of its own before that eye, ipd_m apart - what is
            // far in the picture is far in the headset
            const float D = g_vr.distance > 0.1f ? g_vr.distance : 2.5f;
            for (int e = 0; e < 2; ++e) {
                XrCompositionLayerQuad &q = sq[e];
                q = {XR_TYPE_COMPOSITION_LAYER_QUAD};
                q.space = g_vr.space;
                q.eyeVisibility = e ? XR_EYE_VISIBILITY_RIGHT : XR_EYE_VISIBILITY_LEFT;
                q.subImage.swapchain = g_vr.sc[e];
                q.subImage.imageRect.extent = {(int32_t)g_vr.eyeW, (int32_t)g_vr.eyeH};
                const XrVector3f at = qrot(g_vr.ref.orientation, XrVector3f{(e ? 0.5f : -0.5f) * g_vr.ipd, 0, -D});
                q.pose.orientation = g_vr.ref.orientation;
                q.pose.position = {g_vr.ref.position.x + at.x, g_vr.ref.position.y + at.y, g_vr.ref.position.z + at.z};
                q.size = {g_vr.width, g_vr.width};
                layers[nl++] = (const XrCompositionLayerBaseHeader *)&q;
            }
        }
        if (end.hud && end.p00 > 0 && end.p11 > 0 && g_apiWanted && g_vr.haveRef) {
            // The cross-hair is taken out of the HUD's picture by its colour and shown smaller about its own middle;
            // a target's mark stays in the picture, at its size, on its target. (The cross-hair's part shrunk as a
            // whole took the mark with it: near the cross-hair the mark wandered off its target.)
            const bool cross = vrCrossWanted(end);
            if (vrApiPut(g_apiHudSc, ctx, hud, "the HUD", cross ? 2 : 1)) {
                fadeProbe(ctx, end.hud);
                wideProbe(ctx, end.hud);
                const bool crossNow = g_crossShown && g_crossSc != XR_NULL_HANDLE && !(g_fadeA > 0);
                const uint32_t n = vrApiHud(hq, VR_LAYERS - nl - (crossNow ? 1 : 0), end);
                if (end.paused && n == 1 && hq[0].subImage.imageRect.extent.width + 2 >= (int32_t)g_apiHudSc.w)
                    vrPointKeep(hq, 1);
                for (uint32_t k = 0; k < n; ++k) layers[nl++] = (const XrCompositionLayerBaseHeader *)&hq[k];
                if (crossNow) {
                    const float far_ = g_vr.hudDistance > 0.1f ? g_vr.hudDistance : 200.0f;
                    const float u0 = (float)g_crossX / g_apiHudSc.w, v0 = (float)g_crossY / g_apiHudSc.h,
                                u1 = (float)(g_crossX + g_crossW) / g_apiHudSc.w,
                                v1 = (float)(g_crossY + g_crossH) / g_apiHudSc.h;
                    const float W = 2 * far_ / end.p00, H = 2 * far_ / end.p11;
                    // (with a glance of the game's it lies where the glance looks, as the far middle does -
                    // vrApiHud: its own layer stayed ahead, and the pilot looking to the arm's side had none)
                    const float glance = apiGlanceTaken();
                    const XrQuaternionf glanceQ = {0, sinf(0.5f * glance), 0, cosf(0.5f * glance)};
                    const XrVector3f wpos =
                        qrot(g_vr.ref.orientation, qrot(glanceQ, XrVector3f{0.5f * W * ((u0 + u1) - 1),
                                                                             0.5f * H * (1 - (v0 + v1)), -far_}));
                    XrCompositionLayerQuad &cq = hq[n];
                    cq = {XR_TYPE_COMPOSITION_LAYER_QUAD};
                    cq.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
                    cq.space = g_vr.space;
                    cq.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
                    cq.subImage.swapchain = g_crossSc;
                    cq.subImage.imageRect.extent = {(int32_t)g_crossW, (int32_t)g_crossH};
                    cq.pose.orientation = qmul(g_vr.ref.orientation, glanceQ);
                    cq.pose.position = {g_vr.ref.position.x + wpos.x, g_vr.ref.position.y + wpos.y,
                                        g_vr.ref.position.z + wpos.z};
                    cq.size = {W * (u1 - u0) * g_vr.crossScale, H * (v1 - v0) * g_vr.crossScale};
                    layers[nl++] = (const XrCompositionLayerBaseHeader *)&cq;
                }
            }
        }
    } else if (drawn && end.dark) {
        // (held back: the HUD's picture goes into its screen and the cross-hair into its own, shown by no layer -
        // so both screens are there when the picture comes up)
        if (end.hud && end.p00 > 0 && end.p11 > 0 && g_apiWanted && g_vr.haveRef)
            vrApiPut(g_apiHudSc, ctx, hud, "the HUD", g_vr.tracking && g_vr.hudLayer && !g_helpOn ? 2 : 1);
        // ([vr] menus_in_eyes: the loading's last picture stays till the battle's comes - ten seconds of black else,
        // where the first battle's cockpit is made ready)
        if (vrMenusInEyes() && g_frame - s_flatFrame <= 2) {
            s_flatFrame = g_frame;
            for (uint32_t k = 0; k < s_flatN; ++k) layers[nl++] = (const XrCompositionLayerBaseHeader *)&s_flatQ[k];
        }
    } else if (!end.stereo && end.flat && g_apiWanted && vrApiPut(g_apiFlat, ctx, end.flat, "menus")) {
        if (end.flatR && vrApiPut(g_apiFlatR, ctx, end.flatR, "menus, the right eye")) {
            // [vr] menu_3d: a picture for each eye, each on the screen its relief was made for - screen_width wide,
            // screen_distance away, ipd_m apart, as on the mod's own way
            const float dist = g_vr.distance > 0.1f ? g_vr.distance : 2.5f;
            const float width = g_vr.width > 0.1f ? g_vr.width : 4.0f;
            const float height = width * (float)g_apiFlat.h / (float)g_apiFlat.w;
            for (int e = 0; e < 2; ++e) {
                XrCompositionLayerQuad &q = hq[e];
                vrApiQuad(q, e ? g_apiFlatR : g_apiFlat, dist, width, height, false);
                q.eyeVisibility = e ? XR_EYE_VISIBILITY_RIGHT : XR_EYE_VISIBILITY_LEFT;
                const XrVector3f side = qrot(q.pose.orientation, XrVector3f{(e ? 0.5f : -0.5f) * g_vr.ipd, 0, 0});
                q.pose.position = {q.pose.position.x + side.x, q.pose.position.y + side.y, q.pose.position.z + side.z};
                layers[nl++] = (const XrCompositionLayerBaseHeader *)&q;
            }
        } else {
            // menus, loading, films: the game's picture as a screen 3 m away
            const float dist = 3.0f, width = 3.6f;
            vrApiQuad(hq[0], g_apiFlat, dist, width, width * (float)g_apiFlat.h / (float)g_apiFlat.w, false);
            layers[nl++] = (const XrCompositionLayerBaseHeader *)&hq[0];
        }
        recScreen(g_apiFlat.sc);
        s_flatN = min(nl, 2u), s_flatFrame = g_frame;
        for (uint32_t k = 0; k < s_flatN; ++k) s_flatQ[k] = hq[k];
        vrPointKeep(hq, s_flatN);
    }
    // [vr] layers_in_eyes=1: a runtime that shows one screen beside the eyes' pictures and no more (WinlatorXR's, on
    // the headset itself) gets the eyes' pictures alone - the frame's screens are drawn into them here (rec.cpp),
    // while the images are still held.
    gpuMark(ctx, "HUD's screens");
    if (merge && nl > 1 && layers[0] == (const XrCompositionLayerBaseHeader *)&proj &&
        recCompose(ctx, layers, nl, &proj, g_apiTex))
        nl = 1;
    gpuMark(ctx, "screens into the eyes");
    // (after the screens: they are drawn over the whole picture, and left out of it here they moved by a pixel)
    if (nl && layers[0] == (const XrCompositionLayerBaseHeader *)&proj) {
        if (s_hostRenew > 0 && GetTickCount() - s_hostAt > (DWORD)s_hostRenew * 1000) hostRenew("host_renew");
        for (XrCompositionLayerProjectionView &v : pv) hostTrim(v);
    }
    if (merge) vrApiRelease();
    if (rec) recFrame(ctx, layers, nl); // what the headset is about to show, into the video
    if (drawn && !end.dark)
        s_menuRefOk = false; // (the next menu stands where the pilot looks then)
    else if (vrMenusInEyes())
        vrMenuEyes(ctx, layers, &nl);
    if (s_turnOn) {
        // The thread hands them over, from its next frame on, and carries the eyes' pictures on between the game's
        // frames: from the mech's seat, and with [vr] world_outside from outside too (turnPublish).
        for (int e = 0; e < 2; ++e) turnMaskCopy(ctx, e, (uint32_t)s_tset); // (the masks: api.cpp, in WORLD_DONE)
        const bool turnable = drawn && !end.dark && !end.paused && g_vr.tracking && s_apiBaseOk &&
                              ((g_mechSeated && !g_mechSeat.outside) || s_tOutside > 0);
        g_apiLayerN = nl;
        turnPublish(layers, nl, turnable, g_apiFs, s_apiBase, s_apiA);
        turnLock.unlock();
        paceReset();
        if (drawn && ++g_vr.frames == 1) logf("vr: first frame submitted (the renderer's own stereo, world_turn)");
        return;
    }
    XrFrameEndInfo ei = {XR_TYPE_FRAME_END_INFO};
    ei.displayTime = g_apiFs.predictedDisplayTime;
    ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    ei.layerCount = g_apiLayerN = nl;
    ei.layers = layers;
    XrResult endR;
    {
        PerfScope perf(PF_END);
        const LONGLONG t0 = insetOn() ? perfNow() : 0;
        endR = g_vr.EndFrame(g_vr.session, &ei);
        if (insetOn() && drawn && !end.dark)
            insetPace((float)((double)(perfNow() - t0) * 1000.0 / (double)perfFreq()) + s_btw.waited);
        s_btw.waited = 0;
    }
    betweenKeep(XR_SUCCEEDED(endR) && merge && nl == 1 && !end.paused, proj, pv);
    if (XR_SUCCEEDED(endR) && nl > 0)
        paceEnded(g_apiFs); // ([vr] half_rate, and the "pace:" line of the log)
    else
        paceReset();
    if (!vrCheck(endR, "xrEndFrame")) {
        static unsigned told;
        if (told++ < 2)
            for (uint32_t i = 1; i < nl; ++i) {
                const XrCompositionLayerQuad &q = hq[i - 1];
                logf("vr:   layer %u: rect %d %d %d x %d of %u x %u, size %.3f x %.3f", i,
                     q.subImage.imageRect.offset.x, q.subImage.imageRect.offset.y, q.subImage.imageRect.extent.width,
                     q.subImage.imageRect.extent.height, g_apiHudSc.w, g_apiHudSc.h, q.size.width, q.size.height);
            }
    }
    if (drawn && ++g_vr.frames == 1) logf("vr: first frame submitted (the renderer's own stereo)");
}
