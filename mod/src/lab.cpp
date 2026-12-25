// ---------------------------------------------------------------------------------------------
// The MechLab's mech in depth: [vr] menu_3d=1 (as it comes; 0 = off), on the mod's own way ([vr] api=0). With mw4hook's
// interface ([vr] api=1) a menu is a relief too, of its whole picture (labApi below); the mech stays flat there.
//
// A menu is one flat picture, the same for both eyes. The MechLab's turning mech is no picture, though: the
// renderer draws it as models, in a "3D" part of the frame with a camera and a depth buffer of its own (some 25
// DrawIndexed calls, each with its matrix into clip space, g_mlrToClip), between the flat backdrop and the flat
// buttons. Here each of those draws is made twice - once for each eye, the camera a little to the side - into
// two images of the mod's own, and not into the frame. The menu's flat draws are made for each eye as well, each
// a little to the side as its place in the frame's order says ("The menu in layers" below, [vr] menu_3d_layers
// scales that depth, 0 = all in the screen's plane), and the mech's image goes between them: it stands as a small
// model, with depth, before the flat hangar and behind the panels.
// menu_3d=2: as 1, and the window on the desktop shows the right eye's picture half over the left eye's.
//
// The camera's step to the side is a shear in clip space: x' = x -/+ k (w - w0). w0 is the distance of the mech's
// middle (the mean of its parts' own, a frame late), which stays where the flat picture had it; what is nearer
// comes out of the screen. k = ipd / the screen's width is what a model on a screen that wide shows to eyes that
// far apart; [vr] menu_3d_depth scales it (below 0: the other way round, to see what it does).
#include "mod.h"

int g_labOn;
static float g_labDepth = 1.0f;

struct LabEye {
    ID3D11Texture2D *col, *z, *out, *lay;
    ID3D11RenderTargetView *rtv, *outRtv, *layRtv;
    ID3D11DepthStencilView *dsv;
    ID3D11ShaderResourceView *colSrv, *zSrv, *laySrv;
};
static LabEye g_lab[2];
static UINT g_labW, g_labH, g_labOutW, g_labOutH;
static DXGI_FORMAT g_labFmt, g_labOutFmt;
static unsigned g_labFrame = ~0u; // the frame the images hold a mech of
static unsigned g_labDraws, g_labLogged;
static float g_labFar = 1.0f; // the depth nothing was drawn at
static double g_labWSum;
static unsigned g_labWN;
static float g_labW0;
static double g_labYSum;
static float g_labY0; // the height of the mech's middle (clip space, over its P11), a frame late as g_labW0
static ID3D11Buffer *g_labBuf, *g_labPsBuf;
static UINT g_labBufSz;
static std::unordered_map<void *, std::vector<uint8_t>> g_labCb; // a constant buffer -> what the game wrote last
static ID3D11VertexShader *g_labVS;
static ID3D11PixelShader *g_labPS;
static ID3D11BlendState *g_labBlend;
static ID3D11DepthStencilState *g_labNoDepth;
static ID3D11RasterizerState *g_labRaster;
static int g_labState; // 0: not made yet, 1: ready, -1: failed
// the menu as a relief (see below)
static float g_labLayers = 1.0f;
static float g_labTilt = 0.0f;  // degrees the mech is tipped, its top to the viewer (to try; it stands askew then)
// where the hangar's lines into the depth meet: so far above the picture's middle and to its right, in halves of it
static float g_labHorizon = 0.17f, g_labVanishX = 0.375f; // (measured: the hangar picture's slanted lines)
static float g_labSize = 0.6f;     // the mech's size against the game's (by the hangar's people: an Atlas 12 m)
static double g_labXSum;
static float g_labX0, g_labFeet, g_labTop, g_labFeetNow, g_labTopNow; // the mech's parts, clip space, a frame late
static bool g_labWas; // there was a mech in the frame before
static unsigned g_labTold;
// [vr] menu_3d_keys (1 as it comes): where a screen has a key map its writing, its pointer and its mech are taken out of
// the relief and stand in planes of their own. 0: they lie on the relief, as on the screens without one - a headset on
// its own made 26 pictures a second of the main menu with it, fewer than the film in it has. 2: the light way for such a
// headset, whose menus come as one finished picture - relief, writing and mech are taken apart once a frame and not for
// each eye (labApart), the place a known writing's background comes from is looked up once for the screen (ps_away); and
// an opened list is looked for in the whole picture too (labList).
static int g_labKeys = 1;
// [vr] menu_3d_whole=1, for tests on the PC: the menu's draws are left alone, its finished picture is taken (labApi) - as
// on a headset of its own, where the hooks for the draws find no place
static bool g_labWhole;
static int g_labHead = 1;       // the eyes' own places count: what is behind the screen moves as the head does
static UINT g_layW, g_layH, g_layWantW, g_layWantH;
static DXGI_FORMAT g_layFmt, g_layView;
static unsigned g_layFrame = ~0u;    // the frame the menu's pictures are being drawn in
static unsigned g_layN;              // its flat draws so far
static unsigned g_layStageN[3];      // ... and how many of them went into each stage
static unsigned g_labOutFrame = ~0u; // the frame the eyes' finished pictures (out) are of
static bool g_labInOut;              // inside the renderer's "output" label
static ID3D11VertexShader *g_labVSRelief;
static ID3D11PixelShader *g_labPSRelief, *g_labPSBack, *g_labPSFront, *g_labPSPointer, *g_labPSStands, *g_labPSAway;
static ID3D11Buffer *g_labPtrBuf;
static ID3D11Buffer *g_labVsBuf;
static ID3D11SamplerState *g_labLin;
static ID3D11DepthStencilState *g_labDepthOn;
static int g_labDump;
static ID3D11BlendState *g_labHalf;

void labReadIni() {
    const std::wstring ini = g_dir + L"mw4vr.ini";
    // (on the monitor, [vr] enabled=2, a menu is the game's flat picture: there is no second eye to give it depth)
    g_labOn = GetPrivateProfileIntW(L"vr", L"menu_3d", 1, ini.c_str()) &&
              GetPrivateProfileIntW(L"vr", L"enabled", 0, ini.c_str()) != 2 && !g_flat;
    wchar_t b[64];
    GetPrivateProfileStringW(L"vr", L"menu_3d_depth", L"1.0", b, 64, ini.c_str());
    g_labDepth = (float)_wtof(b);
    GetPrivateProfileStringW(L"vr", L"menu_3d_layers", L"1.0", b, 64, ini.c_str());
    g_labLayers = (float)_wtof(b);
    g_labDump = GetPrivateProfileIntW(L"vr", L"menu_3d_dump", 0, ini.c_str());
    g_labKeys = GetPrivateProfileIntW(L"vr", L"menu_3d_keys", 1, ini.c_str());
    g_labWhole = GetPrivateProfileIntW(L"vr", L"menu_3d_whole", 0, ini.c_str()) != 0;
    GetPrivateProfileStringW(L"vr", L"menu_3d_tilt", L"0", b, 64, ini.c_str());
    g_labTilt = (float)_wtof(b);
    GetPrivateProfileStringW(L"vr", L"menu_3d_horizon", L"0.17", b, 64, ini.c_str());
    g_labHorizon = (float)_wtof(b);
    GetPrivateProfileStringW(L"vr", L"menu_3d_vanish_x", L"0.375", b, 64, ini.c_str());
    g_labVanishX = (float)_wtof(b);
    GetPrivateProfileStringW(L"vr", L"menu_3d_size", L"0.6", b, 64, ini.c_str());
    g_labSize = (float)_wtof(b);
    g_labHead = GetPrivateProfileIntW(L"vr", L"menu_3d_head", 1, ini.c_str());
    if (g_labOn)
        logf("lab: [vr] menu_3d - a menu's backdrop as a relief (depth %.2f), the MechLab's mech drawn for each eye "
             "(depth %.2f, size %.2f, the lines into the depth meet at %.2f %.2f, tipped %.0f)%s%s",
             g_labLayers, g_labDepth, g_labSize, g_labVanishX, g_labHorizon, g_labTilt, g_labHead ? "; the head's place counts" : "", g_labDump ? "; the screens' pictures are written (menu_3d_dump)" : "");
}

// hooks.cpp: the game wrote a constant buffer anew (all of it)
// A menu is up, whose draws are taken apart here. With mw4hook's interface that is a menu's own screen alone: a
// cutscene is no battle either, but the renderer draws it for both eyes itself - taken for a menu, its draws went
// into the menu's pictures and the right eye's picture was left without them.
bool labMenu() { return g_menuMode && (!g_apiMode || (g_apiMenu && !g_labWhole)); }

void labCbData(ID3D11Resource *r, const void *p, UINT sz) {
    if (!g_labOn || !labMenu() || g_rpOwn || !p || !sz || sz > 4096) return;
    if (g_labCb.size() > 2048) g_labCb.clear();
    g_labCb[r].assign((const uint8_t *)p, (const uint8_t *)p + sz);
}

static void labDrop(LabEye &e) {
    if (e.rtv) e.rtv->Release();
    if (e.dsv) e.dsv->Release();
    if (e.colSrv) e.colSrv->Release();
    if (e.zSrv) e.zSrv->Release();
    if (e.col) e.col->Release();
    if (e.z) e.z->Release();
    e.rtv = nullptr, e.dsv = nullptr, e.colSrv = nullptr, e.zSrv = nullptr, e.col = nullptr, e.z = nullptr;
}

// the two images the mech is drawn into: as large as the game's own target, with a depth buffer each
static bool labTargets(UINT w, UINT h, DXGI_FORMAT fmt) {
    if (g_lab[0].col && g_labW == w && g_labH == h && g_labFmt == fmt) return true;
    for (LabEye &e : g_lab) labDrop(e);
    g_labW = g_labH = 0;
    D3D11_TEXTURE2D_DESC cd = {};
    cd.Width = w, cd.Height = h, cd.MipLevels = 1, cd.ArraySize = 1, cd.Format = fmt, cd.SampleDesc.Count = 1;
    cd.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    D3D11_TEXTURE2D_DESC zd = cd;
    zd.Format = DXGI_FORMAT_R32_TYPELESS;
    zd.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    D3D11_DEPTH_STENCIL_VIEW_DESC dv = {};
    dv.Format = DXGI_FORMAT_D32_FLOAT, dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    D3D11_SHADER_RESOURCE_VIEW_DESC sv = {};
    sv.Format = DXGI_FORMAT_R32_FLOAT, sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, sv.Texture2D.MipLevels = 1;
    for (LabEye &e : g_lab) {
        if (FAILED(g_dev->CreateTexture2D(&cd, nullptr, &e.col)) || FAILED(g_dev->CreateTexture2D(&zd, nullptr, &e.z)) ||
            FAILED(g_dev->CreateRenderTargetView(e.col, nullptr, &e.rtv)) ||
            FAILED(g_dev->CreateShaderResourceView(e.col, nullptr, &e.colSrv)) ||
            FAILED(g_dev->CreateDepthStencilView(e.z, &dv, &e.dsv)) ||
            FAILED(g_dev->CreateShaderResourceView(e.z, &sv, &e.zSrv))) {
            logf("lab: no images of %u x %u (format %d) for the mech - it stays in the flat picture", w, h, (int)fmt);
            for (LabEye &x : g_lab) labDrop(x);
            return false;
        }
    }
    g_labW = w, g_labH = h, g_labFmt = fmt;
    logf("lab: the mech's images are %u x %u, format %d, one for each eye", w, h, (int)fmt);
    return true;
}

// Where each eye is, seen from the screen's middle: to the side, up, and away from it (metres). The screen stands
// still in the room, so a head that moves sees what is behind the screen from another side - without that, what
// is far in a picture seems to go along with the head. ([vr] menu_3d_head=0: the eyes as if they never moved.)
static float g_eyeX[2], g_eyeY[2], g_eyeD[2];
static unsigned g_eyeFrame = ~0u;
static void labEyes() {
    if (g_eyeFrame == g_frame) return;
    g_eyeFrame = g_frame;
    const float dist = g_vr.distance > 0.2f ? g_vr.distance : 2.5f;
    float h[3] = {};
    if (g_labHead && g_vr.tracking && g_apiMode) {
        // (mw4hook's interface: a menu's frame has no eyes' poses - the head's place is asked for by itself,
        // vr.cpp. Without it what is far in a picture went along with the head: a room seemed to turn and its
        // corners to give way as the head moved to the side.)
        if (g_vr.menuHeadFrame != ~0u && g_frame - g_vr.menuHeadFrame < 30)
            for (int i = 0; i < 3; ++i)
                if (g_vr.menuHead[i] == g_vr.menuHead[i]) h[i] = max(-0.6f, min(0.6f, g_vr.menuHead[i]));
        static bool told;
        if (!told && g_vr.menuHeadFrame != ~0u)
            told = true, logf("lab: frame %u: the head's place counts in a menu too: %.2f m to the right, %.2f m up, "
                              "%.2f m back from the seat's reference",
                              g_frame, g_vr.menuHead[0], g_vr.menuHead[1], g_vr.menuHead[2]);
    } else if (g_labHead && g_vr.tracking) {
        const XrVector3f &a = g_vr.next[0].position, &b = g_vr.next[1].position;
        const float mid[3] = {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f};
        for (int i = 0; i < 3; ++i)
            if (mid[i] == mid[i]) h[i] = max(-0.6f, min(0.6f, mid[i])); // (no further than a seat allows)
    }
    for (int e = 0; e < 2; ++e) {
        g_eyeX[e] = (e ? 0.5f : -0.5f) * g_vr.ipd + h[0];
        g_eyeY[e] = h[1];
        g_eyeD[e] = max(dist + h[2], 0.5f); // (the screen is at -distance before the room's origin)
    }
}

// where the vertex shader in hand has its matrix into clip space: the buffer's slot and the bytes into it
static bool labMatrixAt(const ShaderInfo *sh, UINT *slot, UINT *off) {
    static std::unordered_map<const ShaderInfo *, uint64_t> at; // all bits set: none
    auto it = at.find(sh);
    if (it == at.end()) {
        uint64_t v = ~0ull;
        for (const CBInfo &cb : sh->cbs)
            for (const VarInfo &x : cb.vars)
                if (x.name == "g_mlrToClip" && x.size >= 64 && cb.slot < CB_SLOTS)
                    v = ((uint64_t)cb.slot << 32) | (uint64_t)x.offset;
        it = at.emplace(sh, v).first;
    }
    if (it->second == ~0ull) return false;
    *slot = (UINT)(it->second >> 32), *off = (UINT)it->second;
    return true;
}

static bool labBackdrop(); // this frame has flat draws in its backdrop's picture already

// draws.cpp, before a DrawIndexed of the game's: true - it was a part of the MechLab's mech and is drawn, into
// the eyes' images; the game's own draw is left out
bool labDraw(ID3D11DeviceContext *c, LabDrawFn fn, UINT a, UINT b, INT d) {
    if (!g_labOn || !labMenu() || !g_in3D || (void *)c != (void *)g_imm || !g_dev) return false;
    // (The MechLab draws its hangar, a flat picture, and then the mech before it. Where the frame's 3D draws come
    // before any flat draw, they are no mech: a paused battle's world, behind a screen opened from its menu - the
    // options. Taken for the mech, all of that screen became "what is worked", no backdrop was left to know the
    // screen by, and it stayed flat. The world is left to the game; the screen's flat draws are its backdrop.)
    if (g_labFrame != g_frame && !labBackdrop()) return false;
    CtxState *s = ctxOf(c);
    const ShaderInfo *sh = s->st[ST_VS].sh;
    UINT slot, off;
    if (!sh || !labMatrixAt(sh, &slot, &off)) return false;
    ID3D11Buffer *game = nullptr;
    c->VSGetConstantBuffers(slot, 1, &game);
    if (!game) return false;
    auto data = g_labCb.find(game);
    if (data == g_labCb.end() || data->second.size() < off + 64) {
        game->Release();
        return false;
    }
    ID3D11RenderTargetView *rt = nullptr;
    ID3D11DepthStencilView *ds = nullptr;
    c->OMGetRenderTargets(1, &rt, &ds);
    bool ok = rt && ds;
    if (ok && g_labFrame != g_frame) { // the frame's first part: the images, emptied
        ID3D11Resource *res = nullptr;
        rt->GetResource(&res);
        D3D11_TEXTURE2D_DESC td = {};
        ID3D11Texture2D *tex = nullptr;
        if (res && SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&tex)) && tex) {
            tex->GetDesc(&td);
            tex->Release();
        }
        if (res) res->Release();
        D3D11_RENDER_TARGET_VIEW_DESC rd = {};
        rt->GetDesc(&rd);
        ok = td.Width && td.SampleDesc.Count == 1 && labTargets(td.Width, td.Height, rd.Format);
        if (ok) {
            ID3D11DepthStencilState *st = nullptr;
            UINT ref = 0;
            c->OMGetDepthStencilState(&st, &ref);
            g_labFar = 1.0f;
            if (st) {
                D3D11_DEPTH_STENCIL_DESC dd;
                st->GetDesc(&dd);
                if (dd.DepthFunc == D3D11_COMPARISON_GREATER || dd.DepthFunc == D3D11_COMPARISON_GREATER_EQUAL)
                    g_labFar = 0.0f;
                st->Release();
            }
            const float none[4] = {0, 0, 0, 0};
            for (LabEye &e : g_lab) {
                c->ClearRenderTargetView(e.rtv, none);
                c->ClearDepthStencilView(e.dsv, D3D11_CLEAR_DEPTH, g_labFar, 0);
            }
            g_labW0 = g_labWN ? (float)(g_labWSum / g_labWN) : ((const float *)(data->second.data() + off))[15];
            g_labY0 = g_labWN ? (float)(g_labYSum / g_labWN) : 0.0f;
            g_labX0 = g_labWN ? (float)(g_labXSum / g_labWN) : 0.0f;
            g_labFeet = g_labFeetNow, g_labTop = g_labTopNow, g_labWas = g_labWN > 0;
            g_labFeetNow = 1e30f, g_labTopNow = -1e30f;
            if (g_labLogged < 3) {
                ++g_labLogged;
                logf("lab: frame %u: the mech's parts are drawn for each eye (%u in the frame before; its middle %.2f "
                     "away, the depth %s at nothing)",
                     g_frame, g_labDraws, g_labW0, g_labFar > 0.5f ? "1" : "0");
            }
            g_labWSum = 0, g_labYSum = 0, g_labXSum = 0, g_labWN = 0, g_labDraws = 0;
            g_labFrame = g_frame;
        }
    }
    const UINT sz = (UINT)data->second.size();
    if (ok && (!g_labBuf || g_labBufSz != sz)) {
        if (g_labBuf) g_labBuf->Release();
        g_labBuf = nullptr;
        D3D11_BUFFER_DESC bd = {};
        bd.ByteWidth = (sz + 15) & ~15u, bd.Usage = D3D11_USAGE_DYNAMIC, bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        // (not through the hook: the mod's own buffer is none of the game's to be looked into)
        ok = SUCCEEDED(ORIG(PFN_CreateBuffer, g_dev, VT_Dev_CreateBuffer)(g_dev, &bd, nullptr, &g_labBuf)) && g_labBuf;
        g_labBufSz = ok ? sz : 0;
    }
    if (!ok) {
        if (rt) rt->Release();
        if (ds) ds->Release();
        game->Release();
        return false;
    }
    // the pixel shader may read the same buffer
    ID3D11Buffer *ps = nullptr;
    c->PSGetConstantBuffers(slot, 1, &ps);
    const bool both = ps == game;
    const float w0 = g_labW0;
    const float width = g_vr.width > 0.1f ? g_vr.width : 4.0f;
    labEyes();
    // The matrix's rows are clip space's x, y, z, w. P11 is what the y row is longer by than the w row; z goes
    // with w (z = za w + zb).
    float g[16];
    memcpy(g, data->second.data() + off, 64);
    const float lx = sqrtf(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
    const float ly = sqrtf(g[4] * g[4] + g[5] * g[5] + g[6] * g[6]), lw = sqrtf(g[12] * g[12] + g[13] * g[13] + g[14] * g[14]);
    const float p11 = lw > 1e-6f ? ly / lw : 0.0f;
    const float za = lw > 1e-6f ? (g[8] * g[12] + g[9] * g[13] + g[10] * g[14]) / (lw * lw) : 0.0f;
    const float zb = g[11] - za * g[15];
    if (g_labDraws == 0 && g_frame % 45 == 0 && g_labTold < 8 && lw > 1e-6f && ly > 1e-6f) {
        ++g_labTold;
        logf("lab: frame %u: the mech's camera: forward (%.3f %.3f %.3f), up (%.3f %.3f %.3f) in the first part's own "
             "space, P00 %.3f P11 %.3f; the mech's middle %.2f away at %.3f of the picture's half height, its parts "
             "from %.3f to %.3f, to the side %.3f",
             g_frame, g[12] / lw, g[13] / lw, g[14] / lw, g[4] / ly, g[5] / ly, g[6] / ly, lx / lw, p11, w0,
             w0 > 1e-6f ? p11 * g_labY0 / w0 : 0.0f, w0 > 1e-6f ? g_labFeet / w0 : 0.0f, w0 > 1e-6f ? g_labTop / w0 : 0.0f,
             w0 > 1e-6f ? g_labX0 / w0 : 0.0f);
    }
    float t[16];
    memcpy(t, g, 64);
    // The mech's size ([vr] menu_3d_size): the game draws it larger than the hangar's people and barrels say. Made
    // smaller about the place it stands on - the lowest of its parts, in its middle.
    float yMidNow = g_labY0; // (its middle's height, over P11)
    if (g_labSize != 1.0f && g_labSize > 0.05f && g_labWas && p11 > 1e-6f) {
        const float k = g_labSize, piv[4] = {g_labX0, g_labFeet, za * w0 + zb, w0};
        for (int r = 0; r < 4; ++r) {
            for (int i = 0; i < 4; ++i) t[r * 4 + i] = k * g[r * 4 + i];
            t[r * 4 + 3] += (1 - k) * piv[r];
        }
        yMidNow = (g_labFeet + k * (p11 * g_labY0 - g_labFeet)) / p11;
    }
    // [vr] menu_3d_tilt: the mech tipped about its middle, its top to the viewer - its height (y over P11) and
    // its distance (w) turned into one another. (Below 0: the game's camera, if it looks down, set straight.)
    if (g_labTilt != 0.0f && p11 > 1e-6f) {
        const float ang = g_labTilt * 3.14159265f / 180.0f, cs = cosf(ang), sn = sinf(ang);
        float u[16];
        memcpy(u, t, 64);
        for (int i = 0; i < 4; ++i) {
            t[4 + i] = cs * u[4 + i] + sn * p11 * u[12 + i];
            t[12 + i] = cs * u[12 + i] - sn / p11 * u[4 + i];
        }
        t[7] += p11 * yMidNow * (1 - cs) - sn * p11 * w0;
        t[15] += w0 * (1 - cs) + sn * yMidNow;
        for (int i = 0; i < 4; ++i) t[8 + i] = u[8 + i] + za * (t[12 + i] - u[12 + i]);
    }
    // The hangar's picture is that of a camera that looks straight ahead from high up and from the left of where
    // the mech stands: its floor rises to the back, its uprights stay upright, and its lines into the depth meet
    // in a point above and to the right of the picture's middle. The game's camera for the mech looks straight
    // ahead as well (measured: no pitch), but its lines meet in the picture's middle - so the mech was seen from
    // another side than the room it stands in. It is drawn the room's way now: what is further away comes to lie
    // higher and further right (a shear, as an eye's step to the side is, and no turn), by so much that what is
    // endlessly far lies where the hangar's lines meet: [vr] menu_3d_vanish_x and menu_3d_horizon, in halves
    // of the picture from its middle.
    if (g_labHorizon != 0.0f || g_labVanishX != 0.0f) {
        const float sx = g_labVanishX, sv = g_labHorizon;
        t[0] += sx * t[12], t[1] += sx * t[13], t[2] += sx * t[14], t[3] += sx * (t[15] - w0);
        t[4] += sv * t[12], t[5] += sv * t[13], t[6] += sv * t[14], t[7] += sv * (t[15] - w0);
    }
    std::vector<uint8_t> v;
    for (int e = 0; e < 2; ++e) {
        v = data->second;
        float m[16];
        memcpy(m, t, 64);
        // (the right eye sees what is near further left; an eye that is higher sees it lower)
        const float sgn = g_labDepth * 2.0f * g_eyeX[e] / width;
        const float sgy = g_labDepth * 2.0f * g_eyeY[e] / (width * (float)g_labH / (float)max(g_labW, 1u));
        m[0] += sgn * m[12], m[1] += sgn * m[13], m[2] += sgn * m[14], m[3] += sgn * (m[15] - w0);
        m[4] += sgy * m[12], m[5] += sgy * m[13], m[6] += sgy * m[14], m[7] += sgy * (m[15] - w0);
        memcpy(v.data() + off, m, 64);
        D3D11_MAPPED_SUBRESOURCE mp;
        if (FAILED(c->Map(g_labBuf, 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) continue;
        memcpy(mp.pData, v.data(), sz);
        c->Unmap(g_labBuf, 0);
        c->VSSetConstantBuffers(slot, 1, &g_labBuf);
        if (both) c->PSSetConstantBuffers(slot, 1, &g_labBuf);
        c->OMSetRenderTargets(1, &g_lab[e].rtv, g_lab[e].dsv);
        fn(c, a, b, d);
    }
    c->VSSetConstantBuffers(slot, 1, &game);
    if (both) c->PSSetConstantBuffers(slot, 1, &game);
    c->OMSetRenderTargets(1, &rt, ds);
    g_labWSum += g[15], g_labYSum += p11 > 1e-6f ? g[7] / p11 : 0.0f, g_labXSum += g[3], ++g_labWN, ++g_labDraws;
    g_labFeetNow = min(g_labFeetNow, g[7]), g_labTopNow = max(g_labTopNow, g[7]);
    if (ps) ps->Release();
    rt->Release();
    ds->Release();
    game->Release();
    return true;
}

// ---------------------------------------------------------------------------------------------
static const UINT LAB_SLOTS = D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT; // (the renderer uses high ones)
// A captured frame's flat draws, each with what it draws: to see what a menu is made of.
static bool labRead(ID3D11DeviceContext *c, ID3D11Buffer *b, UINT from, UINT bytes, std::vector<uint8_t> &out) {
    out.clear();
    if (!b) return false;
    D3D11_BUFFER_DESC d;
    b->GetDesc(&d);
    if (from >= d.ByteWidth) return false;
    bytes = min(bytes, d.ByteWidth - from);
    D3D11_BUFFER_DESC sd = {};
    sd.ByteWidth = d.ByteWidth, sd.Usage = D3D11_USAGE_STAGING, sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Buffer *st = nullptr;
    if (FAILED(ORIG(PFN_CreateBuffer, g_dev, VT_Dev_CreateBuffer)(g_dev, &sd, nullptr, &st)) || !st) return false;
    c->CopyResource(st, b);
    D3D11_MAPPED_SUBRESOURCE mp;
    const bool ok = SUCCEEDED(c->Map(st, 0, D3D11_MAP_READ, 0, &mp));
    if (ok) {
        out.assign((const uint8_t *)mp.pData + from, (const uint8_t *)mp.pData + from + bytes);
        c->Unmap(st, 0);
    }
    st->Release();
    return ok;
}
static std::string labFloats(const uint8_t *p, UINT bytes) {
    std::string s;
    char t[32];
    for (UINT i = 0; i + 4 <= bytes; i += 4) {
        float f;
        uint32_t u;
        memcpy(&f, p + i, 4), memcpy(&u, p + i, 4);
        if (u == 0)
            snprintf(t, sizeof t, " 0");
        else if (fabsf(f) > 1e-4f && fabsf(f) < 1e6f)
            snprintf(t, sizeof t, " %.3f", f);
        else
            snprintf(t, sizeof t, " x%08x", u);
        s += t;
    }
    return s;
}
void labCensus(ID3D11DeviceContext *c, const char *kind, ID3D11Buffer *args, UINT a, UINT b) {
    if (!labMenu() || g_in3D || (void *)c != (void *)g_imm || !g_dev) return;
    CtxState *s = ctxOf(c);
    static unsigned frame = ~0u, n;
    if (frame != g_frame) frame = g_frame, n = 0;
    std::vector<uint8_t> d;
    UINT arg[4] = {a, 1, b, 0};
    if (args && labRead(c, args, a, 16, d) && d.size() == 16) memcpy(arg, d.data(), 16);
    ID3D11ShaderResourceView *sv = nullptr;
    c->PSGetShaderResources(0, 1, &sv);
    D3D11_TEXTURE2D_DESC td = {};
    void *texPtr = nullptr;
    if (sv) {
        ID3D11Resource *r = nullptr;
        sv->GetResource(&r);
        ID3D11Texture2D *t = nullptr;
        if (r && SUCCEEDED(r->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&t)) && t) {
            t->GetDesc(&td);
            t->Release();
        }
        texPtr = r;
        if (r) r->Release();
        sv->Release();
    }
    ID3D11BlendState *bs = nullptr;
    FLOAT bf[4];
    UINT bm = 0;
    c->OMGetBlendState(&bs, bf, &bm);
    D3D11_BLEND_DESC bd = {};
    if (bs) {
        bs->GetDesc(&bd);
        bs->Release();
    }
    D3D11_VIEWPORT vp[1] = {};
    UINT vn = 1;
    c->RSGetViewports(&vn, vp);
    capLine(s, "lab %u: %s%s, %u vertices x %u (from %u, %u); texture %p %u x %u format %d; blend %d (%d %d, alpha %d %d) "
               "mask %x; viewport %.0f,%.0f %.0f x %.0f",
            n, g_inHud ? "after 3D " : "", kind, arg[0], arg[1], arg[2], arg[3], texPtr, td.Width, td.Height, (int)td.Format,
            (int)bd.RenderTarget[0].BlendEnable, (int)bd.RenderTarget[0].SrcBlend, (int)bd.RenderTarget[0].DestBlend,
            (int)bd.RenderTarget[0].SrcBlendAlpha, (int)bd.RenderTarget[0].DestBlendAlpha,
            (unsigned)bd.RenderTarget[0].RenderTargetWriteMask, vp[0].TopLeftX, vp[0].TopLeftY, vp[0].Width, vp[0].Height);
    for (UINT slot = 0; slot < LAB_SLOTS; ++slot) { // the pixel shader's textures
        ID3D11ShaderResourceView *v = nullptr;
        c->PSGetShaderResources(slot, 1, &v);
        if (!v) continue;
        ID3D11Resource *r = nullptr;
        v->GetResource(&r);
        ID3D11Texture2D *t = nullptr;
        D3D11_TEXTURE2D_DESC d2 = {};
        if (r && SUCCEEDED(r->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&t)) && t) {
            t->GetDesc(&d2);
            t->Release();
        }
        capLine(s, "lab %u:   PS t%u: %p %u x %u (%u in the array, %u mips) format %d", n, slot, (void *)r, d2.Width,
                d2.Height, d2.ArraySize, d2.MipLevels, (int)d2.Format);
        if (r) r->Release();
        v->Release();
    }
    if (args) { // the instances: in a vertex buffer ...
        for (UINT slot = 0; slot < 4; ++slot) {
            ID3D11Buffer *vb = nullptr;
            UINT stride = 0, off = 0;
            c->IAGetVertexBuffers(slot, 1, &vb, &stride, &off);
            if (!vb) continue;
            D3D11_BUFFER_DESC bdsc;
            vb->GetDesc(&bdsc);
            capLine(s, "lab %u:   vertex buffer %u: %u bytes, %u each, from %u", n, slot, bdsc.ByteWidth, stride, off);
            const UINT show = min(arg[1], 4u);
            if (stride && labRead(c, vb, off + arg[3] * stride, show * stride, d))
                for (UINT i = 0; i * stride + stride <= d.size(); ++i)
                    capLine(s, "lab %u:     %u:%s", n, i, labFloats(d.data() + i * stride, min(stride, 128u)).c_str());
            vb->Release();
        }
        // ... or a buffer the vertex shader reads
        for (UINT slot = 0; slot < LAB_SLOTS; ++slot) {
            ID3D11ShaderResourceView *v = nullptr;
            c->VSGetShaderResources(slot, 1, &v);
            if (!v) continue;
            ID3D11Resource *r = nullptr;
            v->GetResource(&r);
            ID3D11Buffer *buf = nullptr;
            if (r && SUCCEEDED(r->QueryInterface(__uuidof(ID3D11Buffer), (void **)&buf)) && buf) {
                D3D11_BUFFER_DESC bdsc;
                buf->GetDesc(&bdsc);
                const UINT stride = bdsc.StructureByteStride ? bdsc.StructureByteStride : 64;
                capLine(s, "lab %u:   instances in slot %u: %u bytes, %u each", n, slot, bdsc.ByteWidth, stride);
                const UINT show = min(arg[1], 6u);
                if (labRead(c, buf, arg[3] * stride, show * stride, d))
                    for (UINT i = 0; i * stride + stride <= d.size(); ++i)
                        capLine(s, "lab %u:     %u:%s", n, i, labFloats(d.data() + i * stride, min(stride, 128u)).c_str());
                buf->Release();
            }
            if (r) r->Release();
            v->Release();
        }
    } else { // the vertices
        ID3D11Buffer *vb = nullptr;
        UINT stride = 0, off = 0;
        c->IAGetVertexBuffers(0, 1, &vb, &stride, &off);
        if (vb && stride) {
            const UINT show = min(a, 6u);
            if (labRead(c, vb, off + b * stride, show * stride, d))
                for (UINT i = 0; i * stride + stride <= d.size(); ++i)
                    capLine(s, "lab %u:     vertex %u (%u bytes):%s", n, i, stride,
                            labFloats(d.data() + i * stride, min(stride, 96u)).c_str());
        }
        if (vb) vb->Release();
    }
    ++n;
}

// ---------------------------------------------------------------------------------------------
// the mech's image laid over an eye's copy of the frame
static const char g_labHlsl[] = R"HLSL(
Texture2D col : register(t0);
Texture2D<float> depth : register(t1);
cbuffer C : register(b0) {
    float farZ;
    float2 ratio; // the image's pixels for one of the picture's
    float pad;
};
struct V {
    float4 p : SV_Position;
    float2 uv : TEXCOORD0;
};
V vs(uint id : SV_VertexID) {
    V o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
// Where the depth is as it was cleared, nothing of the mech is: four of the image's pixels for one of the
// picture's, and how many of them the mech has is how much of it shows (premultiplied).
float4 ps(V i) : SV_Target {
    uint w, h;
    col.GetDimensions(w, h);
    float2 px = i.uv * float2(w, h);
    float4 sum = 0;
    for (int n = 0; n < 4; ++n) {
        float2 o = float2(n & 1 ? 0.25 : -0.25, n & 2 ? 0.25 : -0.25) * ratio;
        int3 at = int3(clamp(px + o, float2(0, 0), float2(w - 1, h - 1)), 0);
        float on = depth.Load(at) != farZ ? 1.0 : 0.0;
        sum += float4(col.Load(at).rgb * on, on);
    }
    return sum * 0.25;
}

// The backdrop as a relief: a mesh over the picture, each corner to the side as its depth says - white (1) in
// the screen's plane, black reliefFar metres behind it.
Texture2D<float> relief : register(t1);
SamplerState lin : register(s0);
cbuffer R : register(b1) {
    float2 grid;
    float2 eye; // where the eye is, from the screen's middle: to the side and up, in halves of the screen
    float dist; // how far the eye is from the screen
    float reliefFar;
    float2 plane; // x above 0: all of it in one plane, y metres behind the screen; x below 0: level in the box, y deep
    float4 box;   // (left, top, right, bottom of the picture: an opened list - see labList)
};
V vs_relief(uint id : SV_VertexID) {
    static const float2 corner[6] = {float2(0, 0), float2(1, 0), float2(0, 1), float2(0, 1), float2(1, 0), float2(1, 1)};
    uint q = id / 6;
    uint gx = (uint)grid.x;
    V o;
    o.uv = (float2(q % gx, q / gx) + corner[id % 6]) / grid;
    float d = relief.SampleLevel(lin, o.uv, 0);
    if (plane.x < -0.5 && all(o.uv >= box.xy) && all(o.uv <= box.zw)) d = plane.y;
    float behind = plane.x > 0.5 ? plane.y : (1.0 - d) * reliefFar;
    // (what is behind the screen goes with the eye: the left eye sees it further left; a whole screen is 2 wide)
    float2 at = float2(o.uv.x * 2.0 - 1.0, 1.0 - o.uv.y * 2.0) + eye * behind / (dist + behind);
    o.p = float4(at, 1.0 - 0.9 * d, 1);
    return o;
}
// (a stage's picture: its colours times how much it covers, and that beside them)
float4 ps_relief(V i) : SV_Target { return col.Sample(lin, i.uv); }

)HLSL"
    // (a string may be 16380 bytes long at most: the shaders are in parts)
    R"HLSL(
// A menu that comes as one finished picture (mw4hook's interface, labApi): its writing is in the picture, on
// whatever is behind it. Where the screen's key map says so, the writing is taken out of the picture - it is
// drawn once more before the relief, in a plane of its own (ps_front) -, and the relief (ps_back) shows there what
// is behind the writing instead. The key map:
//  grey   the writing is known: a picture of it (layer: its colours times how much it covers, and that beside
//         them) lies over a film. What is behind it is the picture less the writing, as much as the writing lets
//         through; where it lets nothing through, what is behind it nearby.
//  white  scales before a room: their texts and marks are known (layer, as above); their bars and values change,
//         and are what has a strong colour there.
//  light grey  texts before a room, which change: what differs from the darkest and greyest nearby and is white
//         or the values' green.
//  white or light grey, and the layer covers all there: the room is known, not the writing - the layer is the
//         room's picture, and writing is what differs from it (knownOf). The two above are for a room that is not.
//  dark grey  a known room with no writing before it. Something may stand in the room, a mech that turns: what
//         differs from the room's picture and is no writing is taken out of the relief as writing is, and drawn in
//         a plane of its own before the room (ps_stands), behind the writing.
// The pointer is in the picture too, and would lie on whatever it points at: it is known by its own picture and by
// where the mouse is (labPointer), taken out as writing is, and drawn last, in the screen's plane (ps_pointer).
Texture2D<float> keymap : register(t2);
Texture2D layer : register(t3);
Texture2D pointer : register(t4);
cbuffer P : register(b2) {
    float4 ptr; // the pointer's place in the picture: left, top, right, bottom (none: right not beyond left)
    // x not 0: what stands in a known room - a mech - is shown in a plane of its own (ps_stands); y: its size
    // against the picture's, about the place it stands on, zw (of the picture's width and height)
    float4 stands;
    float4 light; // x not 0: away tells where what is behind the known writing is
};
Texture2D<float2> away : register(t5); // (ps_away's, the key map's size)
// (the key map's kinds are told apart by their values: taken between two of its places, the rim of a white part
// would read as grey)
float keyAt(float2 uv) {
    float w, h;
    keymap.GetDimensions(w, h);
    return keymap.Load(int3(uv * float2(w, h), 0));
}
float pointerAt(float2 uv) {
    if (ptr.z <= ptr.x) return 0.0;
    float2 q = (uv - ptr.xy) / (ptr.zw - ptr.xy);
    if (q.x < 0.0 || q.y < 0.0 || q.x > 1.0 || q.y > 1.0) return 0.0;
    return pointer.SampleLevel(lin, q, 0).a;
}
float inkOf(float3 c) { // white, or the values' green
    return max(saturate((min(c.r, min(c.g, c.b)) - 0.62) * 5.0), saturate((c.g - max(c.r, c.b) - 0.25) * 4.0));
}
float2 stepOf() {
    float w, h;
    col.GetDimensions(w, h);
    return float2(h / w, 1.0) / 975.0; // (a pixel of a picture 975 high)
}
// The pointer or its rim is at a place. (What is behind the writing is looked for beside it; a place the pointer
// is on has the pointer's white, and that less the writing's green stood in the relief as a magenta stain.)
bool pointerNear(float2 uv, float2 px) {
    float p = pointerAt(uv);
    p = max(p, pointerAt(uv + float2(px.x, 0) * 3.0));
    p = max(p, pointerAt(uv - float2(px.x, 0) * 3.0));
    p = max(p, pointerAt(uv + float2(0, px.y) * 3.0));
    p = max(p, pointerAt(uv - float2(0, px.y) * 3.0));
    return p > 0.02;
}
float3 lessLayer(float2 uv, float4 l) {
    return saturate((col.SampleLevel(lin, uv, 0).rgb - l.rgb) / max(1.0 - l.a, 0.1));
}
// how much the writing covers at a place or right beside it
float coverNear(float2 uv, float2 px) {
    float a = layer.SampleLevel(lin, uv, 0).a;
    a = max(a, layer.SampleLevel(lin, uv + float2(px.x, 0) * 1.5, 0).a);
    a = max(a, layer.SampleLevel(lin, uv - float2(px.x, 0) * 1.5, 0).a);
    a = max(a, layer.SampleLevel(lin, uv + float2(0, px.y) * 1.5, 0).a);
    a = max(a, layer.SampleLevel(lin, uv - float2(0, px.y) * 1.5, 0).a);
    return a;
}
// What is behind the writing. Its glow covers nothing and is taken off the picture as it is. Its letters are not:
// the picture of the writing is not the frame's to the pixel, and a letter's rim taken off left faint white lines
// of it in the relief. Where a letter is, or right beside one, it is what is behind the writing nearby, away
// from all letters.
float3 backOfLayer(float2 uv, float4 l) {
    float2 px = stepOf();
    float3 back = lessLayer(uv, l);
    // (beside the pointer the place looked up may have the pointer on it)
    bool known = light.x > 0.5 && (ptr.z <= ptr.x || any(uv < ptr.xy - 14.0 * px) || any(uv > ptr.zw + 14.0 * px));
    float least = 0.0;
    [branch] if (known) {
        float w, h;
        away.GetDimensions(w, h);
        float2 at = uv + away.Load(int3(uv * float2(w, h), 0)) * px;
        back = lessLayer(at, layer.SampleLevel(lin, at, 0));
    } else {
        least = coverNear(uv, px);
    }
    if (least < 0.06) return back;
    for (int n = 0; n < 16; ++n) { // (two rings: a letter's stroke is some 5 pixels wide)
        float a = n * 0.3927;
        float2 at = uv + float2(cos(a), sin(a)) * ((n & 1) ? 4.5 : 9.0) * px;
        if (pointerNear(at, px)) continue;
        float t = coverNear(at, px);
        if (t < least) least = t, back = lessLayer(at, layer.SampleLevel(lin, at, 0));
    }
    return back;
}
// ... once for a screen: how far away, in steps, the place is that backOfLayer takes (0: the place itself)
float2 ps_away(V i) : SV_Target {
    float2 px = stepOf();
    float2 to = 0;
    float least = coverNear(i.uv, px);
    if (least < 0.06) return to;
    for (int n = 0; n < 16; ++n) {
        float a = n * 0.3927;
        float2 o = float2(cos(a), sin(a)) * ((n & 1) ? 4.5 : 9.0);
        float t = coverNear(i.uv + o * px, px);
        if (t < least) least = t, to = o;
    }
    return to;
}
float3 backOfRoom(float2 uv, float3 c) {
    float2 px = stepOf();
    float3 back = c;
    float least = dot(c, 0.333) + 2.0 * (max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b)));
    for (int n = 0; n < 16; ++n) {
        float a = n * 0.3927;
        float2 at = uv + float2(cos(a), sin(a)) * ((n & 1) ? 4.0 : 8.0) * px;
        if (pointerNear(at, px)) continue;
        float3 t = col.SampleLevel(lin, at, 0).rgb;
        float v = dot(t, 0.333) + 2.0 * (max(t.r, max(t.g, t.b)) - min(t.r, min(t.g, t.b)));
        if (v < least) least = v, back = t;
    }
    return back;
}
float writingOf(float3 c, float3 back) {
    float3 d = abs(c - back);
    return saturate((max(d.r, max(d.g, d.b)) - 0.10) * 6.0);
}
// (a letter's soft rim counts with the letter beside it)
float textOf(float2 uv, float3 c, float3 back) {
    float2 px = stepOf() * 1.5;
    float ink = inkOf(c);
    ink = max(ink, inkOf(col.SampleLevel(lin, uv + float2(px.x, 0), 0).rgb));
    ink = max(ink, inkOf(col.SampleLevel(lin, uv - float2(px.x, 0), 0).rgb));
    ink = max(ink, inkOf(col.SampleLevel(lin, uv + float2(0, px.y), 0).rgb));
    ink = max(ink, inkOf(col.SampleLevel(lin, uv - float2(0, px.y), 0).rgb));
    return writingOf(c, back) * ink;
}
float strongOf(float3 c) { return saturate((max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b)) - 0.22) * 6.0); }
// scales: what is behind them (rgb) and how much they cover (a) - the known texts and marks, the coloured bars
float4 backOfScales(float2 uv, float3 c) {
    float4 l = layer.SampleLevel(lin, uv, 0);
    float3 back = backOfLayer(uv, l);
    float k = strongOf(c);
    if (k > 0.0) {
        float2 px = stepOf();
        float least = k;
        float3 beside = back;
        for (int n = 0; n < 16; ++n) { // (a bar is some 10 pixels high)
            float a = n * 0.3927;
            float2 at = uv + float2(cos(a), sin(a)) * ((n & 1) ? 5.0 : 10.0) * px;
            if (pointerNear(at, px)) continue;
            float t = strongOf(col.SampleLevel(lin, at, 0).rgb);
            if (t < least) least = t, beside = lessLayer(at, layer.SampleLevel(lin, at, 0));
        }
        back = lerp(back, beside, saturate(k * 3.0));
    }
    return float4(back, 1.0 - (1.0 - l.a) * (1.0 - k));
}
)HLSL"
    // (a string may be 16380 bytes long at most: the shaders are in parts)
    R"HLSL(
// Writing before a room that is known (the layer is the room's picture there, and covers all): what differs from
// the room and is light or of a strong colour - at the place or right beside it, for a letter's soft rim. (The room's
// picture is not the frame's to the pixel: the least difference to it at the place and beside it counts.)
// x: how much is writing; y: how much of the room's picture the relief takes - it is as good as the frame's, so
// at the least sign of writing, or a mark one pixel wide stayed in the relief as a faint line.
float lightOf(float3 c) {
    return max(max(saturate((min(c.r, min(c.g, c.b)) - 0.45) * 5.0), inkOf(c)), strongOf(c));
}
// (a scale's marks are one pixel wide and dim before a dark part of the room: there, all that is lighter than the
// room is of writing's kind too; a text is white or the values' green)
float kindOf(float3 c, float3 room, bool scales) {
    if (!scales) return inkOf(c);
    return max(lightOf(c), saturate((min(c.r - room.r, min(c.g - room.g, c.b - room.b)) - 0.04) * 20.0));
}
bool likeAt(float2 uv, bool scales) {
    float3 c = col.SampleLevel(lin, uv, 0).rgb;
    float3 room = layer.SampleLevel(lin, uv, 0).rgb;
    float3 d = abs(c - room);
    return max(d.r, max(d.g, d.b)) > 0.05 && kindOf(c, room, scales) > 0.25;
}
// A mech may stand in the room, and turn: it differs from the room's picture as writing does, and has light parts.
// Writing is thin - a letter's stroke, a scale's bar: to two opposite sides of it, not far, there is none.
// (A light part of the mech with a fine pattern has thin places too: but all around such a place, a little
// further, is more of it - around writing are the gaps between its lines.)
bool thinAt(float2 uv, bool scales) {
    float2 px = stepOf();
    int crowd = 0;
    for (int r = 0; r < 8; ++r)
        if (likeAt(uv + float2(cos(r * 0.7854), sin(r * 0.7854)) * 12.0 * px, scales)) ++crowd;
    if (crowd >= 6) return false;
    for (int n = 0; n < 8; ++n) {
        float a = (n >> 1) * 0.7854;
        float2 o = float2(cos(a), sin(a)) * ((n & 1) ? 7.5 : 3.5) * px;
        if (!likeAt(uv + o, scales) && !likeAt(uv - o, scales)) return true;
    }
    return false;
}
float2 knownOf(float2 uv, float3 c, bool scales) {
    float2 px = stepOf();
    float3 room = layer.SampleLevel(lin, uv, 0).rgb;
    float3 d = abs(c - room);
    float off = max(d.r, max(d.g, d.b));
    float kind = kindOf(c, room, scales);
    for (int n = 0; n < 4; ++n) {
        float2 o = float2(n == 0 ? px.x : n == 1 ? -px.x : 0.0, n == 2 ? px.y : n == 3 ? -px.y : 0.0);
        d = abs(c - layer.SampleLevel(lin, uv + o * 0.8, 0).rgb);
        off = min(off, max(d.r, max(d.g, d.b)));
        kind = max(kind, kindOf(col.SampleLevel(lin, uv + o * 1.5, 0).rgb, room, scales));
    }
    kind = saturate(kind * 2.0);
    float2 k = float2(saturate((off - 0.05) * 10.0), saturate((off - 0.02) * 30.0)) * kind;
    if (k.y <= 0.0) return k;
    bool thin = thinAt(uv, scales);
    for (int m = 0; m < 4 && !thin; ++m) // (a place where strokes meet is thin by the stroke beside it)
        thin = thinAt(uv + float2(m == 0 ? px.x : m == 1 ? -px.x : 0.0, m == 2 ? px.y : m == 3 ? -px.y : 0.0) * 2.0, scales);
    return thin ? k : float2(0, 0);
}
)HLSL"
    // (a string may be 16380 bytes long at most: the shaders are in parts)
    R"HLSL(
// What stands in a known room, a mech: all that differs from the room's picture. (That picture is not the frame's
// to the pixel - the least difference at the place and beside it counts. And a part of the mech may look as the
// room behind it does: a place with much that differs to two opposite sides of it is the mech's too.)
float standsAt(float2 uv) {
    if (stands.x < 0.5) return 0.0;
    float2 px = stepOf();
    float3 c = col.SampleLevel(lin, uv, 0).rgb;
    float4 room = layer.SampleLevel(lin, uv, 0);
    if (room.a < 0.98) return 0.0;
    float3 d = abs(c - room.rgb);
    float off = max(d.r, max(d.g, d.b));
    int n;
    for (n = 0; n < 4; ++n) {
        float2 o = float2(n == 0 ? px.x : n == 1 ? -px.x : 0.0, n == 2 ? px.y : n == 3 ? -px.y : 0.0);
        d = abs(c - layer.SampleLevel(lin, uv + o * 0.8, 0).rgb);
        off = min(off, max(d.r, max(d.g, d.b)));
    }
    // (steep: the mech is shown smaller, away from where the picture has it - what stayed there of a part that
    // differs little from the room would show as its ghost)
    float a = saturate((off - 0.04) * 30.0);
    // A part of the mech may look as the room behind it does, and would be a hole in it: a place that has much
    // that differs to all sides of it, not far, is the mech's too. (Not where writing may stand: a letter would
    // make the places around it the mech's. And not the mech's rim: what is beside the mech is the room's - shown
    // smaller with the mech it would stand elsewhere, as a seam of the room's colours.)
    if (a < 1.0 && keyAt(uv) < 0.4) {
        float least = 1.0;
        for (n = 0; n < 8; ++n) {
            float2 dir = float2(cos(n * 0.7854), sin(n * 0.7854)) * px;
            float side = 0.0;
            for (int k = 0; k < 3; ++k) {
                float2 at = uv + dir * (k == 0 ? 3.0 : k == 1 ? 8.0 : 16.0);
                float4 r = layer.SampleLevel(lin, at, 0);
                d = abs(col.SampleLevel(lin, at, 0).rgb - r.rgb);
                if (r.a > 0.98) side = max(side, saturate((max(d.r, max(d.g, d.b)) - 0.12) * 8.0));
            }
            least = min(least, side);
        }
        a = max(a, least);
    }
    return a;
}
// what the relief shows at a place: the picture, less the writing where the key map has some
float3 backAt(float2 uv, float3 c) {
    float m = keyAt(uv);
    if (m < 0.02) return c;
    if (m < 0.4 || m > 0.6) {
        float4 room = layer.SampleLevel(lin, uv, 0);
        if (room.a > 0.98) {
            // (with a plane for what stands in the room, the relief is the room's picture: all that differs from
            // it is writing or the mech, and of a mech shown smaller its rim stood on here as its outline)
            if (stands.x > 0.5) return room.rgb;
            return lerp(c, room.rgb, m > 0.6 ? knownOf(uv, c, m > 0.9).y : 0.0);
        }
        if (m < 0.4) return c;
    }
    if (m > 0.9) return backOfScales(uv, c).rgb;
    if (m > 0.6) {
        float3 back = backOfRoom(uv, c);
        return lerp(c, back, saturate(textOf(uv, c, back) * 3.0));
    }
    float4 l = layer.SampleLevel(lin, uv, 0);
    if (l.a + l.r + l.g + l.b < 0.01) return c;
    return backOfLayer(uv, l);
}
float4 ps_back(V i) : SV_Target {
    float4 c = col.Sample(lin, i.uv);
    float2 px = stepOf();
    // (The pointer has a dark rim its picture hardly tells of: left in the relief, it stood there as the pointer's
    // outline. So the pointer's place is taken some pixels wider than its picture says.)
    float p = pointerAt(i.uv);
    for (int r = 0; r < 8; ++r) p = max(p, pointerAt(i.uv + float2(cos(r * 0.7854), sin(r * 0.7854)) * 2.5 * px));
    float3 here = backAt(i.uv, c.rgb);
    if (p > 0.02) {
        // Under the pointer: the relief from all around it, grown together - to each side the first place past
        // the pointer and its rim, the nearer ones counting more. (One place beside it, taken whole, stood there
        // as a pane in the pointer's shape with the picture a little off in it. And the picture as it is, with the
        // writing's glow in it, stood there as a green pointer behind the white one.)
        float3 sum = 0;
        float weight = 0;
        [loop] for (int n = 0; n < 12; ++n) {
            float a = n * 0.5236;
            float2 dir = float2(cos(a), sin(a)) * px;
            float far = 3.0;
            for (int k = 0; k < 10; ++k) {
                float2 at = i.uv + dir * far;
                if (max(pointerAt(at), pointerAt(at - dir * 3.0)) < 0.02) break;
                far += 2.5;
            }
            float w = 1.0 / (far * far);
            float2 at = i.uv + dir * (far + 2.0);
            sum += backAt(at, col.SampleLevel(lin, at, 0).rgb) * w, weight += w;
        }
        return float4(lerp(here, sum / weight, saturate(p * 4.0)), c.a);
    }
    return float4(here, c.a);
}
float4 ps_front(V i) : SV_Target {
    float4 c = col.Sample(lin, i.uv);
    float m = keyAt(i.uv);
    if (m < 0.4) return float4(0, 0, 0, 0);
    float rest = 1.0 - saturate(pointerAt(i.uv) * 3.0); // (the pointer is not writing)
    if (m > 0.6) {
        float4 room = layer.SampleLevel(lin, i.uv, 0);
        if (room.a > 0.98) {
            float k = knownOf(i.uv, c.rgb, m > 0.9).x;
            return float4(saturate(c.rgb - (1.0 - k) * room.rgb), k) * rest;
        }
    }
    if (m > 0.9) {
        float4 b = backOfScales(i.uv, c.rgb);
        return float4(saturate(c.rgb - (1.0 - b.a) * b.rgb), b.a) * rest;
    }
    if (m > 0.6) {
        float3 back = backOfRoom(i.uv, c.rgb);
        float k = textOf(i.uv, c.rgb, back);
        return float4(saturate(c.rgb - (1.0 - k) * back), k) * rest;
    }
    float4 l = layer.SampleLevel(lin, i.uv, 0);
    // (not darker than the frame's picture there, as much as the writing covers: an entry the pointer is on glows
    // more than the writing's picture has it, and a letter's rim came out black against that)
    return float4(max(saturate(c.rgb - (1.0 - l.a) * backOfLayer(i.uv, l)), c.rgb * l.a), l.a) * rest;
}
// what stands in the room, in its own plane: not where writing is, nor the pointer - under the pointer it is what
// stands around it, as the relief is
float4 standsOf(float2 uv) {
    float m = keyAt(uv);
    float4 room = layer.SampleLevel(lin, uv, 0);
    if (m < 0.02 || (m > 0.4 && m < 0.6) || room.a < 0.98) return float4(0, 0, 0, 0);
    float3 c = col.SampleLevel(lin, uv, 0).rgb;
    float a = standsAt(uv);
    if (a <= 0.0) return float4(0, 0, 0, 0);
    if (m > 0.6) { // (not writing, nor its soft rim, nor what is right beside writing: the last of that rim)
        if (knownOf(uv, c, m > 0.9).y > 0.05) return float4(0, 0, 0, 0);
        float2 px = stepOf() * 2.5;
        for (int n = 0; n < 4; ++n) {
            float2 at = uv + float2(n == 0 ? px.x : n == 1 ? -px.x : 0.0, n == 2 ? px.y : n == 3 ? -px.y : 0.0);
            if (knownOf(at, col.SampleLevel(lin, at, 0).rgb, m > 0.9).y > 0.05) return float4(0, 0, 0, 0);
        }
    }
    return float4(saturate(c - (1.0 - a) * room.rgb), a);
}
float4 ps_stands(V i) : SV_Target {
    if (stands.x < 0.5) return float4(0, 0, 0, 0);
    float2 px = stepOf();
    // (the game draws the mech larger than the room's people and barrels say: shown smaller, a place of the plane
    // has what the picture has further from where the mech stands)
    float2 uv = stands.zw + (i.uv - stands.zw) / max(stands.y, 0.05);
    if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) return float4(0, 0, 0, 0);
    float p = pointerAt(uv);
    for (int r = 0; r < 8; ++r) p = max(p, pointerAt(uv + float2(cos(r * 0.7854), sin(r * 0.7854)) * 2.5 * px));
    float4 here = standsOf(uv);
    if (p <= 0.02) return here;
    float4 sum = 0;
    float weight = 0;
    [loop] for (int n = 0; n < 12; ++n) {
        float a = n * 0.5236;
        float2 dir = float2(cos(a), sin(a)) * px;
        float far = 3.0;
        for (int k = 0; k < 10; ++k) {
            float2 at = uv + dir * far;
            if (max(pointerAt(at), pointerAt(at - dir * 3.0)) < 0.02) break;
            far += 2.5;
        }
        float w = 1.0 / (far * far);
        sum += standsOf(uv + dir * (far + 2.0)) * w, weight += w;
    }
    return lerp(here, sum / weight, saturate(p * 4.0));
}
float4 ps_pointer(V i) : SV_Target {
    float p = pointerAt(i.uv);
    return float4(col.Sample(lin, i.uv).rgb * p, p);
}
)HLSL";

static bool labCreate() {
    if (!g_compile || !g_dev) return false;
    ID3DBlob *code[9] = {}, *err[9] = {};
    HRESULT hr[9];
    hr[0] = g_compile(g_labHlsl, sizeof(g_labHlsl) - 1, "lab", nullptr, nullptr, "vs", "vs_5_0", 1 << 15, 0, &code[0],
                      &err[0]);
    hr[1] = g_compile(g_labHlsl, sizeof(g_labHlsl) - 1, "lab", nullptr, nullptr, "ps", "ps_5_0", 1 << 15, 0, &code[1],
                      &err[1]);
    hr[2] = g_compile(g_labHlsl, sizeof(g_labHlsl) - 1, "lab", nullptr, nullptr, "vs_relief", "vs_5_0", 1 << 15, 0,
                      &code[2], &err[2]);
    hr[3] = g_compile(g_labHlsl, sizeof(g_labHlsl) - 1, "lab", nullptr, nullptr, "ps_relief", "ps_5_0", 1 << 15, 0,
                      &code[3], &err[3]);
    hr[4] = g_compile(g_labHlsl, sizeof(g_labHlsl) - 1, "lab", nullptr, nullptr, "ps_back", "ps_5_0", 1 << 15, 0,
                      &code[4], &err[4]);
    hr[5] = g_compile(g_labHlsl, sizeof(g_labHlsl) - 1, "lab", nullptr, nullptr, "ps_front", "ps_5_0", 1 << 15, 0,
                      &code[5], &err[5]);
    hr[6] = g_compile(g_labHlsl, sizeof(g_labHlsl) - 1, "lab", nullptr, nullptr, "ps_pointer", "ps_5_0", 1 << 15, 0,
                      &code[6], &err[6]);
    hr[7] = g_compile(g_labHlsl, sizeof(g_labHlsl) - 1, "lab", nullptr, nullptr, "ps_stands", "ps_5_0", 1 << 15, 0,
                      &code[7], &err[7]);
    hr[8] = g_compile(g_labHlsl, sizeof(g_labHlsl) - 1, "lab", nullptr, nullptr, "ps_away", "ps_5_0", 1 << 15, 0,
                      &code[8], &err[8]);
    bool ok = true;
    for (int i = 0; i < 9; ++i) {
        if (FAILED(hr[i]) || !code[i]) {
            logf("lab: shader %d failed to compile (0x%08lx): %s", i, hr[i],
                 err[i] ? (const char *)err[i]->GetBufferPointer() : "");
            ok = false;
        }
        if (err[i]) err[i]->Release();
    }
    if (ok)
        ok = SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreateVertexShader)(
                 g_dev, code[0]->GetBufferPointer(), code[0]->GetBufferSize(), nullptr, (void **)&g_labVS)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, (void **)&g_labPS)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreateVertexShader)(
                 g_dev, code[2]->GetBufferPointer(), code[2]->GetBufferSize(), nullptr, (void **)&g_labVSRelief)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[3]->GetBufferPointer(), code[3]->GetBufferSize(), nullptr, (void **)&g_labPSRelief)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[4]->GetBufferPointer(), code[4]->GetBufferSize(), nullptr, (void **)&g_labPSBack)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[5]->GetBufferPointer(), code[5]->GetBufferSize(), nullptr, (void **)&g_labPSFront)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[6]->GetBufferPointer(), code[6]->GetBufferSize(), nullptr, (void **)&g_labPSPointer)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[7]->GetBufferPointer(), code[7]->GetBufferSize(), nullptr, (void **)&g_labPSStands)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[8]->GetBufferPointer(), code[8]->GetBufferSize(), nullptr, (void **)&g_labPSAway));
    for (ID3DBlob *b : code)
        if (b) b->Release();
    if (!ok) return false;
    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE, bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO, bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask =
        D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
    D3D11_DEPTH_STENCIL_DESC dd = {};
    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID, rd.CullMode = D3D11_CULL_NONE, rd.DepthClipEnable = TRUE;
    D3D11_BUFFER_DESC cd = {};
    cd.ByteWidth = 16, cd.Usage = D3D11_USAGE_DYNAMIC, cd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    D3D11_DEPTH_STENCIL_DESC don = {};
    don.DepthEnable = TRUE, don.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, don.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    D3D11_SAMPLER_DESC sm = {};
    sm.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sm.AddressU = sm.AddressV = sm.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sm.MaxLOD = D3D11_FLOAT32_MAX;
    D3D11_BUFFER_DESC vd = {};
    vd.ByteWidth = 48, vd.Usage = D3D11_USAGE_DYNAMIC, vd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    vd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    return SUCCEEDED(g_dev->CreateDepthStencilState(&don, &g_labDepthOn)) &&
           SUCCEEDED(g_dev->CreateSamplerState(&sm, &g_labLin)) &&
           SUCCEEDED(ORIG(PFN_CreateBuffer, g_dev, VT_Dev_CreateBuffer)(g_dev, &vd, nullptr, &g_labVsBuf)) &&
           SUCCEEDED(g_dev->CreateBlendState(&bd, &g_labBlend)) &&
           SUCCEEDED(g_dev->CreateDepthStencilState(&dd, &g_labNoDepth)) &&
           SUCCEEDED(g_dev->CreateRasterizerState(&rd, &g_labRaster)) &&
           SUCCEEDED(ORIG(PFN_CreateBuffer, g_dev, VT_Dev_CreateBuffer)(g_dev, &cd, nullptr, &g_labPsBuf)) &&
           SUCCEEDED(ORIG(PFN_CreateBuffer, g_dev, VT_Dev_CreateBuffer)(g_dev, &vd, nullptr, &g_labPtrBuf));
}

// an eye's finished picture, as large as the frame, to be written into as plain values whatever the frame's
// format says of them
static bool labOut(const D3D11_TEXTURE2D_DESC &bd) {
    if (g_lab[0].out && g_labOutW == bd.Width && g_labOutH == bd.Height && g_labOutFmt == bd.Format) return true;
    for (LabEye &e : g_lab) {
        if (e.outRtv) e.outRtv->Release();
        if (e.out) e.out->Release();
        e.outRtv = nullptr, e.out = nullptr;
    }
    DXGI_FORMAT less = bd.Format, view = bd.Format;
    if (bd.Format == DXGI_FORMAT_B8G8R8A8_UNORM || bd.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB ||
        bd.Format == DXGI_FORMAT_B8G8R8A8_TYPELESS)
        less = DXGI_FORMAT_B8G8R8A8_TYPELESS, view = DXGI_FORMAT_B8G8R8A8_UNORM;
    else if (bd.Format == DXGI_FORMAT_R8G8B8A8_UNORM || bd.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ||
             bd.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS)
        less = DXGI_FORMAT_R8G8B8A8_TYPELESS, view = DXGI_FORMAT_R8G8B8A8_UNORM;
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = bd.Width, td.Height = bd.Height, td.MipLevels = 1, td.ArraySize = 1, td.Format = less;
    td.SampleDesc.Count = 1, td.BindFlags = D3D11_BIND_RENDER_TARGET;
    D3D11_RENDER_TARGET_VIEW_DESC rv = {};
    rv.Format = view, rv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    for (LabEye &e : g_lab)
        if (FAILED(g_dev->CreateTexture2D(&td, nullptr, &e.out)) ||
            FAILED(g_dev->CreateRenderTargetView(e.out, &rv, &e.outRtv))) {
            logf("lab: no picture of %u x %u (format %d) for an eye", bd.Width, bd.Height, (int)bd.Format);
            return false;
        }
    g_labOutW = bd.Width, g_labOutH = bd.Height, g_labOutFmt = bd.Format;
    return true;
}

// ---------------------------------------------------------------------------------------------
// The menu as a relief.
//
// A menu's frame is a row of flat draws into a target of the game's, one over the other. The frame is taken
// apart into stages, each a picture of the mod's own that starts empty (so it holds its draws alone, with how
// much they cover):
//  0  a film's pictures (the renderer names them), which a menu's art leaves a window for;
//  1  what is drawn before the MechLab's mech - in a menu without one: all the rest;
//  2  what is drawn after the mech: the MechLab's own frame, its panels, buttons and texts.
// At the frame's end each eye's picture is put together from them, in that order, the mech between 1 and 2.
// Each stage is drawn as a relief: a fine mesh, every corner as far behind the screen as the stage's depth map
// says there (white: in the screen's plane; black: [far] metres behind it), so each eye sees it from its own
// side. The depth maps are made for a screen's art so that all that is read and worked - texts, buttons, lists -
// lies in the screen's plane, and the art around it leads up to it: a frame set back, a button raised to it, a
// hangar far behind.
// A depth map is a file of the screen's own, mw4vr_menu\<name>_<stage>.pgm in the game's folder (a stage without
// a file stays flat). A screen is known by its look: <name>_sig.ppm beside the maps is its backdrop's picture
// made small, and a frame whose backdrop looks the same is that screen - whatever the game's textures hold,
// for the game fills them anew each time a screen is come back to. (<name>_sigm.pgm, where there is one: the cells
// of that look that count - a part of the backdrop that changes with what the screen shows is left out.)
// [vr] menu_3d_dump=1 writes each screen that
// is not known yet there - its look and its stages as pictures (<name>_s<stage>.bmp), for the depth maps to be
// made from. The renderer's
// output pass (gamma, into the frame) is made for each eye's picture, and those are what the headset's eyes
// get; the window on the desktop shows the left eye's.
// ---------------------------------------------------------------------------------------------
struct LabPic {
    ID3D11Texture2D *tex;
    ID3D11RenderTargetView *rtv;
    ID3D11ShaderResourceView *srv;
    ID3D11ShaderResourceView *all; // (a stage's: with its smaller pictures, for its look)
};
static const int LAB_STAGES = 3;
static LabPic g_stage[LAB_STAGES];
static bool g_stageUsed[LAB_STAGES]; // this frame has drawn into it
static bool g_layOverWorld;           // this frame's flat draws come after a battle's world: they are the backdrop
static bool labBackdrop() { return g_layFrame == g_frame && g_stageUsed[1] && !g_layOverWorld; }
static ID3D11Texture2D *g_layZ;
static ID3D11DepthStencilView *g_layZv;
struct LabDepth {
    ID3D11Texture2D *tex;
    ID3D11ShaderResourceView *srv;
    bool have; // the stage has a depth map
    float farZ; // black is so many metres behind the screen
};
static LabDepth g_dep[LAB_STAGES];
// what a whole picture is taken apart into, once a frame (menu_3d_keys=2): the relief's picture, what stands in the
// room, the writing
struct LabPart {
    ID3D11Texture2D *tex = nullptr;
    ID3D11RenderTargetView *rtv = nullptr;
    ID3D11ShaderResourceView *srv = nullptr;
};
static LabPart g_part[3];
static UINT g_partW, g_partH;
static ID3D11Texture2D *g_awayTex; // where what is behind the known writing is (ps_away; menu_3d_keys=2)
static ID3D11RenderTargetView *g_awayRtv; // (there until it is drawn)
static ID3D11ShaderResourceView *g_awaySrv;
static LabDepth g_key; // where writing is taken out of a whole picture (<name>_k.pgm; labApi); farZ: its plane
static LabDepth g_keyLayer; // ... and the writing that is known, as a picture (<name>_w.bmp)
static float g_depMech = 0.5f; // where the mech stands: a grey of stage 1's map
// (a whole picture, labApi: a grey of its map, <name>_a.pgm, where what stands in a known room is shown; none: < 0)
static float g_apiStands = -1.0f;
static float g_apiFoot[2] = {0.5f, 0.8f}; // where it stands on the room's floor, of the picture's width and height
static bool g_layMechSeen; // this frame: its mech has been drawn
struct LabScreen {
    std::wstring name;
    std::vector<uint8_t> sig; // its look: LAB_SIG_W x LAB_SIG_H cells of red, green, blue
    // (the look of its whole picture, where the menu comes as one - labApi; empty: its backdrop is all of it)
    std::vector<uint8_t> whole;
    std::vector<uint8_t> use; // of the whole picture's: a cell counts (not 0); empty: all do
    // of the backdrop's: a cell counts (not 0); empty: all do. Where it does not, the backdrop holds a picture that
    // is another one from time to time, and what stands in "sig" there is one of them.
    std::vector<uint8_t> part;
    // its title: the strip at the top of the backdrop where a screen's name stands ("MP3.1 Mission View"), as
    // LAB_TIT_W x LAB_TIT_H cells of grey (<name>_sigt.pgm, tools/menu_titles.py). Empty: none is known, or the
    // screen has none (the hangar, a film).
    std::vector<uint8_t> title;
};
// This frame's menu is one finished picture (labApi, mw4hook's interface without the mod's hooks for a menu's
// draws), not stages drawn one after another.
static bool g_labPic, g_depPic;
// A list opened over a screen - a black box with its lines of text - lies on the backdrop's relief as the backdrop
// itself does: where it reaches over a raised part, a frame's edge, that line of the list stood out before the
// others. So the relief is level where the list is, as deep as its middle there - and nowhere else: the list is
// found by its frame, to the pixel (core.h, mcListBox). (It was told by the 16 x 12 cells of the screen's look and
// made level with the cells around them: the frame beside a list, and a map's dark picture, went flat too.)
static int g_lsBox[4];      // the list in the stage's picture, pixels (right not beyond left: none)
static float g_lsDepth;     // how deep the relief is there, as the depth map has it (0..1)
static std::vector<uint8_t> g_lsMap; // the backdrop's depth map
static UINT g_lsMapW, g_lsMapH;
static ID3D11Texture2D *g_lsTex;
static UINT g_lsW, g_lsH;
static std::vector<LabScreen> g_screens;
static bool g_screensRead;
static int g_scr = -1, g_depScr = -2; // this frame's screen (-1: not known); the one the depth maps are of
static std::vector<uint8_t> g_sig;    // the look last seen to change
static unsigned g_sigFrame, g_sigN = ~0u, g_sigSince; // when it was looked at, with how many draws; unchanged since
static ID3D11Texture2D *g_sigTex;
static UINT g_sigW, g_sigH;
static const UINT LAB_SIG_W = 16, LAB_SIG_H = 12;
static const float LAB_SIG_NEAR = 5.0f; // two looks so far apart at most are one screen (labFar)
// (the screen that was shown stays the screen while its look is so far off at most, and no other is nearer: a list
// opened over a part of it - the MechLab's types, 6.0 to 6.6 off - made all of it flat for as long)
static const float LAB_SIG_STAY = 8.0f;
// A screen is told by its title first. The title's strip is the same picture whatever the screen shows below it -
// another arena's poster, another planet - where the whole look of one screen was 17 apart with two posters and,
// with the cells that change left out, 4.9 to 5.1 against the limit of 5: known in one frame and not in the next,
// and on another PC not at all. Measured on 29 screens: one title against itself 0 to 1.5 (in the headset's
// finished pictures 1.2 to 5.0), against another title 11 and more (6.9: two that are dimmed under a dialog).
// In a running game (1344 x 1008, mw4hook's interface; the titles written from pictures of 3200 x 2400): a title
// against its own 2.5 to 5.7, the same number each time a screen came up - against another one 8.0 and more.
// The strip: the top LAB_TIT_TOP of the height, the middle of the width from LAB_TIT_X0 to LAB_TIT_X1 (the clock
// at the right is not in it). A title is there where LAB_TIT_ORANGE of the strip has the titles' orange.
static const UINT LAB_TIT_W = 48, LAB_TIT_H = 3;
static const float LAB_TIT_TOP = 0.036f, LAB_TIT_X0 = 0.35f, LAB_TIT_X1 = 0.65f, LAB_TIT_ORANGE = 0.05f;
static const float LAB_TIT_NEAR = 7.0f; // a title so far off the nearest known one at most is that title
static const float LAB_TIT_SAME = 4.0f; // screens whose titles are so near the nearest one share it (Options' tabs)
// (with its title known, a screen may be as far off in its look as one that stays - its tabs are 12 and more apart)
static const float LAB_SIG_TITLED = LAB_SIG_STAY;
// ... and further where it is the only screen with that title: nothing else known could be meant. Instant Action,
// its title 6.5 off, its look 7.2 to 7.9 with the pointer on one of its lists and 8.0 to 8.2 beside them: it fell
// flat whenever the pointer left a list, and came back in depth on it (v13.5, a window of 1300 x 975).
static const float LAB_SIG_LONE = 12.0f;
static ID3D11Texture2D *g_titTex;
static UINT g_titW, g_titH;
static bool g_labInMovie;
static std::unordered_map<ID3D11BlendState *, ID3D11BlendState *> g_uiBlend;
static const UINT LAB_GX = 448, LAB_GY = 336; // the relief's mesh

static void labPicDrop(LabPic &p) {
    if (p.rtv) p.rtv->Release();
    if (p.srv) p.srv->Release();
    if (p.all) p.all->Release();
    if (p.tex) p.tex->Release();
    p.rtv = nullptr, p.srv = nullptr, p.all = nullptr, p.tex = nullptr;
}

static bool labPicMake(LabPic &p, D3D11_TEXTURE2D_DESC td, DXGI_FORMAT view, bool mips) {
    D3D11_RENDER_TARGET_VIEW_DESC rv = {};
    rv.Format = view, rv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    D3D11_SHADER_RESOURCE_VIEW_DESC sv = {};
    sv.Format = view, sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, sv.Texture2D.MipLevels = 1;
    D3D11_SHADER_RESOURCE_VIEW_DESC av = sv;
    av.Texture2D.MipLevels = (UINT)-1;
    if (mips) td.MipLevels = 0, td.MiscFlags |= D3D11_RESOURCE_MISC_GENERATE_MIPS;
    return SUCCEEDED(g_dev->CreateTexture2D(&td, nullptr, &p.tex)) &&
           SUCCEEDED(g_dev->CreateRenderTargetView(p.tex, &rv, &p.rtv)) &&
           SUCCEEDED(g_dev->CreateShaderResourceView(p.tex, &sv, &p.srv)) &&
           (!mips || SUCCEEDED(g_dev->CreateShaderResourceView(p.tex, &av, &p.all)));
}

static bool labLayers(UINT w, UINT h, DXGI_FORMAT fmt, DXGI_FORMAT view) {
    if (g_lab[0].lay && g_layW == w && g_layH == h && g_layFmt == fmt && g_layView == view) return true;
    for (LabEye &e : g_lab) {
        LabPic p = {e.lay, e.layRtv, e.laySrv};
        labPicDrop(p);
        e.layRtv = nullptr, e.laySrv = nullptr, e.lay = nullptr;
    }
    for (LabPic &st : g_stage) labPicDrop(st);
    if (g_layZv) g_layZv->Release();
    if (g_layZ) g_layZ->Release();
    g_layZv = nullptr, g_layZ = nullptr;
    g_layW = g_layH = 0;
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = w, td.Height = h, td.MipLevels = 1, td.ArraySize = 1, td.Format = fmt, td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    D3D11_TEXTURE2D_DESC zd = td;
    zd.Format = DXGI_FORMAT_D32_FLOAT, zd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    bool ok = SUCCEEDED(g_dev->CreateTexture2D(&zd, nullptr, &g_layZ)) &&
              SUCCEEDED(g_dev->CreateDepthStencilView(g_layZ, nullptr, &g_layZv));
    for (int st = 0; st < LAB_STAGES; ++st) ok = ok && labPicMake(g_stage[st], td, view, st == 1);
    for (LabEye &e : g_lab) {
        LabPic p = {};
        ok = ok && labPicMake(p, td, view, false);
        e.lay = p.tex, e.layRtv = p.rtv, e.laySrv = p.srv;
    }
    if (!ok) {
        logf("lab: no pictures of %u x %u (format %d, seen as %d) for the menu", w, h, (int)fmt, (int)view);
        return false;
    }
    g_layW = w, g_layH = h, g_layFmt = fmt, g_layView = view;
    logf("lab: the menu is put together from pictures of %u x %u, format %d", w, h, (int)fmt);
    return true;
}

// how far to the side (the pictures' pixels) an eye sees what stands z metres before the screen (behind: below 0)
static float labShift(int eye, float z) {
    const float width = g_vr.width > 0.1f ? g_vr.width : 4.0f;
    labEyes();
    return -g_eyeX[eye] * z / max(g_eyeD[eye] - z, 0.2f) / width * (float)g_layW; // (the right eye sees what is near
                                                                                    // further left)
}
// and how far down
static float labShiftY(int eye, float z) {
    const float width = g_vr.width > 0.1f ? g_vr.width : 4.0f;
    return g_eyeY[eye] * z / max(g_eyeD[eye] - z, 0.2f) / width * (float)g_layW;
}

// a picture of ours as a file: 32 bits a pixel, the top row first
static bool labSave(ID3D11DeviceContext *c, ID3D11Texture2D *t, const std::wstring &path) {
    D3D11_TEXTURE2D_DESC d;
    t->GetDesc(&d);
    D3D11_TEXTURE2D_DESC sd = d;
    sd.Usage = D3D11_USAGE_STAGING, sd.BindFlags = 0, sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ, sd.MiscFlags = 0;
    ID3D11Texture2D *st = nullptr;
    if (FAILED(g_dev->CreateTexture2D(&sd, nullptr, &st)) || !st) return false;
    c->CopyResource(st, t);
    D3D11_MAPPED_SUBRESOURCE mp;
    bool ok = SUCCEEDED(c->Map(st, 0, D3D11_MAP_READ, 0, &mp));
    if (ok) {
        FILE *f = nullptr;
        ok = _wfopen_s(&f, path.c_str(), L"wb") == 0 && f;
        if (f) {
            uint8_t hd[54] = {'B', 'M'};
            const uint32_t bytes = d.Width * d.Height * 4, size = 54 + bytes, off = 54, len = 40, res = 2835;
            const int32_t w = (int32_t)d.Width, h = -(int32_t)d.Height;
            const uint16_t planes = 1, bits = 32;
            memcpy(hd + 2, &size, 4), memcpy(hd + 10, &off, 4), memcpy(hd + 14, &len, 4);
            memcpy(hd + 18, &w, 4), memcpy(hd + 22, &h, 4), memcpy(hd + 26, &planes, 2), memcpy(hd + 28, &bits, 2);
            memcpy(hd + 34, &bytes, 4), memcpy(hd + 38, &res, 4), memcpy(hd + 42, &res, 4);
            fwrite(hd, 1, sizeof hd, f);
            for (UINT y = 0; y < d.Height; ++y) fwrite((const uint8_t *)mp.pData + (size_t)y * mp.RowPitch, 4, d.Width, f);
            fclose(f);
        }
        c->Unmap(st, 0);
    }
    st->Release();
    return ok;
}

// A grey or coloured picture of a file (PGM "P5" or PPM "P6", 8 bits). A comment may say
// "#mw4vr far=<metres> mech=<0..1> foot=<x>,<y>".
static bool labPnm(const std::wstring &path, char kind, UINT &w, UINT &h, std::vector<uint8_t> &px, float *farZ,
                   float *mech, float *foot = nullptr) {
    FILE *f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return false;
    char line[256];
    int got = 0, val[3] = {};
    const bool head = fgets(line, sizeof line, f) && line[0] == 'P' && line[1] == kind;
    while (head && got < 3 && fgets(line, sizeof line, f)) {
        if (line[0] == '#') {
            if (const char *t = strstr(line, "far="))
                if (farZ) *farZ = (float)atof(t + 4);
            if (const char *t = strstr(line, "mech="))
                if (mech) *mech = (float)atof(t + 5);
            if (const char *t = strstr(line, "foot="))
                if (foot) {
                    foot[0] = (float)atof(t + 5);
                    if (const char *u = strchr(t, ',')) foot[1] = (float)atof(u + 1);
                }
            continue;
        }
        char *t = line;
        while (got < 3) {
            char *e = t;
            const long v = strtol(t, &e, 10);
            if (e == t) break;
            val[got++] = (int)v, t = e;
        }
    }
    px.clear();
    if (head && got == 3 && val[0] > 0 && val[1] > 0 && val[0] <= 4096 && val[1] <= 4096 && val[2] == 255) {
        w = (UINT)val[0], h = (UINT)val[1];
        px.resize((size_t)w * h * (kind == '6' ? 3 : 1));
        if (fread(px.data(), 1, px.size(), f) != px.size()) px.clear();
    }
    fclose(f);
    return !px.empty();
}

// a picture of a file as labSave writes them: 32 bits a pixel (blue, green, red, how much it covers)
static bool labBmp(const std::wstring &path, UINT &w, UINT &h, std::vector<uint8_t> &px) {
    FILE *f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return false;
    uint8_t hd[54];
    px.clear();
    if (fread(hd, 1, sizeof hd, f) == sizeof hd && hd[0] == 'B' && hd[1] == 'M') {
        uint32_t off = 0;
        int32_t bw = 0, bh = 0;
        uint16_t bits = 0;
        memcpy(&off, hd + 10, 4), memcpy(&bw, hd + 18, 4), memcpy(&bh, hd + 22, 4), memcpy(&bits, hd + 28, 2);
        const UINT rows = (UINT)(bh < 0 ? -bh : bh);
        if (bits == 32 && bw > 0 && bw <= 4096 && rows > 0 && rows <= 4096 && fseek(f, (long)off, SEEK_SET) == 0) {
            w = (UINT)bw, h = rows;
            px.resize((size_t)w * h * 4);
            const size_t row = (size_t)w * 4;
            for (UINT y = 0; y < h && !px.empty(); ++y) // (the top row first in ours; the bottom row in others)
                if (fread(px.data() + (size_t)(bh < 0 ? y : h - 1 - y) * row, 1, row, f) != row) px.clear();
        }
    }
    fclose(f);
    return !px.empty();
}

// The screens that are known: mw4vr_menu\<name>_sig.ppm is a screen's look, <name>_<stage>.pgm are its depth maps.
static void labScreens() {
    g_screensRead = true;
    const DWORD t0 = GetTickCount();
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((g_dir + L"mw4vr_menu\\*_sig*.p?m").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    // (all that are there, read once: under Wine each asking for a file that is not there searches the whole folder)
    std::vector<std::wstring> there;
    auto isThere = [&](const std::wstring &name) {
        for (const std::wstring &t : there)
            if (!_wcsicmp(t.c_str(), name.c_str())) return true;
        return false;
    };
    do {
        there.push_back(fd.cFileName);
        const size_t len = wcslen(fd.cFileName);
        if (len <= 8 || _wcsicmp(fd.cFileName + len - 8, L"_sig.ppm")) continue;
        LabScreen s;
        s.name = fd.cFileName;
        s.name.resize(s.name.size() - 8); // "_sig.ppm"
        UINT w = 0, ht = 0;
        if (labPnm(g_dir + L"mw4vr_menu\\" + fd.cFileName, '6', w, ht, s.sig, nullptr, nullptr) && w == LAB_SIG_W &&
            ht == LAB_SIG_H)
            g_screens.push_back(s);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    // mw4hook's interface hands a menu over as one finished picture (labApi): a screen whose backdrop is not all of
    // it - a film behind it, panels over it - has a look of that whole picture beside the backdrop's, <name>_siga.ppm.
    for (LabScreen &s : g_screens) {
        std::vector<uint8_t> whole, use;
        UINT w = 0, ht = 0;
        const bool pic = isThere(s.name + L"_siga.ppm") &&
                         labPnm(g_dir + L"mw4vr_menu\\" + s.name + L"_siga.ppm", '6', w, ht, whole, nullptr, nullptr) &&
                         w == LAB_SIG_W && ht == LAB_SIG_H;
        // <name>_sigm.pgm says which cells of a look count - black: this one does not. It belongs to the whole
        // picture's look where the screen has one (a film shows in that picture, another of its pictures every
        // frame), and to the backdrop's look else: a screen whose backdrop holds a picture that changes - a planet
        // seen from its orbit, an arena's poster and the adverts beside it - is one screen with any of them.
        if (!isThere(s.name + L"_sigm.pgm") ||
            !labPnm(g_dir + L"mw4vr_menu\\" + s.name + L"_sigm.pgm", '5', w, ht, use, nullptr, nullptr) ||
            w != LAB_SIG_W || ht != LAB_SIG_H)
            use.clear();
        if (!pic)
            s.part = use;
        else if (g_apiMode)
            s.whole = whole, s.use = use;
        if (!isThere(s.name + L"_sigt.pgm") ||
            !labPnm(g_dir + L"mw4vr_menu\\" + s.name + L"_sigt.pgm", '5', w, ht, s.title, nullptr, nullptr) ||
            w != LAB_TIT_W || ht != LAB_TIT_H)
            s.title.clear();
    }
    unsigned titled = 0;
    for (const LabScreen &s : g_screens) titled += s.title.empty() ? 0 : 1;
    logf("lab: %u screens are known by their look (mw4vr_menu\\<name>_sig.ppm), %u of them by their title as well "
         "(<name>_sigt.pgm), %lu ms",
         (unsigned)g_screens.size(), titled, GetTickCount() - t0);
}

// how far two looks are apart: the mean of their bytes' differences
static float labOff(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b) {
    if (a.size() != b.size() || a.empty()) return 255.0f;
    unsigned sum = 0;
    for (size_t i = 0; i < a.size(); ++i) sum += (unsigned)abs((int)a[i] - (int)b[i]);
    return (float)sum / (float)a.size();
}

// How far two looks are apart as screens: the mean over the three quarters of their cells that differ least. A
// screen's own contents change - another map's picture, another tab, a list - and with all cells counted that
// alone took a screen over the limit (seen: 7.6 to 8.4, the relief coming and going). Two screens differ nearly
// everywhere (11 and more among the known ones), one screen with other contents in a few cells only.
static float labFar(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b, const std::vector<uint8_t> &use) {
    const size_t cells = a.size() / 3;
    if (a.size() != b.size() || cells < 4) return 255.0f;
    std::vector<unsigned> d;
    d.reserve(cells);
    for (size_t i = 0; i < cells; ++i)
        if (use.size() != cells || use[i])
            d.push_back((unsigned)(abs((int)a[i * 3] - (int)b[i * 3]) + abs((int)a[i * 3 + 1] - (int)b[i * 3 + 1]) +
                                   abs((int)a[i * 3 + 2] - (int)b[i * 3 + 2])));
    const size_t n = d.size();
    if (n < 4) return 255.0f;
    const size_t keep = n * 3 / 4;
    std::nth_element(d.begin(), d.begin() + keep, d.end());
    unsigned sum = 0;
    for (size_t i = 0; i < keep; ++i) sum += d[i];
    return (float)sum / (float)(keep * 3);
}

// The look of this frame's backdrop (stage 1): its picture made small - a few cells, each the mean of its part.
// (What the game's textures hold does not tell a screen: the game fills them anew when a screen is come back to.)
static bool labLook(ID3D11DeviceContext *c, std::vector<uint8_t> &sig) {
    if (!g_stage[1].all || g_layFmt != DXGI_FORMAT_B8G8R8A8_UNORM) return false;
    c->GenerateMips(g_stage[1].all);
    UINT lv = 0, w = g_layW, h = g_layH;
    while (w >= 4 * LAB_SIG_W) w = max(w / 2, 1u), h = max(h / 2, 1u), ++lv;
    if (w < LAB_SIG_W || h < LAB_SIG_H) return false;
    if (!g_sigTex || g_sigW != w || g_sigH != h) {
        if (g_sigTex) g_sigTex->Release();
        g_sigTex = nullptr;
        D3D11_TEXTURE2D_DESC sd = {};
        sd.Width = w, sd.Height = h, sd.MipLevels = 1, sd.ArraySize = 1, sd.Format = g_layFmt, sd.SampleDesc.Count = 1;
        sd.Usage = D3D11_USAGE_STAGING, sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(g_dev->CreateTexture2D(&sd, nullptr, &g_sigTex)) || !g_sigTex) return false;
        g_sigW = w, g_sigH = h;
    }
    c->CopySubresourceRegion(g_sigTex, 0, 0, 0, 0, g_stage[1].tex, lv, nullptr);
    D3D11_MAPPED_SUBRESOURCE mp;
    if (FAILED(c->Map(g_sigTex, 0, D3D11_MAP_READ, 0, &mp))) return false;
    sig.assign((size_t)LAB_SIG_W * LAB_SIG_H * 3, 0);
    for (UINT cy = 0; cy < LAB_SIG_H; ++cy)
        for (UINT cx = 0; cx < LAB_SIG_W; ++cx) {
            const UINT x0 = cx * w / LAB_SIG_W, x1 = (cx + 1) * w / LAB_SIG_W;
            const UINT y0 = cy * h / LAB_SIG_H, y1 = (cy + 1) * h / LAB_SIG_H;
            unsigned sum[3] = {};
            for (UINT y = y0; y < y1; ++y) {
                const uint8_t *row = (const uint8_t *)mp.pData + (size_t)y * mp.RowPitch;
                for (UINT x = x0; x < x1; ++x)
                    for (int k = 0; k < 3; ++k) sum[k] += row[x * 4 + 2 - k]; // (red first)
            }
            const unsigned n = (x1 - x0) * (y1 - y0);
            for (int k = 0; k < 3; ++k) sig[((size_t)cy * LAB_SIG_W + cx) * 3 + k] = (uint8_t)((sum[k] + n / 2) / n);
        }
    c->Unmap(g_sigTex, 0);
    return true;
}

// The title's strip of this frame's backdrop (after labLook: its smaller pictures are made), as a known screen's
// (LabScreen::title); has: a title stands there. The strip is read from the picture made small enough to be read
// quickly and large enough for the letters to tell (480 pixels wide at least).
static bool labTitle(ID3D11DeviceContext *c, std::vector<uint8_t> &tit, bool &has) {
    has = false;
    if (!g_stage[1].all || g_layFmt != DXGI_FORMAT_B8G8R8A8_UNORM) return false;
    UINT lv = 0, w = g_layW, h = g_layH;
    while (w >= 960) w = max(w / 2, 1u), h = max(h / 2, 1u), ++lv;
    const UINT x0 = (UINT)((float)w * LAB_TIT_X0 + 0.5f), x1 = (UINT)((float)w * LAB_TIT_X1 + 0.5f);
    const UINT y1 = (UINT)((float)h * LAB_TIT_TOP + 0.5f);
    if (x1 < x0 + LAB_TIT_W || y1 < LAB_TIT_H) return false; // (a picture too small to read a title from)
    const UINT sw = x1 - x0, sh = y1;
    if (!g_titTex || g_titW != sw || g_titH != sh) {
        if (g_titTex) g_titTex->Release();
        g_titTex = nullptr;
        D3D11_TEXTURE2D_DESC sd = {};
        sd.Width = sw, sd.Height = sh, sd.MipLevels = 1, sd.ArraySize = 1, sd.Format = g_layFmt, sd.SampleDesc.Count = 1;
        sd.Usage = D3D11_USAGE_STAGING, sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(g_dev->CreateTexture2D(&sd, nullptr, &g_titTex)) || !g_titTex) return false;
        g_titW = sw, g_titH = sh;
    }
    const D3D11_BOX box = {x0, 0, 0, x1, y1, 1};
    c->CopySubresourceRegion(g_titTex, 0, 0, 0, 0, g_stage[1].tex, lv, &box);
    D3D11_MAPPED_SUBRESOURCE mp;
    if (FAILED(c->Map(g_titTex, 0, D3D11_MAP_READ, 0, &mp))) return false;
    tit.assign((size_t)LAB_TIT_W * LAB_TIT_H, 0);
    unsigned orange = 0;
    for (UINT cy = 0; cy < LAB_TIT_H; ++cy)
        for (UINT cx = 0; cx < LAB_TIT_W; ++cx) {
            const UINT u0 = cx * sw / LAB_TIT_W, u1 = (cx + 1) * sw / LAB_TIT_W;
            const UINT v0 = cy * sh / LAB_TIT_H, v1 = (cy + 1) * sh / LAB_TIT_H;
            unsigned sum = 0;
            for (UINT y = v0; y < v1; ++y) {
                const uint8_t *row = (const uint8_t *)mp.pData + (size_t)y * mp.RowPitch;
                for (UINT x = u0; x < u1; ++x) {
                    const unsigned b = row[x * 4], g = row[x * 4 + 1], r = row[x * 4 + 2];
                    sum += (r * 299 + g * 587 + b * 114 + 500) / 1000; // (grey as a picture program makes it)
                    if (r > 170 && g > 60 && g < 190 && b < 90) ++orange;
                }
            }
            const unsigned n = (u1 - u0) * (v1 - v0);
            tit[(size_t)cy * LAB_TIT_W + cx] = (uint8_t)((sum + n / 2) / n);
        }
    c->Unmap(g_titTex, 0);
    has = (float)orange >= LAB_TIT_ORANGE * (float)(sw * sh);
    return true;
}

// How deep the relief is under the list: the middle of the depth map's values there.
static void labListDepth() {
    g_lsDepth = 1.0f;
    if (g_lsMap.empty() || g_lsBox[2] <= g_lsBox[0] || !g_layW || !g_layH) return;
    unsigned hist[256] = {}, n = 0, v = 0, sum = 0;
    for (UINT y = g_lsBox[1] * g_lsMapH / g_layH; y < g_lsBox[3] * g_lsMapH / g_layH; ++y)
        for (UINT x = g_lsBox[0] * g_lsMapW / g_layW; x < g_lsBox[2] * g_lsMapW / g_layW; ++x)
            ++hist[g_lsMap[(size_t)y * g_lsMapW + x]], ++n;
    while (n && v < 255 && (sum += hist[v]) * 2 < n) ++v;
    if (n) g_lsDepth = (float)v / 255.0f;
}

// The list opened over this frame's backdrop, if there is one (after labLook: its smaller pictures are made; a
// picture of 2600 pixels and more is read at half its size).
static void labList(ID3D11DeviceContext *c) {
    UINT lv = 0, w = g_layW, h = g_layH;
    while (w >= 2600) w = max(w / 2, 1u), h = max(h / 2, 1u), ++lv;
    int box[4] = {};
    if ((!g_labPic || g_labKeys == 2) && w >= 200 && h >= 200) {
        if (!g_lsTex || g_lsW != w || g_lsH != h) {
            if (g_lsTex) g_lsTex->Release();
            g_lsTex = nullptr;
            D3D11_TEXTURE2D_DESC sd = {};
            sd.Width = w, sd.Height = h, sd.MipLevels = 1, sd.ArraySize = 1, sd.Format = g_layFmt, sd.SampleDesc.Count = 1;
            sd.Usage = D3D11_USAGE_STAGING, sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(g_dev->CreateTexture2D(&sd, nullptr, &g_lsTex)) || !g_lsTex) return;
            g_lsW = w, g_lsH = h;
        }
        c->CopySubresourceRegion(g_lsTex, 0, 0, 0, 0, g_stage[1].tex, lv, nullptr);
        D3D11_MAPPED_SUBRESOURCE mp;
        if (FAILED(c->Map(g_lsTex, 0, D3D11_MAP_READ, 0, &mp))) return;
        const uint8_t *px = (const uint8_t *)mp.pData;
        const bool found = mcListBox(px, (int)w, (int)h, (int)mp.RowPitch, box);
        // (the pointer over a corner hides the list, or a part of it: it stays while its place looks like one)
        int was[4];
        for (int k = 0; k < 4; ++k) was[k] = g_lsBox[k] >> lv;
        const int area = (was[2] - was[0]) * (was[3] - was[1]);
        if (area > 0 && (!found || (box[2] - box[0]) * (box[3] - box[1]) < area) &&
            mcListIn(px, (int)w, (int)h, (int)mp.RowPitch, was))
            memcpy(box, was, sizeof box);
        c->Unmap(g_lsTex, 0);
        for (int &v : box) v <<= lv;
    }
    if (!memcmp(box, g_lsBox, sizeof box)) return;
    memcpy(g_lsBox, box, sizeof box);
    labListDepth();
    static unsigned told;
    if (told < 40) {
        ++told;
        if (box[2] > box[0])
            logf("lab: frame %u: a list lies over the screen, %d, %d - %d, %d of %u x %u - the relief is level there (%.2f)",
                 g_frame, box[0], box[1], box[2], box[3], g_layW, g_layH, g_lsDepth);
        else
            logf("lab: frame %u: no list lies over the screen any more", g_frame);
    }
}

// Which screen this frame shows: looked at when its draws are other than the frame's before, and now and then.
static void labScreen(ID3D11DeviceContext *c) {
    if (!g_screensRead) labScreens();
    if (!g_stageUsed[1]) { // (a frame with nothing but a film or texts)
        g_scr = -1, g_sigN = ~0u;
        return;
    }
    if (g_sigN == g_layN && g_frame - g_sigFrame < 8) return;
    g_sigN = g_layN, g_sigFrame = g_frame;
    std::vector<uint8_t> sig;
    if (!labLook(c, sig)) return;
    const bool moved = labOff(sig, g_sig) > 2.0f;
    if (moved) g_sig = sig, g_sigSince = g_frame;
    // The title first (not where the menu comes as one finished picture: the titles known are the backdrops'):
    // the nearest known title, and the screens that share it - the frame is one of those, or not known. Where
    // the frame's title is none of the known ones, or it has none, every screen is looked at as before titles
    // were: so nothing known before is lost where a title reads otherwise than it was written.
    std::vector<uint8_t> tit;
    bool titHas = false;
    const bool titRead = !g_labPic && labTitle(c, tit, titHas);
    float titOff = 255.0f;
    for (size_t i = 0; titRead && titHas && i < g_screens.size(); ++i)
        if (!g_screens[i].title.empty()) titOff = min(titOff, labOff(tit, g_screens[i].title));
    const bool titled = titOff <= LAB_TIT_NEAR;
    int best = -1, sharers = 0; // sharers: the screens that have the frame's title
    float off = 255.0f;
    for (size_t i = 0; i < g_screens.size(); ++i) {
        const LabScreen &k = g_screens[i];
        if (titled && (k.title.empty() || labOff(tit, k.title) > titOff + LAB_TIT_SAME)) continue;
        ++sharers;
        const bool pic = g_labPic && !k.whole.empty();
        const float o = labFar(sig, pic ? k.whole : k.sig, pic ? k.use : k.part);
        if (o < off) off = o, best = (int)i;
    }
    const float limit = !titled ? LAB_SIG_NEAR : sharers == 1 ? LAB_SIG_LONE : LAB_SIG_TITLED;
    const int scr = off <= limit || (best >= 0 && best == g_scr && off <= LAB_SIG_STAY)
                        ? best
                        : -1;
    labList(c);
    static unsigned told;
    if (scr != g_scr && scr >= 0 && titled)
        logf("lab: frame %u: the screen is %ls (its title off by %.1f, its look by %.1f)", g_frame,
             g_screens[scr].name.c_str(), titOff, off);
    else if (scr != g_scr && scr >= 0 && titRead && titHas)
        logf("lab: frame %u: the screen is %ls (its look off by %.1f; its title is none of the known ones, the "
             "nearest off by %.1f)",
             g_frame, g_screens[scr].name.c_str(), off, titOff);
    else if (scr != g_scr && scr >= 0)
        logf("lab: frame %u: the screen is %ls (its look off by %.1f)", g_frame, g_screens[scr].name.c_str(), off);
    else if (scr < 0 && (moved || g_scr >= 0) && told < 60) {
        ++told;
        if (best >= 0 && titled)
            logf("lab: frame %u: a screen that is not known - it stays flat (its title is known, off by %.1f; the "
                 "nearest with that title: %ls, its look off by %.1f)",
                 g_frame, titOff, g_screens[best].name.c_str(), off);
        else if (best >= 0 && titRead && titHas)
            logf("lab: frame %u: a screen that is not known - it stays flat (the nearest: %ls, its look off by %.1f; "
                 "its title is none of the known ones, the nearest off by %.1f)",
                 g_frame, g_screens[best].name.c_str(), off, titOff);
        else if (best >= 0)
            logf("lab: frame %u: a screen that is not known - it stays flat (the nearest: %ls, its look off by %.1f)",
                 g_frame, g_screens[best].name.c_str(), off);
        else
            logf("lab: frame %u: a screen that is not known - it stays flat", g_frame);
    }
    g_scr = scr;
}

// the screen's depth maps: mw4vr_menu\<name>_<stage>.pgm (grey, 8 bits: white in the screen's plane, black "far"
// metres behind it)
static void labDepth() {
    if (g_depScr == g_scr && g_depPic == g_labPic && g_dep[0].srv) return;
    g_depScr = g_scr, g_depPic = g_labPic;
    g_depMech = 0.5f;
    g_apiStands = -1.0f;
    g_apiFoot[0] = 0.5f, g_apiFoot[1] = 0.8f;
    int found = 0;
    for (int st = 0; st < LAB_STAGES; ++st) {
        LabDepth &dp = g_dep[st];
        if (dp.srv) dp.srv->Release();
        if (dp.tex) dp.tex->Release();
        dp.srv = nullptr, dp.tex = nullptr, dp.have = false, dp.farZ = 1.5f;
        std::vector<uint8_t> px;
        UINT w = 0, h = 0;
        if (g_scr >= 0) {
            const std::wstring &name = g_screens[g_scr].name;
            // (the whole picture's map, where mw4hook's interface hands the menu over as one picture: <name>_a.pgm)
            dp.have = g_labPic && st == 1 &&
                      labPnm(g_dir + L"mw4vr_menu\\" + name + L"_a.pgm", '5', w, h, px, &dp.farZ, &g_apiStands,
                             g_apiFoot);
            if (!dp.have)
                dp.have = labPnm(g_dir + L"mw4vr_menu\\" + name + L"_" + std::to_wstring(st) + L".pgm", '5', w, h, px,
                                 &dp.farZ, &g_depMech);
            if (dp.have)
                logf("lab: screen %ls, stage %d: a depth map of %u x %u, black %.2f m behind the screen", name.c_str(), st,
                     w, h, dp.farZ), ++found;
        }
        if (st == 1) { // (for labListDepth)
            g_lsMap.clear();
            if (dp.have && px.size() >= (size_t)w * h) g_lsMap = px, g_lsMapW = w, g_lsMapH = h;
            labListDepth();
        }
        if (px.empty()) px.assign(1, 255), w = h = 1; // (all in the screen's plane)
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = w, td.Height = h, td.MipLevels = 1, td.ArraySize = 1, td.Format = DXGI_FORMAT_R8_UNORM;
        td.SampleDesc.Count = 1, td.Usage = D3D11_USAGE_IMMUTABLE, td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA sd = {px.data(), w, 0};
        if (SUCCEEDED(g_dev->CreateTexture2D(&td, &sd, &dp.tex)) && dp.tex)
            g_dev->CreateShaderResourceView(dp.tex, nullptr, &dp.srv);
    }
    if (!g_labKeys) g_apiStands = -1.0f;
    if (g_awayRtv) g_awayRtv->Release();
    if (g_awaySrv) g_awaySrv->Release();
    if (g_awayTex) g_awayTex->Release();
    g_awayRtv = nullptr, g_awaySrv = nullptr, g_awayTex = nullptr;
    for (int k = 0; k < 2; ++k) { // the key map and the picture of the writing (labApi)
        LabDepth &dp = k ? g_keyLayer : g_key;
        if (dp.srv) dp.srv->Release();
        if (dp.tex) dp.tex->Release();
        dp = {};
        std::vector<uint8_t> px;
        UINT w = 0, h = 0;
        if (g_labKeys && g_labPic && g_scr >= 0) {
            const std::wstring file = g_dir + L"mw4vr_menu\\" + g_screens[g_scr].name;
            dp.have = k ? labBmp(file + L"_w.bmp", w, h, px)
                        : labPnm(file + L"_k.pgm", '5', w, h, px, &dp.farZ, nullptr);
        }
        if (px.empty()) px.assign(k ? 4 : 1, 0), w = h = 1;
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = w, td.Height = h, td.MipLevels = 1, td.ArraySize = 1;
        td.Format = k ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8_UNORM;
        td.SampleDesc.Count = 1, td.Usage = D3D11_USAGE_IMMUTABLE, td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA sd = {px.data(), w * (k ? 4 : 1), 0};
        if (SUCCEEDED(g_dev->CreateTexture2D(&td, &sd, &dp.tex)) && dp.tex)
            g_dev->CreateShaderResourceView(dp.tex, nullptr, &dp.srv);
    }
    if (g_labKeys == 2) {
        D3D11_TEXTURE2D_DESC td = {};
        if (g_key.have && g_keyLayer.have && g_key.tex) {
            g_key.tex->GetDesc(&td);
            td.Format = DXGI_FORMAT_R16G16_FLOAT, td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
            if (SUCCEEDED(g_dev->CreateTexture2D(&td, nullptr, &g_awayTex)) && g_awayTex &&
                SUCCEEDED(g_dev->CreateShaderResourceView(g_awayTex, nullptr, &g_awaySrv)))
                g_dev->CreateRenderTargetView(g_awayTex, nullptr, &g_awayRtv);
        }
    }
    if (g_scr >= 0 && !found)
        logf("lab: screen %ls has no depth maps (mw4vr_menu\\%ls_<stage>.pgm) - it stays flat",
             g_screens[g_scr].name.c_str(), g_screens[g_scr].name.c_str());
}

// [vr] menu_3d_dump: a screen's pictures as files, once it has stood for a moment - a screen not known yet under a
// name made of its look, with that look beside them (2: a known screen's pictures too, anew)
static void labDump(ID3D11DeviceContext *c) {
    // (not with mw4hook's interface: the stages' looks are a little off those of the mod's own way there, and a
    // screen that is known was written once more under another name)
    if (!g_labDump || g_apiMode || !g_stageUsed[1] || g_sig.empty() || g_frame - g_sigSince != 45) return;
    if (g_scr >= 0 && g_labDump < 2) return;
    CreateDirectoryW((g_dir + L"mw4vr_menu").c_str(), nullptr);
    std::wstring name;
    bool ok = true;
    if (g_scr >= 0)
        name = g_screens[g_scr].name;
    else {
        uint64_t key = 1469598103934665603ull;
        for (uint8_t b : g_sig) key = (key ^ b) * 1099511628211ull;
        wchar_t hex[20];
        swprintf(hex, 20, L"%016llx", (unsigned long long)key);
        name = hex;
        FILE *f = nullptr;
        ok = _wfopen_s(&f, (g_dir + L"mw4vr_menu\\" + name + L"_sig.ppm").c_str(), L"wb") == 0 && f;
        if (f) {
            fprintf(f, "P6\n%u %u\n255\n", LAB_SIG_W, LAB_SIG_H);
            fwrite(g_sig.data(), 1, g_sig.size(), f);
            fclose(f);
        }
        LabScreen s;
        s.name = name, s.sig = g_sig;
        g_screens.push_back(s);
    }
    for (int st = 0; st < LAB_STAGES; ++st)
        if (g_stageUsed[st])
            ok = labSave(c, g_stage[st].tex, g_dir + L"mw4vr_menu\\" + name + L"_s" + std::to_wstring(st) + L".bmp") && ok;
    logf("lab: screen %ls: its stages %s (mw4vr_menu)", name.c_str(),
         ok ? "are written as pictures" : "could not be written");
}

// The pointer in a menu's whole picture (labApi). Its picture is a file, mw4vr_menu\pointer.bmp, as it looks in a
// picture 975 high (its colours, and how much it covers beside them); the mouse says where about it is, and the
// picture says where exactly: the game draws it a little off the mouse's place, by the same way all through a run
// (measured: 5 and 42 pixels, the same in every part of the picture). That way is the middle one of the last
// places the pointer was found at, the mouse at rest - looked for wide until three of them say the same, then
// only near. A frame's own find counts for that frame alone, and only if it is a sure one: followed from frame to
// frame, the place wandered off over a picture with much in it, and the pointer's cut stood beside the pointer.
static LabDepth g_ptr;
static std::vector<uint8_t> g_ptrPx;
static UINT g_ptrW, g_ptrH;
static bool g_ptrRead, g_ptrKnown;
static ID3D11Texture2D *g_ptrStage;
static const int LAB_PTR_N = 128; // the part of the picture that is looked at
static float g_ptrOff[2], g_ptrRect[4];
static float g_ptrFound[9][2]; // the last sure finds
static unsigned g_ptrFoundN;
static POINT g_ptrMouse;
// The game's picture has the pointer where it was told a frame or two ago. While it moves, its picture is looked for
// about each of the last places: cut out at the newest one, the hole stood beside the pointer as a second, clear one.
static const int LAB_PTR_LAGS = 5;
static POINT g_ptrLast[LAB_PTR_LAGS]; // the newest first
static int g_ptrLag = 1;              // how many frames ago, as last found while it moved
static void labPointer(ID3D11DeviceContext *c) {
    g_ptrRect[0] = g_ptrRect[1] = g_ptrRect[2] = g_ptrRect[3] = 0;
    if (!g_ptrRead) {
        g_ptrRead = true;
        g_ptr.have = labBmp(g_dir + L"mw4vr_menu\\pointer.bmp", g_ptrW, g_ptrH, g_ptrPx) && g_ptrW <= 64 &&
                     g_ptrH <= 64;
        std::vector<uint8_t> none(4, 0);
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = g_ptr.have ? g_ptrW : 1, td.Height = g_ptr.have ? g_ptrH : 1, td.MipLevels = 1, td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM, td.SampleDesc.Count = 1, td.Usage = D3D11_USAGE_IMMUTABLE;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA sd = {g_ptr.have ? g_ptrPx.data() : none.data(), td.Width * 4, 0};
        if (SUCCEEDED(g_dev->CreateTexture2D(&td, &sd, &g_ptr.tex)) && g_ptr.tex)
            g_dev->CreateShaderResourceView(g_ptr.tex, nullptr, &g_ptr.srv);
        if (g_ptr.have) logf("lab: the pointer's picture is %u x %u (mw4vr_menu\\pointer.bmp)", g_ptrW, g_ptrH);
    }
    const int N = LAB_PTR_N;
    if (!g_ptr.have || g_layFmt != DXGI_FORMAT_B8G8R8A8_UNORM || (int)g_layW < N || (int)g_layH < N) return;
    HWND w = *(HWND *)GM_HWND;
    RECT r;
    POINT p;
    if (!w || !GetClientRect(w, &r) || r.right < 16 || r.bottom < 16) return;
    bool told = false; // (its place is told to the game as part of the picture: there is no way off it to be found)
    float px, py; // (the headset's controllers move it through the renderer: the system's cursor stands still then)
    if (padPointer(&px, &py)) // (parts of the picture, not of the window: that is wider than the picture)
        p = {(LONG)(px * (float)g_layW), (LONG)(py * (float)g_layH)}, told = true, r = {0, 0, (LONG)g_layW, (LONG)g_layH};
    else if (!GetCursorPos(&p) || !ScreenToClient(w, &p))
        return;
    if (told && !g_ptrKnown) g_ptrKnown = true, g_ptrOff[0] = g_ptrOff[1] = 0;
    memmove(g_ptrLast + 1, g_ptrLast, sizeof g_ptrLast - sizeof g_ptrLast[0]);
    g_ptrLast[0] = p;
    bool moves = false;
    for (int i = 1; i < LAB_PTR_LAGS; ++i) moves = moves || g_ptrLast[i].x != p.x || g_ptrLast[i].y != p.y;
    const POINT newest = p;
    if (moves && g_ptrKnown) p = g_ptrLast[g_ptrLag];
    // (the picture in the window: as large as fits, in its middle)
    const float s = min((float)r.right / (float)g_layW, (float)r.bottom / (float)g_layH);
    const float k = (float)g_layH / 975.0f;
    const int sw = max((int)((float)g_ptrW * k + 0.5f), 2), sh = max((int)((float)g_ptrH * k + 0.5f), 2);
    int x = (int)(((float)p.x - ((float)r.right - (float)g_layW * s) * 0.5f) / s + g_ptrOff[0] + 0.5f);
    int y = (int)(((float)p.y - ((float)r.bottom - (float)g_layH * s) * 0.5f) / s + g_ptrOff[1] + 0.5f);
    // (not in the picture)
    if (x < -sw || y < -sh || x > (int)g_layW || y > (int)g_layH || sw > N / 2 || sh > N / 2) return;
    const bool wide = !g_ptrKnown;
    if (!wide || g_frame % 8 == 0) {
        if (!g_ptrStage) {
            D3D11_TEXTURE2D_DESC sd = {};
            sd.Width = sd.Height = (UINT)N, sd.MipLevels = 1, sd.ArraySize = 1, sd.Format = g_layFmt;
            sd.SampleDesc.Count = 1, sd.Usage = D3D11_USAGE_STAGING, sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(g_dev->CreateTexture2D(&sd, nullptr, &g_ptrStage))) g_ptrStage = nullptr;
        }
        const int x0 = max(0, min((int)g_layW - N, x + sw / 2 - N / 2));
        const int y0 = max(0, min((int)g_layH - N, y + sh / 2 - N / 2));
        const D3D11_BOX box = {(UINT)x0, (UINT)y0, 0, (UINT)(x0 + N), (UINT)(y0 + N), 1};
        D3D11_MAPPED_SUBRESOURCE mp;
        if (g_ptrStage) c->CopySubresourceRegion(g_ptrStage, 0, 0, 0, 0, g_stage[1].tex, 0, &box);
        if (g_ptrStage && SUCCEEDED(c->Map(g_ptrStage, 0, D3D11_MAP_READ, 0, &mp))) {
            // how well the pointer's picture fits at a place: how much lighter the picture is where the pointer
            // covers than where it does not
            const bool lags = moves && !wide;
            const int R = wide ? 40 : lags ? 3 : 6;
            float best = -1.0f;
            int bx = 0, by = 0, lag = g_ptrLag;
            for (int i = 0; i < (lags ? LAB_PTR_LAGS : 1); ++i) {
                const int cx = lags ? (int)lroundf((float)(g_ptrLast[i].x - p.x) / s) : 0;
                const int cy = lags ? (int)lroundf((float)(g_ptrLast[i].y - p.y) / s) : 0;
                if (i && lags && g_ptrLast[i].x == g_ptrLast[i - 1].x && g_ptrLast[i].y == g_ptrLast[i - 1].y) continue;
                for (int at2 = 0; at2 < (2 * R + 1) * (2 * R + 1); ++at2) {
                    const int dx = cx + at2 % (2 * R + 1) - R, dy = cy + at2 / (2 * R + 1) - R;
                    const int ax = x - x0 + dx, ay = y - y0 + dy;
                    if (ax < 0 || ay < 0 || ax + sw > N || ay + sh > N) continue;
                    float on = 0, off = 0, an = 0, bn = 0;
                    for (int sy = 0; sy < sh; ++sy) {
                        const uint8_t *row =
                            (const uint8_t *)mp.pData + (size_t)(ay + sy) * mp.RowPitch + (size_t)ax * 4;
                        const uint8_t *spr =
                            g_ptrPx.data() + (size_t)min((UINT)((float)sy / k), g_ptrH - 1) * g_ptrW * 4;
                        for (int sx = 0; sx < sw; ++sx) {
                            const UINT at = min((UINT)((float)sx / k), g_ptrW - 1);
                            const float a = (float)spr[(size_t)at * 4 + 3] / 255.0f;
                            const float lum = (float)(row[sx * 4] + row[sx * 4 + 1] + row[sx * 4 + 2]) / 765.0f;
                            on += a * lum, an += a, off += (1 - a) * lum, bn += 1 - a;
                        }
                    }
                    const float fit = an > 1 && bn > 1 ? on / an - off / bn : -1.0f;
                    if (fit > best) best = fit, bx = dx, by = dy, lag = i;
                }
            }
            c->Unmap(g_ptrStage, 0);
            const bool rest = !moves && p.x == g_ptrMouse.x && p.y == g_ptrMouse.y;
            if (best > 0.33f && rest) { // a find: one more for the way off the mouse's place
                float (&f)[2] = g_ptrFound[g_ptrFoundN++ % 9];
                f[0] = g_ptrOff[0] + (float)bx, f[1] = g_ptrOff[1] + (float)by;
                const unsigned n = min(g_ptrFoundN, 9u);
                float v[2][9];
                for (unsigned q = 0; q < n; ++q) v[0][q] = g_ptrFound[q][0], v[1][q] = g_ptrFound[q][1];
                std::sort(v[0], v[0] + n), std::sort(v[1], v[1] + n);
                const float ox = v[0][n / 2], oy = v[1][n / 2];
                unsigned same = 0; // (it is known once three finds say the same)
                for (unsigned q = 0; q < n; ++q)
                    same += fabsf(g_ptrFound[q][0] - ox) <= 2 && fabsf(g_ptrFound[q][1] - oy) <= 2 ? 1 : 0;
                if (same >= 3 && !g_ptrKnown)
                    logf("lab: frame %u: the pointer is drawn %.0f, %.0f pixels off the mouse's place (fits by %.2f)",
                         g_frame, ox, oy, best);
                if (same >= 3 || g_ptrKnown) {
                    // (this frame's find stays where it is)
                    bx += (int)(g_ptrOff[0] - ox), by += (int)(g_ptrOff[1] - oy);
                    x += (int)(ox - g_ptrOff[0]), y += (int)(oy - g_ptrOff[1]);
                    g_ptrOff[0] = ox, g_ptrOff[1] = oy, g_ptrKnown = true;
                } else {
                    g_ptrOff[0] += (float)bx, g_ptrOff[1] += (float)by, x += bx, y += by, bx = by = 0;
                }
            }
            if (best > 0.40f && g_ptrKnown) x += bx, y += by, g_ptrLag = lags ? lag : g_ptrLag;
        }
    }
    g_ptrMouse = newest;
    if (!g_ptrKnown) return;
    g_ptrRect[0] = (float)x / (float)g_layW, g_ptrRect[1] = (float)y / (float)g_layH;
    g_ptrRect[2] = (float)(x + sw) / (float)g_layW, g_ptrRect[3] = (float)(y + sh) / (float)g_layH;
}

// the game's blend for a draw into the picture of what is worked: the colours as the game blends them, and how
// much of the picture is covered kept beside them
static ID3D11BlendState *labUiBlend(ID3D11BlendState *game) {
    if (!game) return nullptr;
    auto it = g_uiBlend.find(game);
    if (it != g_uiBlend.end()) return it->second;
    D3D11_BLEND_DESC d;
    game->GetDesc(&d);
    ID3D11BlendState *twin = nullptr;
    if (d.RenderTarget[0].BlendEnable) {
        // (a draw that only adds its light - a glow, black where it has none - covers nothing: what lies behind
        // the picture still shows there)
        const bool light = d.RenderTarget[0].DestBlend == D3D11_BLEND_ONE && d.RenderTarget[0].BlendOp == D3D11_BLEND_OP_ADD;
        d.RenderTarget[0].SrcBlendAlpha = light ? D3D11_BLEND_ZERO : D3D11_BLEND_ONE;
        d.RenderTarget[0].DestBlendAlpha = light ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA;
        d.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        d.RenderTarget[0].RenderTargetWriteMask |= D3D11_COLOR_WRITE_ENABLE_ALPHA;
        g_dev->CreateBlendState(&d, &twin);
    }
    if (g_uiBlend.size() > 256) g_uiBlend.clear(); // (the few states of a menu; never as many)
    g_uiBlend[game] = twin;
    return twin;
}

// a flat draw into the game's target: the game's own, and once more into the backdrop's picture or into that of
// what is worked
static bool labLayer(ID3D11DeviceContext *c, ID3D11RenderTargetView *rt, ID3D11Resource *res,
                     const std::function<void()> &fn) {
    D3D11_TEXTURE2D_DESC td = {};
    ID3D11Texture2D *tex = nullptr;
    if (SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&tex)) && tex) {
        tex->GetDesc(&td);
        tex->Release();
    }
    if (g_layFrame != g_frame) { // the frame's first: its target is the game's; our pictures, emptied
        D3D11_RENDER_TARGET_VIEW_DESC rd = {};
        rt->GetDesc(&rd);
        const DXGI_FORMAT view = rd.Format != DXGI_FORMAT_UNKNOWN ? rd.Format : td.Format;
        if (g_layWantW && (td.Width != g_layWantW || td.Height != g_layWantH)) return false; // (a target of another kind)
        if (!td.Width || td.SampleDesc.Count != 1 || !labLayers(td.Width, td.Height, td.Format, view)) return false;
        const float none[4] = {0, 0, 0, 0};
        for (int st = 0; st < LAB_STAGES; ++st) {
            c->ClearRenderTargetView(g_stage[st].rtv, none);
            g_stageUsed[st] = false;
        }
        g_layN = 0, g_layMechSeen = false, g_layOverWorld = false;
        g_layStageN[0] = g_layStageN[1] = g_layStageN[2] = 0;
        g_layFrame = g_frame, g_labPic = false;
    }
    // (the game's target is known by its size and kind: the renderer has more than one of them in a frame)
    if (td.Width != g_layW || td.Height != g_layH || td.Format != g_layFmt) return false;
    if (g_labFrame == g_frame) g_layMechSeen = true; // (the mech's parts have been drawn by now)
    // (A screen opened from a paused battle's menu - the options - is drawn after the battle's world, as the HUD is:
    // all of it would be "what is worked", with no backdrop to know the screen by. It is the backdrop.)
    if (g_inHud && !g_stageUsed[1] && !g_stageUsed[2] && g_labFrame != g_frame && !g_layOverWorld) {
        g_layOverWorld = true;
        static bool told;
        if (!told) {
            told = true;
            logf("lab: frame %u: a screen drawn over a battle's world - its flat draws are its backdrop", g_frame);
        }
    }
    const int stage = g_labInMovie ? 0 : g_layOverWorld ? 1 : (g_inHud || g_layMechSeen) ? 2 : 1;
    g_stageUsed[stage] = true;
    fn();
    ID3D11RenderTargetView *oRT[8] = {};
    ID3D11DepthStencilView *oDSV = nullptr;
    c->OMGetRenderTargets(8, oRT, &oDSV);
    ID3D11BlendState *oBlend = nullptr, *twin = nullptr;
    FLOAT oFactor[4];
    UINT oMask = 0;
    c->OMGetBlendState(&oBlend, oFactor, &oMask);
    twin = labUiBlend(oBlend);
    if (twin) c->OMSetBlendState(twin, oFactor, oMask);
    c->OMSetRenderTargets(1, &g_stage[stage].rtv, nullptr);
    fn();
    if (twin) c->OMSetBlendState(oBlend, oFactor, oMask);
    if (oBlend) oBlend->Release();
    c->OMSetRenderTargets(8, oRT, oDSV);
    for (ID3D11RenderTargetView *v : oRT)
        if (v) v->Release();
    if (oDSV) oDSV->Release();
    ++g_layN, ++g_layStageN[stage];
    return true;
}

// menu_3d_keys=2: the whole picture taken apart, once for both eyes. The shaders look about each place many times, and
// that for each eye's relief was more than a headset's own graphics can do in a frame.
static bool labApart(ID3D11DeviceContext *c) {
    if (g_partW != g_layW || g_partH != g_layH) {
        for (LabPart &p : g_part) {
            if (p.rtv) p.rtv->Release();
            if (p.srv) p.srv->Release();
            if (p.tex) p.tex->Release();
            p = {};
        }
        g_partW = g_layW, g_partH = g_layH;
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = g_layW, td.Height = g_layH, td.MipLevels = 1, td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM, td.SampleDesc.Count = 1;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        for (LabPart &p : g_part)
            if (FAILED(g_dev->CreateTexture2D(&td, nullptr, &p.tex)) || !p.tex ||
                FAILED(g_dev->CreateShaderResourceView(p.tex, nullptr, &p.srv)) ||
                FAILED(g_dev->CreateRenderTargetView(p.tex, nullptr, &p.rtv))) {
                logf("lab: no pictures of %u x %u to take a menu apart into", g_layW, g_layH);
                p.rtv = nullptr;
            }
    }
    for (const LabPart &p : g_part)
        if (!p.rtv) return false;
    const FLOAT one[4] = {1, 1, 1, 1};
    const D3D11_VIEWPORT vp = {0, 0, (float)g_layW, (float)g_layH, 0, 1};
    ID3D11ShaderResourceView *sv[6] = {g_stage[1].srv, nullptr, g_key.srv, g_keyLayer.srv, g_ptr.srv, g_awaySrv};
    ID3D11PixelShader *ps[3] = {g_labPSBack, g_labPSStands, g_labPSFront};
    const bool want[3] = {true, g_key.have && g_apiStands >= 0.0f, g_key.have};
    c->OMSetBlendState(nullptr, one, 0xffffffff);
    c->OMSetDepthStencilState(g_labNoDepth, 0);
    c->RSSetViewports(1, &vp);
    c->VSSetShader(g_labVS, nullptr, 0);
    for (int k = 0; k < 3; ++k) {
        if (!want[k]) continue;
        ID3D11ShaderResourceView *none[6] = {};
        c->PSSetShaderResources(0, 6, none);
        c->OMSetRenderTargets(1, &g_part[k].rtv, nullptr);
        c->PSSetShaderResources(0, 6, sv);
        c->PSSetShader(ps[k], nullptr, 0);
        c->Draw(3, 0);
    }
    c->OMSetRenderTargets(0, nullptr, nullptr);
    return true;
}

// each eye's picture, put together: the stages as reliefs, the mech between them
static bool labCompose(ID3D11DeviceContext *c) {
    if (!g_labState) g_labState = labCreate() ? 1 : -1;
    if (g_labState < 0) return false;
    labScreen(c);
    labDepth();
    for (const LabDepth &dp : g_dep)
        if (!dp.srv) return false;
    const bool mech = g_labFrame == g_frame && g_lab[0].col;

    ID3D11RenderTargetView *oRT[8] = {};
    ID3D11DepthStencilView *oDSV = nullptr;
    ID3D11BlendState *oBlend = nullptr;
    FLOAT oFactor[4];
    UINT oMask = 0, oRef = 0, oVPN = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DepthStencilState *oDS = nullptr;
    ID3D11RasterizerState *oRS = nullptr;
    D3D11_VIEWPORT oVP[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    ID3D11InputLayout *oIL = nullptr;
    D3D11_PRIMITIVE_TOPOLOGY oTopo;
    ID3D11VertexShader *oVS = nullptr;
    ID3D11PixelShader *oPS = nullptr;
    ID3D11GeometryShader *oGS = nullptr;
    ID3D11HullShader *oHS = nullptr;
    ID3D11DomainShader *oDom = nullptr;
    ID3D11ShaderResourceView *oSRV[6] = {}, *oVsSRV = nullptr, *oVsSRV2 = nullptr;
    ID3D11Buffer *oCb = nullptr, *oVsCb = nullptr, *oCb2 = nullptr;
    ID3D11SamplerState *oSam = nullptr, *oVsSam = nullptr;
    c->OMGetRenderTargets(8, oRT, &oDSV);
    c->OMGetBlendState(&oBlend, oFactor, &oMask);
    c->OMGetDepthStencilState(&oDS, &oRef);
    c->RSGetState(&oRS);
    c->RSGetViewports(&oVPN, oVP);
    c->IAGetInputLayout(&oIL);
    c->IAGetPrimitiveTopology(&oTopo);
    c->VSGetShader(&oVS, nullptr, nullptr);
    c->PSGetShader(&oPS, nullptr, nullptr);
    c->GSGetShader(&oGS, nullptr, nullptr);
    c->HSGetShader(&oHS, nullptr, nullptr);
    c->DSGetShader(&oDom, nullptr, nullptr);
    c->PSGetShaderResources(0, 6, oSRV);
    c->VSGetShaderResources(1, 1, &oVsSRV);
    c->VSGetShaderResources(2, 1, &oVsSRV2);
    c->PSGetConstantBuffers(0, 1, &oCb);
    c->PSGetConstantBuffers(2, 1, &oCb2);
    c->VSGetConstantBuffers(1, 1, &oVsCb);
    c->PSGetSamplers(0, 1, &oSam);
    c->VSGetSamplers(0, 1, &oVsSam);

    const FLOAT one[4] = {1, 1, 1, 1}, black[4] = {0, 0, 0, 1};
    const float width = g_vr.width > 0.1f ? g_vr.width : 4.0f;
    const float height = width * (float)g_layH / (float)max(g_layW, 1u);
    labEyes();
    D3D11_VIEWPORT full = {};
    full.Width = (float)g_layW, full.Height = (float)g_layH, full.MaxDepth = 1.0f;
    c->IASetInputLayout(nullptr);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->GSSetShader(nullptr, nullptr, 0);
    c->HSSetShader(nullptr, nullptr, 0);
    c->DSSetShader(nullptr, nullptr, 0);
    c->RSSetState(g_labRaster);
    c->PSSetSamplers(0, 1, &g_labLin);
    c->VSSetSamplers(0, 1, &g_labLin);
    D3D11_MAPPED_SUBRESOURCE mp;
    if (mech && SUCCEEDED(c->Map(g_labPsBuf, 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) {
        const float cb[4] = {g_labFar, (float)g_labW / (float)g_layW, (float)g_labH / (float)g_layH, 0};
        memcpy(mp.pData, cb, sizeof cb);
        c->Unmap(g_labPsBuf, 0);
    }
    if (g_labPic) { // (a whole picture: where its pointer is)
        labPointer(c);
        if (SUCCEEDED(c->Map(g_labPtrBuf, 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) {
            const float cb[12] = {g_ptrRect[0], g_ptrRect[1], g_ptrRect[2], g_ptrRect[3],
                                  g_apiStands >= 0.0f ? 1.0f : 0.0f, g_labSize, g_apiFoot[0], g_apiFoot[1],
                                  g_awaySrv ? 1.0f : 0.0f};
            memcpy(mp.pData, cb, sizeof cb);
            c->Unmap(g_labPtrBuf, 0);
        }
        c->PSSetConstantBuffers(2, 1, &g_labPtrBuf);
        if (g_awayRtv) { // (once for the screen)
            D3D11_TEXTURE2D_DESC ad;
            g_awayTex->GetDesc(&ad);
            D3D11_VIEWPORT vp = {0, 0, (float)ad.Width, (float)ad.Height, 0, 1};
            ID3D11ShaderResourceView *sv[6] = {g_stage[1].srv, nullptr, g_key.srv, g_keyLayer.srv, g_ptr.srv, nullptr};
            c->PSSetShaderResources(0, 6, sv);
            c->OMSetRenderTargets(1, &g_awayRtv, nullptr);
            c->OMSetBlendState(nullptr, one, 0xffffffff);
            c->OMSetDepthStencilState(g_labNoDepth, 0);
            c->RSSetViewports(1, &vp);
            c->VSSetShader(g_labVS, nullptr, 0);
            c->PSSetShader(g_labPSAway, nullptr, 0);
            c->Draw(3, 0);
            c->OMSetRenderTargets(0, nullptr, nullptr);
            g_awayRtv->Release();
            g_awayRtv = nullptr;
        }
    }
    const bool pointed = g_labPic && g_ptrRect[2] > g_ptrRect[0];
    const bool apart = g_labPic && g_labKeys == 2 && g_key.srv && g_keyLayer.srv && g_ptr.srv && labApart(c);
    for (int e = 0; e < 2; ++e) {
        ID3D11ShaderResourceView *none[2] = {};
        c->PSSetShaderResources(0, 2, none);
        c->ClearRenderTargetView(g_lab[e].layRtv, black);
        c->VSSetConstantBuffers(1, 1, &g_labVsBuf);
        bool first = true;
        for (int st = 0; st < LAB_STAGES; ++st) {
            if (g_stageUsed[st]) { // the stage, a relief
                const float farZ = g_dep[st].have ? g_dep[st].farZ * g_labLayers : 0.0f;
                if (SUCCEEDED(c->Map(g_labVsBuf, 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) {
                    // (level under an opened list, and half a mesh cell around it: its rim stays whole)
                    const bool level = st == 1 && (!g_labPic || g_labKeys == 2) && !g_lsMap.empty() &&
                                       g_lsBox[2] > g_lsBox[0];
                    const float hx = 0.5f / LAB_GX, hy = 0.5f / LAB_GY;
                    const float cb[12] = {(float)LAB_GX,            (float)LAB_GY, 2.0f * g_eyeX[e] / width,
                                         2.0f * g_eyeY[e] / height, g_eyeD[e],     farZ,
                                         level ? -1.0f : 0.0f,      g_lsDepth,
                                         (float)g_lsBox[0] / g_layW - hx, (float)g_lsBox[1] / g_layH - hy,
                                         (float)g_lsBox[2] / g_layW + hx, (float)g_lsBox[3] / g_layH + hy};
                    memcpy(mp.pData, cb, sizeof cb);
                    c->Unmap(g_labVsBuf, 0);
                }
                c->ClearDepthStencilView(g_layZv, D3D11_CLEAR_DEPTH, 1.0f, 0);
                c->OMSetRenderTargets(1, &g_lab[e].layRtv, g_layZv);
                c->RSSetViewports(1, &full);
                // (the first lies on nothing: all of it, whatever it says of how much it covers)
                c->OMSetBlendState(first ? nullptr : g_labBlend, one, 0xffffffff);
                c->OMSetDepthStencilState(g_labDepthOn, 0);
                // (a whole picture: its writing, where a key map says so, and its pointer are taken out of the
                // relief ...)
                const bool whole = g_labPic && st == 1 && g_key.srv && g_keyLayer.srv && g_ptr.srv;
                c->VSSetShader(g_labVSRelief, nullptr, 0);
                c->PSSetShader(whole && !apart ? g_labPSBack : g_labPSRelief, nullptr, 0);
                c->VSSetShaderResources(1, 1, &g_dep[st].srv);
                c->PSSetShaderResources(0, 2, none);
                c->PSSetShaderResources(0, 1, whole && apart ? &g_part[0].srv : &g_stage[st].srv);
                if (whole) {
                    ID3D11ShaderResourceView *more[4] = {g_key.srv, g_keyLayer.srv, g_ptr.srv, g_awaySrv};
                    c->PSSetShaderResources(2, 4, more);
                }
                c->Draw(LAB_GX * LAB_GY * 6, 0);
                // (... and drawn over it, each all in one plane: what stands in a known room where the map's header
                // says, the writing as far behind the screen as the key map says, then the pointer in the screen's
                // plane)
                for (int over = -1; whole && over < 2; ++over) {
                    if (over < 0 ? !g_key.have || g_apiStands < 0.0f : over ? !pointed : !g_key.have) continue;
                    if (FAILED(c->Map(g_labVsBuf, 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) continue;
                    const float cb[8] = {(float)LAB_GX,            (float)LAB_GY, 2.0f * g_eyeX[e] / width,
                                         2.0f * g_eyeY[e] / height, g_eyeD[e],     0,
                                         1,                         over < 0 ? (1.0f - g_apiStands) * farZ
                                                                    : over   ? 0.0f
                                                                             : g_key.farZ * g_labLayers};
                    memcpy(mp.pData, cb, sizeof cb);
                    c->Unmap(g_labVsBuf, 0);
                    c->OMSetRenderTargets(1, &g_lab[e].layRtv, nullptr);
                    c->OMSetBlendState(g_labBlend, one, 0xffffffff);
                    c->OMSetDepthStencilState(g_labNoDepth, 0);
                    c->PSSetShader(over > 0  ? g_labPSPointer
                                   : apart   ? g_labPSRelief
                                   : over < 0 ? g_labPSStands
                                              : g_labPSFront,
                                   nullptr, 0);
                    if (apart) c->PSSetShaderResources(0, 1, over > 0 ? &g_stage[st].srv : &g_part[over + 2].srv);
                    c->Draw(LAB_GX * LAB_GY * 6, 0);
                }
                first = false;
            }
            if (st == 1 && mech) { // the mech, before the hangar
                const float farZ = g_dep[1].have ? g_dep[1].farZ * g_labLayers : 0.0f;
                D3D11_VIEWPORT vp = full;
                vp.TopLeftX = labShift(e, -(1.0f - g_depMech) * farZ);
                vp.TopLeftY = labShiftY(e, -(1.0f - g_depMech) * farZ);
                ID3D11ShaderResourceView *sv[2] = {g_lab[e].colSrv, g_lab[e].zSrv};
                c->OMSetRenderTargets(1, &g_lab[e].layRtv, nullptr);
                c->OMSetBlendState(g_labBlend, one, 0xffffffff);
                c->OMSetDepthStencilState(g_labNoDepth, 0);
                c->RSSetViewports(1, &vp);
                c->VSSetShader(g_labVS, nullptr, 0);
                c->PSSetShader(g_labPS, nullptr, 0);
                c->PSSetShaderResources(0, 2, sv);
                c->PSSetConstantBuffers(0, 1, &g_labPsBuf);
                c->Draw(3, 0);
                first = false;
            }
        }
    }

    c->PSSetShaderResources(0, 6, oSRV);
    c->VSSetShaderResources(1, 1, &oVsSRV);
    c->VSSetShaderResources(2, 1, &oVsSRV2);
    c->PSSetConstantBuffers(0, 1, &oCb);
    c->PSSetConstantBuffers(2, 1, &oCb2);
    c->VSSetConstantBuffers(1, 1, &oVsCb);
    c->PSSetSamplers(0, 1, &oSam);
    c->VSSetSamplers(0, 1, &oVsSam);
    c->VSSetShader(oVS, nullptr, 0);
    c->PSSetShader(oPS, nullptr, 0);
    c->GSSetShader(oGS, nullptr, 0);
    c->HSSetShader(oHS, nullptr, 0);
    c->DSSetShader(oDom, nullptr, 0);
    c->OMSetBlendState(oBlend, oFactor, oMask);
    c->OMSetDepthStencilState(oDS, oRef);
    c->RSSetState(oRS);
    c->IASetInputLayout(oIL);
    c->IASetPrimitiveTopology(oTopo);
    c->RSSetViewports(oVPN, oVP);
    c->OMSetRenderTargets(8, oRT, oDSV);
    for (ID3D11RenderTargetView *v : oRT)
        if (v) v->Release();
    for (ID3D11ShaderResourceView *v : oSRV)
        if (v) v->Release();
    if (oVsSRV) oVsSRV->Release();
    if (oVsSRV2) oVsSRV2->Release();
    if (oDSV) oDSV->Release();
    if (oBlend) oBlend->Release();
    if (oDS) oDS->Release();
    if (oRS) oRS->Release();
    if (oIL) oIL->Release();
    if (oVS) oVS->Release();
    if (oPS) oPS->Release();
    if (oGS) oGS->Release();
    if (oHS) oHS->Release();
    if (oDom) oDom->Release();
    if (oCb) oCb->Release();
    if (oCb2) oCb2->Release();
    if (oVsCb) oVsCb->Release();
    if (oSam) oSam->Release();
    if (oVsSam) oVsSam->Release();

    labDump(c);
    return true;
}

// the renderer's output pass, the game's target into the frame: made for each eye's picture, into that eye's
// finished one; and into the frame itself goes the left eye's
static bool labOutput(ID3D11DeviceContext *c, ID3D11Resource *res, const std::function<void()> &fn) {
    const bool have = g_layFrame == g_frame && g_lab[0].lay;
    ID3D11ShaderResourceView *in[LAB_SLOTS] = {};
    c->PSGetShaderResources(0, LAB_SLOTS, in);
    int slot = -1;
    for (int i = 0; i < (int)LAB_SLOTS; ++i) {
        if (!in[i]) continue;
        ID3D11Resource *r = nullptr;
        in[i]->GetResource(&r);
        ID3D11Texture2D *t = nullptr;
        D3D11_TEXTURE2D_DESC d = {};
        if (r && SUCCEEDED(r->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&t)) && t) {
            t->GetDesc(&d);
            t->Release();
        }
        if (slot < 0 && d.Width == g_layW && d.Height == g_layH && d.Format == g_layFmt) slot = i;
        if (r) r->Release();
    }
    D3D11_TEXTURE2D_DESC bd = {};
    ID3D11Texture2D *tex = nullptr;
    if (SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&tex)) && tex) {
        tex->GetDesc(&bd);
        tex->Release();
    }
    static unsigned told;
    { // (the game's target is as large as what this pass draws: the next frame's first flat draw is known by it)
        D3D11_VIEWPORT ov[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
        UINT on = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
        c->RSGetViewports(&on, ov);
        if (on) g_layWantW = (UINT)ov[0].Width, g_layWantH = (UINT)ov[0].Height;
    }
    bool ok = have && slot >= 0 && bd.Width && bd.SampleDesc.Count == 1 && labOut(bd);
    if (have && !ok && told < 3) {
        ++told;
        logf("lab: the output pass does not read the game's target (%d) or has no plain frame (%u x %u) - the menu "
             "stays flat",
             slot, bd.Width, bd.Height);
    }
    if (ok) {
        labCompose(c);
        if (!g_labHalf) {
            D3D11_BLEND_DESC hd = {};
            hd.RenderTarget[0].BlendEnable = TRUE;
            hd.RenderTarget[0].SrcBlend = D3D11_BLEND_BLEND_FACTOR, hd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_BLEND_FACTOR;
            hd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
            hd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE, hd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
            hd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
            hd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            g_dev->CreateBlendState(&hd, &g_labHalf);
        }
        ID3D11RenderTargetView *oRT[8] = {};
        ID3D11DepthStencilView *oDSV = nullptr;
        c->OMGetRenderTargets(8, oRT, &oDSV);
        const float black[4] = {0, 0, 0, 1};
        for (int e = 0; e < 2; ++e) {
            c->ClearRenderTargetView(g_lab[e].outRtv, black);
            c->OMSetRenderTargets(1, &g_lab[e].outRtv, nullptr);
            c->PSSetShaderResources((UINT)slot, 1, &g_lab[e].laySrv);
            fn();
        }
        c->OMSetRenderTargets(8, oRT, oDSV);
        c->PSSetShaderResources((UINT)slot, 1, &g_lab[0].laySrv);
        fn();
        if (g_labOn == 2 && g_labHalf) { // (to look into it: the right eye's picture half over the left eye's)
            ID3D11BlendState *oBlend = nullptr;
            FLOAT oFactor[4];
            UINT oMask = 0;
            c->OMGetBlendState(&oBlend, oFactor, &oMask);
            const FLOAT half[4] = {0.5f, 0.5f, 0.5f, 0.5f};
            c->OMSetBlendState(g_labHalf, half, 0xffffffff);
            c->PSSetShaderResources((UINT)slot, 1, &g_lab[1].laySrv);
            fn();
            c->OMSetBlendState(oBlend, oFactor, oMask);
            if (oBlend) oBlend->Release();
        }
        c->PSSetShaderResources((UINT)slot, 1, &in[slot]);
        for (ID3D11RenderTargetView *v : oRT)
            if (v) v->Release();
        if (oDSV) oDSV->Release();
        g_labOutFrame = g_frame;
        static unsigned logged;
        if (logged < 3) {
            ++logged;
            logf("lab: frame %u: %u flat draws; the output pass reads the game's target in slot %d", g_frame, g_layN, slot);
        }
    }
    for (ID3D11ShaderResourceView *v : in)
        if (v) v->Release();
    return ok;
}

// The output pass without a draw: where the game's target goes into the frame as it is - the same size, no gamma
// to apply - the renderer copies it there (a clear, then CopySubresourceRegion) and draws nothing. The copy is made
// from each eye's picture into that eye's finished one, and from the left eye's into the frame itself.
// (menu_3d=2, the right eye's picture half over the left eye's in the window, needs the draw.)
bool labCopy(ID3D11DeviceContext *c, ID3D11Resource *to, ID3D11Resource *from,
             const std::function<void(ID3D11Resource *, ID3D11Resource *)> &fn) {
    if (!g_labOn || !labMenu() || !g_labInOut || (void *)c != (void *)g_imm || !g_dev || !to || !from) return false;
    D3D11_TEXTURE2D_DESC sd = {}, bd = {};
    ID3D11Texture2D *tex = nullptr;
    if (SUCCEEDED(from->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&tex)) && tex) {
        tex->GetDesc(&sd);
        tex->Release();
    }
    // (What the output pass copies into the frame is the game's target: the next frame's first flat draw is known by
    // its size, as in labOutput. Also in a frame without layers - a paused battle's output pass has said another
    // size, 3200 x 3200 for a menu of 3200 x 2400, and with that every flat draw of the menu after it was turned
    // away, so that no frame had layers and this place was never reached: the menu stayed flat until a screen
    // came whose output pass is a draw.)
    if (sd.Width && (sd.BindFlags & D3D11_BIND_RENDER_TARGET) && sd.SampleDesc.Count == 1)
        g_layWantW = sd.Width, g_layWantH = sd.Height;
    if (g_layFrame != g_frame || !g_lab[0].lay) return false;
    if (sd.Width != g_layW || sd.Height != g_layH || sd.Format != g_layFmt) return false; // (not the game's target)
    tex = nullptr;
    if (SUCCEEDED(to->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&tex)) && tex) {
        tex->GetDesc(&bd);
        tex->Release();
    }
    g_layWantW = g_layW, g_layWantH = g_layH; // (as labOutput: the next frame's first flat draw is known by it)
    if (!bd.Width || bd.SampleDesc.Count != 1 || !labOut(bd)) {
        static unsigned told;
        if (told < 3) {
            ++told;
            logf("lab: the output pass copies into a frame that is not plain (%u x %u) - the menu stays flat", bd.Width,
                 bd.Height);
        }
        return false;
    }
    labCompose(c);
    const float black[4] = {0, 0, 0, 1};
    for (int e = 0; e < 2; ++e) {
        c->ClearRenderTargetView(g_lab[e].outRtv, black);
        fn(g_lab[e].out, g_lab[e].lay);
    }
    fn(to, g_lab[0].lay);
    g_labOutFrame = g_frame;
    static unsigned logged;
    if (logged < 3) {
        ++logged;
        logf("lab: frame %u: %u flat draws; the output pass copies the game's target into the frame", g_frame, g_layN);
    }
    return true;
}

// api.cpp: mw4hook's own interface draws the menus itself and hands a frame over as one finished picture - no
// draws to take apart into stages. The whole picture is the one stage then, a relief by the screen's depth map
// (the map of the whole picture, <name>_a.pgm, where the backdrop is not all of it; else the backdrop's), and
// eyes gets each eye's picture of it. Texts and the pointer lie on what they are drawn over; the MechLab's mech
// stays flat on its hangar. false: no pictures - the menu is shown flat.
bool labApi(ID3D11DeviceContext *c, ID3D11Texture2D *pic, ID3D11Texture2D **eyes) {
    if (!g_labOn || !g_dev || !c || !pic) return false;
    D3D11_TEXTURE2D_DESC d;
    pic->GetDesc(&d);
    if (d.Format != DXGI_FORMAT_B8G8R8A8_UNORM || d.SampleDesc.Count != 1 ||
        !labLayers(d.Width, d.Height, d.Format, d.Format)) {
        static bool told;
        if (!told)
            logf("lab: the menu's picture is %u x %u, format %d - no relief of it", d.Width, d.Height, (int)d.Format);
        told = true;
        return false;
    }
    c->CopySubresourceRegion(g_stage[1].tex, 0, 0, 0, 0, pic, 0, nullptr);
    g_labPic = true;
    g_layFrame = g_frame, g_layN = 1, g_layMechSeen = false, g_layOverWorld = false;
    g_stageUsed[0] = g_stageUsed[2] = false, g_stageUsed[1] = true;
    if (!labCompose(c)) return false;
    eyes[0] = g_lab[0].lay, eyes[1] = g_lab[1].lay;
    static bool told;
    if (!told)
        logf("lab: frame %u: the menu's whole picture, %u x %u, as a relief for each eye", g_frame, d.Width, d.Height);
    told = true;
    return true;
}

// api.cpp, as mw4hook's interface hands a menu's frame over, where the mod's hooks took the menu's draws apart
// (labFlat, labDraw): the frame's stages put together for each eye. The interface hands the frame over before the
// renderer's output pass, in which that is done on the mod's own way (labCopy, labOutput). false: no stages in
// this frame.
bool labStaged(ID3D11DeviceContext *c, ID3D11Texture2D **eyes) {
    // (The interface hands a menu's frame over more often than the game draws one. A frame without draws has no
    // stages: it keeps the pictures of the last that had - taken from its finished picture instead, labApi, the
    // MechLab's mech was a cut-out at another size in every such frame, and grew and shrank as it turned.)
    static unsigned last = ~0u;
    if (!g_labOn || !c || !g_lab[0].lay || !g_lab[1].lay) return false;
    if (g_labPic || g_layFrame != g_frame || !g_layN) {
        if (g_labPic || last == ~0u || g_frame - last > 60) return false;
        eyes[0] = g_lab[0].lay, eyes[1] = g_lab[1].lay;
        return true;
    }
    last = g_frame;
    labCompose(c);
    { // (how a frame's draws are shared out among the stages, whenever that changes much: a list opened over a
      // screen moved the whole picture in depth, and nothing in the log told why)
        static unsigned was[3] = {~0u, ~0u, ~0u}, told;
        bool other = false;
        for (int st = 0; st < 3; ++st)
            other = other || (was[st] == 0) != (g_layStageN[st] == 0) || was[st] > 2 * g_layStageN[st] + 2 ||
                    g_layStageN[st] > 2 * was[st] + 2;
        if (other && told < 80) {
            ++told;
            logf("lab: frame %u: the menu's %u flat draws: %u a film's, %u the backdrop's, %u what is worked (before: "
                 "%d, %d, %d); screen %d, a list over it: %s",
                 g_frame, g_layN, g_layStageN[0], g_layStageN[1], g_layStageN[2], (int)was[0], (int)was[1], (int)was[2],
                 g_scr, g_lsBox[2] > g_lsBox[0] ? "yes" : "no");
            memcpy(was, g_layStageN, sizeof was);
        }
    }
    eyes[0] = g_lab[0].lay, eyes[1] = g_lab[1].lay;
    static bool told;
    if (!told) logf("lab: frame %u: %u flat draws of the menu's, put together for each eye", g_frame, g_layN);
    told = true;
    return true;
}

// main.cpp: a top-level label of the renderer's begins (null: it ends)
void labLabel(const wchar_t *name) {
    g_labInOut = name && wcsncmp(name, L"output", 6) == 0;
    g_labInMovie = name && wcsncmp(name, L"movie", 5) == 0;
}

// draws.cpp, in place of a flat draw of the game's (fn makes it): true - it was made here, for the game and for
// the menu's pictures
bool labFlat(ID3D11DeviceContext *c, const std::function<void()> &fn) {
    if (!g_labOn || !labMenu() || g_in3D || (void *)c != (void *)g_imm || !g_dev) return false;
    ID3D11RenderTargetView *rt = nullptr;
    ID3D11DepthStencilView *ds = nullptr;
    c->OMGetRenderTargets(1, &rt, &ds);
    ID3D11Resource *res = nullptr;
    if (rt) rt->GetResource(&res);
    bool done = false;
    if (res) done = g_labInOut ? labOutput(c, res, fn) : labLayer(c, rt, res, fn);
    if (res) res->Release();
    if (rt) rt->Release();
    if (ds) ds->Release();
    return done;
}

// vr.cpp: this frame has a picture of the menu for each eye
bool labEyes2() { return g_labOn && g_labOutFrame == g_frame && g_lab[0].out && g_lab[1].out; }

// vr.cpp, as a menu's frame goes into an eye's image: the picture to take - the frame itself (bb), or this eye's
// own
ID3D11Texture2D *labEye(int eye, ID3D11Texture2D *bb) {
    if (!g_labOn || g_labOutFrame != g_frame || eye < 0 || eye > 1 || !g_lab[eye].out) return bb;
    return g_lab[eye].out;
}
