// ---------------------------------------------------------------------------------------------
// The cockpit's mask: which pixels of an eye's picture are the cockpit's. With [vr] world_turn (vr.cpp) the eyes'
// picture is turned on with the mech between the game's frames - and the cockpit, which turns with the mech and so
// stands still before the pilot, must not go with it. The thread that draws the turned picture looks the cockpit
// up by this mask, with its own step alone.
// The mask is told by depth. The mod's own cockpit (mw5.cpp) is pressed into the nearest part of the depth range,
// where nothing of the world is: it is told exactly. Without it, the game's cockpit and the mech's own parts beside
// it are what is nearer than the cockpit's range - and so is the ground beside the mech, which then stays with the
// cockpit. The mech's arms beside our own cockpit (arms.cpp) lie at the world's depth: they are drawn into the
// mask once more, as the cockpit - turned and shifted with the world they jumped back with every frame of the
// game's. The mask is a texture of its own for each eye, 16 bits: 1 is the cockpit. Below 0.95 it is the world, and
// tells how far: 0.9 * MASK_NEAR over the distance (0: far away; nearer than MASK_NEAR: as if there) - by that the
// thread shifts the world as the mech walks (vr.cpp). (It was the alpha of the eye's picture first: 8 bits, with
// two to four steps left for water far away - bands of it shifted by different amounts, and the water's glitter
// flickered along their edges.)
// One triangle over the picture; the device context's state is put back. The calls that the mod hooks go to the
// runtime's own functions, so the mod's book-keeping of the game's state stays as it is.

#include "mod.h"

typedef void(STDMETHODCALLTYPE *MkPFN_Viewports)(ID3D11DeviceContext *, UINT, const D3D11_VIEWPORT *);

static const char g_maskHlsl[] = R"HLSL(
Texture2D<float> zt : register(t0);
cbuffer C : register(b0) {
    float4 k; // x: the near plane over the distance the cockpit ends at; y: above 0.5 = nearer is larger;
              // zw: depth texels a pixel
    float4 q; // x: the near plane over MASK_NEAR
};
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 ps(float4 p : SV_Position) : SV_Target {
    float d = zt.Load(int3(p.xy * k.zw, 0));
    float nd = k.y > 0.5 ? d : 1 - d; // the near plane over the distance (the far plane is far away)
    if (nd > k.x) return float4(1, 1, 1, 1);
    // The world: the nearest of the pixel and those about it. The picture's edges are smoothed, the depth's
    // are not: a thing's rim is mixed into the pixel beside it, whose depth is the ground's behind. Shifted by
    // that, the rim stayed back as the camera flew about a mech that stands - a thin line along its edge in
    // every picture carried on (seen in the headset's recording of a mission's end, 2026-12-03).
    uint w, h;
    zt.GetDimensions(w, h);
    // (Two pixels each way: a thing a pixel thin - a mech's aerial - is in the depth as a broken line, a little
    // beside where the smoothed picture has it, and with one pixel each way it still bent and doubled.)
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x) {
            float e = zt.Load(int3(clamp((p.xy + float2(x, y)) * k.zw, float2(0, 0), float2(w - 1, h - 1)), 0));
            e = k.y > 0.5 ? e : 1 - e;
            if (e <= k.x) nd = max(nd, e);
        }
    float v = 0.9 * min(1, nd / q.x);
    return float4(v, v, v, v);
}
// the mech's arms into the mask: the shapes as mw5.cpp drew them, a little nearer, so that they pass the test
// against the pass's depth buffer where they are seen and fail it where the world lies before them
cbuffer A : register(b1) {
    row_major float4x4 M; // an arm's shape -> this eye's view space (x right, y up, z forward)
    float4 proj;          // P00, P11, the near plane, above 0: nearer is larger
    float4 arm;           // x: the mask's value for this arm at no distance (mask.h; 1 and more: the cockpit's);
                          // y: the span for its distance
    float4 off;           // xy: where the view's axis lies in the picture (clip x = P00 x + off.x z, y alike)
};
struct VA { float4 p : SV_Position; float3 a : TEXCOORD0; };
VA vs_arm(float3 p : POSITION) {
    VA o;
    float3 v = mul(M, float4(p, 1)).xyz;
    float n = proj.z * 1.001;
    o.p = float4(proj.x * v.x + off.x * v.z, proj.y * v.y + off.y * v.z, proj.w > 0 ? n : v.z - n, v.z);
    o.a = float3(v.z, arm.x, arm.y);
    return o;
}
// what moves, from outside the mech: a disc about each such object's origin, where the picture is at its distance
struct VO { float4 p : SV_Position; float2 l : TEXCOORD0; float2 r : TEXCOORD1; };
VO vs_obj(float2 p : POSITION, float2 l : TEXCOORD0, float2 r : TEXCOORD1) {
    VO o;
    o.p = float4(p, 0, 1);
    o.l = l;
    o.r = r;
    return o;
}
float4 ps_obj(VO i) : SV_Target {
    float d = zt.Load(int3(i.p.xy * k.zw, 0));
    float nd = k.y > 0.5 ? d : 1 - d;
    if (dot(i.l, i.l) > 1 || nd < i.r.x || nd > i.r.y) discard;
    return float4(1, 1, 1, 1);
}
// What moves, from outside the mech, on mw4hook's interface: the renderer tells for every pixel how far it went in
// the picture since the last frame. Where that is not what the camera's own step makes of a point that stands at
// the pixel's depth, the thing has moved - and stays as it was drawn (the mask says cockpit there).
Texture2D<float4> mt : register(t1); // xy: this frame's place less the last frame's, parts of the picture, y down
cbuffer V : register(b2) {
    row_major float4x4 back; // this frame's clip space -> the last frame's, for what stands
    float4 mv;               // xy: the motion's texels a pixel; zw: one over the picture's size
    float4 lim;              // x: how far apart in pixels counts as moved; y: the same for what is carried on;
                             // z: and how far in the world, metres a frame; w: from where it is carried on in full
    row_major float4x4 toWorld; // this frame's clip space -> the world
    float4 show;             // x above 0.5: what moves too slowly to be carried on is told as well
};
float4 ps_move(float4 p : SV_Position) : SV_Target {
    float d = zt.Load(int3(p.xy * k.zw, 0));
    if ((k.y > 0.5 ? d : 1 - d) < 0.000001) discard; // the sky
    float2 uv = p.xy * mv.zw;
    float4 c = mul(back, float4(uv.x * 2 - 1, 1 - uv.y * 2, d, 1));
    if (c.w <= 0) discard;
    float2 was = float2(c.x / c.w * 0.5 + 0.5, 0.5 - c.y / c.w * 0.5);
    float2 off = (mt.Load(int3(p.xy * mv.xy, 0)).xy - (uv - was)) / mv.zw;
    if (dot(off, off) < lim.x * lim.x) discard;
    return float4(1, 1, 1, 1);
}
// The same for the thread, which carries what moves on by its own way (mask.h, g_maskMv): into a picture half as
// large, the way itself. p: the half picture's pixel - the four of the mask's it covers meet at twice its place.
Texture2D<float> mk : register(t2); // the eye's mask, as made above
// one pixel of the eye's picture (q: its middle): its own way, its distance (the mask's value) and a 1, or nothing
float4 mv1(float2 q) {
    float2 uv = q * mv.zw;
    if (uv.x < 0 || uv.y < 0 || uv.x > 1 || uv.y > 1) return float4(0, 0, 0, 0);
    float near = mk.Load(int3(q, 0));
    if (near > 0.95) return float4(0, 0, 0, 0); // the cockpit, an arm
    float d = zt.Load(int3(q * k.zw, 0));
    if ((k.y > 0.5 ? d : 1 - d) < 0.000001) return float4(0, 0, 0, 0); // the sky
    float4 c = mul(back, float4(uv.x * 2 - 1, 1 - uv.y * 2, d, 1));
    if (c.w <= 0) return float4(0, 0, 0, 0);
    float2 was = float2(c.x / c.w * 0.5 + 0.5, 0.5 - c.y / c.w * 0.5);
    float2 own = mt.Load(int3(q * mv.xy, 0)).xy - (uv - was);
    float2 off = own / mv.zw;
    if (dot(off, off) < lim.y * lim.y) return float4(0, 0, 0, 0);
    // ... and by how far that is in the world: a bough or a fern in the wind, right before the camera, goes many
    // pixels a frame and a few centimetres. Carried on by that swaying the trees jumped and the plants about a
    // mech flickered (seen in the headset at 20 pictures a second, 2026-12-03; [vr] world_move=2 shows it).
    float2 u2 = uv - own;
    float4 a = mul(toWorld, float4(uv.x * 2 - 1, 1 - uv.y * 2, d, 1));
    float4 b = mul(toWorld, float4(u2.x * 2 - 1, 1 - u2.y * 2, d, 1));
    if (a.w != 0 && b.w != 0) {
        float3 g = a.xyz / a.w - b.xyz / b.w;
        // (not carried on; how fast it is against the limit goes along, for [vr] world_move=2 to show)
        float sp = length(g);
        if (sp < lim.z) return float4(0, 0, show.x > 0.5 ? sp / lim.z : 0, 0);
        // From there up to lim.w more and more of its way, and all of it above. With one limit and nothing in
        // between, a mech that turns had a hole about the place it turns on - there it stands in the world -,
        // and at the hole's rim what was carried on went two to four pixels a frame beside what was not: the
        // part's edge flickered ([vr] world_move=2 showed the hole as rings, 2026-12-03).
        own *= smoothstep(lim.z, lim.w, sp);
    }
    return float4(own, near, 1);
}
// A pixel of the half picture moves if any of its four does, or one within two pixels of them: the mean way of those. (With
// one of the four asked alone, a moving thing's rim fell through where that one was the ground behind it - and
// the thread left the rim where it was drawn while the thing went on: a thin line beside the mech, every frame
// carried on. The ground's pixel next to a thing goes with it now, which does not show.)
// z: how far the thing is, the nearest of them (the mask's value). The ground's pixel beside a thing tells the
// ground's distance, and looked for by that one the thing is not found where it is: with the camera circling the
// mech at 27 pictures a second its thin antennas stood many times over, its rims twice (recording of 2026-12-24).
float4 ps_mv(float4 p : SV_Position) : SV_Target {
    float2 b = floor(p.xy) * 2;
    float4 s = float4(0, 0, 0, 0);
    float slow = 0, near = 0; // slow: the fastest of what moves here below the limit, as a share of the limit
    for (int y = -2; y <= 3; ++y)
        for (int x = -2; x <= 3; ++x) {
            float4 m = mv1(b + float2(x, y) + 0.5);
            if (m.w > 0.5) near = max(near, m.z);
            else slow = max(slow, m.z);
            s += float4(m.xy, 0, m.w);
        }
    if (s.w < 0.5) return float4(0, 0, slow, 0);
    return float4(s.xy / s.w, near, 1);
}
float4 ps_arm(VA i) : SV_Target {
    float v = i.a.y >= 1 ? 1 : i.a.y + i.a.z * min(1, 1 / max(i.a.x, 1));
    return float4(v, v, v, v);
}
)HLSL";

bool g_maskOn;
float g_maskOutRange;
ID3D11Texture2D *g_maskZ[2];
unsigned g_maskFrame[2] = {~0u, ~0u};
ID3D11Texture2D *g_maskMv[2];
unsigned g_maskMvFrame[2] = {~0u, ~0u};
bool g_maskMvSlow;
bool g_maskCarry;

static ID3D11VertexShader *g_mkVS;
static ID3D11PixelShader *g_mkPS;
static ID3D11BlendState *g_mkBlend;
static ID3D11DepthStencilState *g_mkDepth;
static ID3D11RasterizerState *g_mkRaster;
static ID3D11Buffer *g_mkCB;
static int g_mkState; // 0: not made yet, 1: ready, -1: failed (no mask: the cockpit turns with the world)
static ID3D11VertexShader *g_mkArmVS;
static ID3D11PixelShader *g_mkArmPS;
static ID3D11InputLayout *g_mkArmIL;
static ID3D11DepthStencilState *g_mkArmDepth[2]; // [1]: nearer is larger
static ID3D11Buffer *g_mkArmCB;
static int g_mkArmState; // 0: not made yet, 1: ready, -1: failed (the arms count as world)

// ---- what moves, from outside the mech (mask.h) ----
enum { MK_OBJS = 256 };
static const float MK_OBJ_R = 6.0f;          // an object's parts lie within this of its origin (the world's units)
static const double MK_OBJ_MOVED = 0.001;    // core.h, mcObjMoved: more than this, and it has moved
static float g_mkObj[MK_OBJS][2][4];         // the origins of what moved, in each eye's clip space
static int g_mkObjN;
static unsigned g_mkObjFrame = ~0u;          // the frame they are of
static bool g_mkObjOk;                       // ... and in it the camera's own way is known
static float g_mkW[2][16];                   // the main camera's world -> clip: this pass's, the pass's before
static unsigned g_mkWPass[2] = {~0u, ~0u};   // which passes: the frame twice, plus one for the right eye's
static McM4 g_mkK;                           // the last frame's times this frame's inverse
static unsigned g_mkKFrame = ~0u;            // the frame it was worked out in (or could not be)
static unsigned g_mkSeen, g_mkMoved;         // (told in the log: objects looked at, and found moving)
static double g_mkStoodMax, g_mkMovedMin;
static ID3D11VertexShader *g_mkObjVS;
static ID3D11PixelShader *g_mkObjPS;
static ID3D11InputLayout *g_mkObjIL;
static ID3D11Buffer *g_mkObjVB;
static int g_mkObjState; // 0: not made yet, 1: ready, -1: failed

void maskView(const float *w) {
    if (!g_maskOn) return;
    const unsigned pass = g_frame * 2 + (g_camPassEye == 1 ? 1 : 0);
    if (g_mkWPass[0] != pass) {
        memcpy(g_mkW[1], g_mkW[0], sizeof g_mkW[0]);
        g_mkWPass[1] = g_mkWPass[0], g_mkWPass[0] = pass;
    }
    memcpy(g_mkW[0], w, sizeof g_mkW[0]);
}

static unsigned g_mkApiMoveFrame = ~0u; // mw4hook's interface: the frame what moves was told in by its motion
bool maskMoveKnown() {
    return (g_mkObjFrame == g_frame && g_mkObjOk && g_mkObjState == 1) || g_mkApiMoveFrame == g_frame;
}

static bool mkObjCreate() {
    if (!g_compile || !g_dev) return false;
    ID3DBlob *code[2] = {}, *err[2] = {};
    HRESULT hr[2];
    hr[0] = g_compile(g_maskHlsl, sizeof(g_maskHlsl) - 1, "mask", nullptr, nullptr, "vs_obj", "vs_5_0", 1 << 15, 0,
                      &code[0], &err[0]);
    hr[1] = g_compile(g_maskHlsl, sizeof(g_maskHlsl) - 1, "mask", nullptr, nullptr, "ps_obj", "ps_5_0", 1 << 15, 0,
                      &code[1], &err[1]);
    bool ok = true;
    for (int i = 0; i < 2; ++i) {
        if (FAILED(hr[i]) || !code[i]) {
            logf("mask: the objects' shader %d failed to compile (0x%08lx): %s", i, hr[i],
                 err[i] ? (const char *)err[i]->GetBufferPointer() : "");
            ok = false;
        }
        if (err[i]) err[i]->Release();
    }
    const D3D11_INPUT_ELEMENT_DESC el[3] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    if (ok)
        ok = SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreateVertexShader)(
                 g_dev, code[0]->GetBufferPointer(), code[0]->GetBufferSize(), nullptr, (void **)&g_mkObjVS)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, (void **)&g_mkObjPS)) &&
             SUCCEEDED(ORIG(PFN_CreateIL, g_dev, VT_Dev_CreateInputLayout)(
                 g_dev, el, 3, code[0]->GetBufferPointer(), code[0]->GetBufferSize(), &g_mkObjIL));
    for (ID3DBlob *b : code)
        if (b) b->Release();
    if (!ok) return false;
    D3D11_BUFFER_DESC vd = {};
    vd.ByteWidth = MK_OBJS * 6 * 24, vd.Usage = D3D11_USAGE_DYNAMIC, vd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    return SUCCEEDED(ORIG(PFN_CreateBuffer, g_dev, VT_Dev_CreateBuffer)(g_dev, &vd, nullptr, &g_mkObjVB));
}

void maskObject(ID3D11DeviceContext *c) {
    if (g_maskOutRange <= 0 || (void *)c != (void *)g_imm || !g_camInMain || g_camPassEye != 0) return;
    if (g_mechSeated && !g_mechSeat.outside) return;
    float to[16], prev[16];
    if (!rpObjClip(c, to, prev)) return;
    if (g_mkObjFrame != g_frame) { // the frame's first: the camera's own way from the last frame to this one
        if (g_dbg && g_mkObjFrame != ~0u && g_frame % 200 < 2 && g_mkSeen)
            logf("mask: from outside - %u rigid objects in a frame, %u of them moving (the one that stood least "
                 "still: %.5f; the one that moved least: %.5f; moved is above %.5f)",
                 g_mkSeen, g_mkMoved, g_mkStoodMax, g_mkMovedMin, MK_OBJ_MOVED);
        g_mkObjFrame = g_frame, g_mkObjN = 0;
        g_mkSeen = g_mkMoved = 0, g_mkStoodMax = 0, g_mkMovedMin = 1e9;
        g_mkObjOk = false;
        if (g_mkObjState == 0) {
            g_mkObjState = mkObjCreate() ? 1 : -1;
            if (g_mkObjState != 1) logf("mask: no shaders for what moves - from outside, what is near stays");
        }
    }
    if (!g_mkObjOk && g_mkKFrame != g_frame && g_mkWPass[0] == g_frame * 2) {
        // (Once the pass's own matrix is there - some draws of the pass come before it, and are not looked at.
        // The last frame's matrix the game hands an object is of the camera's pass before this one: the left
        // eye's of the frame before where the right eye is made of the left eye's draws, else the right eye's.)
        g_mkKFrame = g_frame;
        McM4 inv;
        g_mkObjOk = g_mkWPass[1] == (g_frame - 1) * 2 + (g_rpLive ? 0u : 1u) && mcM4InvView(g_mkW[0], &inv);
        if (g_mkObjOk) g_mkK = mcM4Mul(mcM4OfFloats(g_mkW[1]), inv);
    }
    if (!g_mkObjOk || !(to[15] > g_near)) return; // (not known; or at the camera, behind it, or no rigid object's)
    const double r = mcObjMoved(g_mkK, to, prev);
    ++g_mkSeen;
    if (!(r > MK_OBJ_MOVED)) {
        if (r > g_mkStoodMax) g_mkStoodMax = r;
        return;
    }
    ++g_mkMoved;
    if (r < g_mkMovedMin) g_mkMovedMin = r;
    if (g_mkObjN >= MK_OBJS) return;
    // (the right eye's: by the step from the left eye's where that is known - else the left eye's own, 6 cm off,
    // which is little against the disc about it)
    const float *kc = g_rpLive ? rpKc() : nullptr;
    float (*o)[4] = g_mkObj[g_mkObjN++];
    o[0][0] = to[3], o[0][1] = to[7], o[0][2] = to[11], o[0][3] = to[15];
    for (int i = 0; i < 4; ++i)
        o[1][i] = kc ? kc[i * 4] * o[0][0] + kc[i * 4 + 1] * o[0][1] + kc[i * 4 + 2] * o[0][2] + kc[i * 4 + 3] * o[0][3]
                     : o[0][i];
}

static ID3D11Texture2D *g_mkZ[2];             // the depth buffer of each eye's pass
static unsigned g_mkZFrame[2] = {~0u, ~0u};   // the frame it was looked up in
static bool g_mkReversed[2];                  // nearer is larger there

static bool mkCreate() {
    if (!g_compile || !g_dev) return false;
    ID3DBlob *code[2] = {}, *err[2] = {};
    // (each call written out: tests/test_shaders.py finds them and compiles the same text with fxc)
    HRESULT hr[2];
    hr[0] = g_compile(g_maskHlsl, sizeof(g_maskHlsl) - 1, "mask", nullptr, nullptr, "vs", "vs_5_0", 1 << 15, 0, &code[0],
                      &err[0]);
    hr[1] = g_compile(g_maskHlsl, sizeof(g_maskHlsl) - 1, "mask", nullptr, nullptr, "ps", "ps_5_0", 1 << 15, 0, &code[1],
                      &err[1]);
    bool ok = true;
    for (int i = 0; i < 2; ++i) {
        if (FAILED(hr[i]) || !code[i]) {
            logf("mask: shader %d failed to compile (0x%08lx): %s", i, hr[i],
                 err[i] ? (const char *)err[i]->GetBufferPointer() : "");
            ok = false;
        }
        if (err[i]) err[i]->Release();
    }
    if (ok)
        ok = SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreateVertexShader)(
                 g_dev, code[0]->GetBufferPointer(), code[0]->GetBufferSize(), nullptr, (void **)&g_mkVS)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, (void **)&g_mkPS));
    for (ID3DBlob *b : code)
        if (b) b->Release();
    if (!ok) return false;
    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_DEPTH_STENCIL_DESC dd = {};
    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID, rd.CullMode = D3D11_CULL_NONE, rd.DepthClipEnable = FALSE;
    D3D11_BUFFER_DESC cd = {};
    cd.ByteWidth = 32, cd.Usage = D3D11_USAGE_DYNAMIC, cd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    return SUCCEEDED(g_dev->CreateBlendState(&bd, &g_mkBlend)) &&
           SUCCEEDED(g_dev->CreateDepthStencilState(&dd, &g_mkDepth)) &&
           SUCCEEDED(g_dev->CreateRasterizerState(&rd, &g_mkRaster)) &&
           SUCCEEDED(ORIG(PFN_CreateBuffer, g_dev, VT_Dev_CreateBuffer)(g_dev, &cd, nullptr, &g_mkCB));
}

static bool mkArmCreate() {
    if (!g_compile || !g_dev) return false;
    ID3DBlob *code[2] = {}, *err[2] = {};
    HRESULT hr[2];
    hr[0] = g_compile(g_maskHlsl, sizeof(g_maskHlsl) - 1, "mask", nullptr, nullptr, "vs_arm", "vs_5_0", 1 << 15, 0,
                      &code[0], &err[0]);
    hr[1] = g_compile(g_maskHlsl, sizeof(g_maskHlsl) - 1, "mask", nullptr, nullptr, "ps_arm", "ps_5_0", 1 << 15, 0,
                      &code[1], &err[1]);
    bool ok = true;
    for (int i = 0; i < 2; ++i) {
        if (FAILED(hr[i]) || !code[i]) {
            logf("mask: the arms' shader %d failed to compile (0x%08lx): %s", i, hr[i],
                 err[i] ? (const char *)err[i]->GetBufferPointer() : "");
            ok = false;
        }
        if (err[i]) err[i]->Release();
    }
    const D3D11_INPUT_ELEMENT_DESC el[1] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    if (ok)
        ok = SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreateVertexShader)(
                 g_dev, code[0]->GetBufferPointer(), code[0]->GetBufferSize(), nullptr, (void **)&g_mkArmVS)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, (void **)&g_mkArmPS)) &&
             SUCCEEDED(ORIG(PFN_CreateIL, g_dev, VT_Dev_CreateInputLayout)(
                 g_dev, el, 1, code[0]->GetBufferPointer(), code[0]->GetBufferSize(), &g_mkArmIL));
    for (ID3DBlob *b : code)
        if (b) b->Release();
    if (!ok) return false;
    for (int rev = 0; rev < 2; ++rev) {
        D3D11_DEPTH_STENCIL_DESC dd = {};
        dd.DepthEnable = TRUE, dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        dd.DepthFunc = rev ? D3D11_COMPARISON_GREATER_EQUAL : D3D11_COMPARISON_LESS_EQUAL;
        if (FAILED(g_dev->CreateDepthStencilState(&dd, &g_mkArmDepth[rev]))) return false;
    }
    D3D11_BUFFER_DESC cd = {};
    cd.ByteWidth = 112, cd.Usage = D3D11_USAGE_DYNAMIC, cd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    return SUCCEEDED(ORIG(PFN_CreateBuffer, g_dev, VT_Dev_CreateBuffer)(g_dev, &cd, nullptr, &g_mkArmCB));
}

// a depth buffer as the arms are tested against it: made once for a texture, which is kept
static ID3D11DepthStencilView *mkDepthView(ID3D11Texture2D *tex) {
    static struct {
        ID3D11Texture2D *tex;
        ID3D11DepthStencilView *view;
    } kept[8];
    static int cnt;
    for (int i = 0; i < cnt; ++i)
        if (kept[i].tex == tex) return kept[i].view;
    D3D11_TEXTURE2D_DESC td;
    tex->GetDesc(&td);
    DXGI_FORMAT f = DXGI_FORMAT_UNKNOWN;
    switch (td.Format) {
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT:
        f = DXGI_FORMAT_D32_FLOAT;
        break;
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
        f = DXGI_FORMAT_D24_UNORM_S8_UINT;
        break;
    case DXGI_FORMAT_R32G8X24_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
        f = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
        break;
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_D16_UNORM:
        f = DXGI_FORMAT_D16_UNORM;
        break;
    default:
        break;
    }
    D3D11_DEPTH_STENCIL_VIEW_DESC d = {};
    d.Format = f, d.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    ID3D11DepthStencilView *v = nullptr;
    if (f == DXGI_FORMAT_UNKNOWN || !(td.BindFlags & D3D11_BIND_DEPTH_STENCIL) || td.SampleDesc.Count != 1 ||
        FAILED(g_dev->CreateDepthStencilView(tex, &d, &v)))
        v = nullptr;
    if (cnt < 8) {
        tex->AddRef();
        kept[cnt].tex = tex, kept[cnt].view = v;
        ++cnt;
    }
    return v;
}

// a depth buffer as a shader reads it, and an eye's texture as it is drawn into: made once for a texture, which is
// kept (so its address is not another texture's later)
struct MkView {
    ID3D11Texture2D *tex;
    ID3D11View *view;
};
static ID3D11View *mkView(ID3D11Texture2D *tex, bool depth) {
    static MkView kept[2][8];
    static int n[2];
    MkView *k = kept[depth ? 1 : 0];
    int &cnt = n[depth ? 1 : 0];
    for (int i = 0; i < cnt; ++i)
        if (k[i].tex == tex) return k[i].view;
    D3D11_TEXTURE2D_DESC td;
    tex->GetDesc(&td);
    ID3D11View *v = nullptr;
    if (depth) {
        DXGI_FORMAT f = DXGI_FORMAT_UNKNOWN;
        switch (td.Format) {
        case DXGI_FORMAT_R32_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT:
            f = DXGI_FORMAT_R32_FLOAT;
            break;
        case DXGI_FORMAT_R24G8_TYPELESS:
        case DXGI_FORMAT_D24_UNORM_S8_UINT:
            f = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            break;
        case DXGI_FORMAT_R32G8X24_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
            f = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
            break;
        case DXGI_FORMAT_R16_TYPELESS:
        case DXGI_FORMAT_D16_UNORM:
            f = DXGI_FORMAT_R16_UNORM;
            break;
        default:
            break;
        }
        D3D11_SHADER_RESOURCE_VIEW_DESC d = {};
        d.Format = f, d.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, d.Texture2D.MipLevels = 1;
        ID3D11ShaderResourceView *s = nullptr;
        if (f != DXGI_FORMAT_UNKNOWN && (td.BindFlags & D3D11_BIND_SHADER_RESOURCE) && td.SampleDesc.Count == 1 &&
            SUCCEEDED(g_dev->CreateShaderResourceView(tex, &d, &s)))
            v = s;
        logf("mask: the pass's depth buffer is %ux%u, format %d, bind 0x%x - %s", td.Width, td.Height, (int)td.Format,
             td.BindFlags, v ? "read for the cockpit's mask" : "not readable: no mask, the cockpit turns with the world");
    } else {
        ID3D11RenderTargetView *r = nullptr;
        if ((td.BindFlags & D3D11_BIND_RENDER_TARGET) && SUCCEEDED(g_dev->CreateRenderTargetView(tex, nullptr, &r)))
            v = r;
        if (!v) logf("mask: no view to draw into an eye's texture (format %d, bind 0x%x)", (int)td.Format, td.BindFlags);
    }
    if (cnt < 8) {
        tex->AddRef();
        k[cnt++] = {tex, v};
    }
    return v;
}

float maskRange() { return g_cockpitRange * max(1.0f, g_vr.cockpitScale / 1.9f); }

static const float MK_MOVE_PX = 3.0f; // the renderer's motion: this far off the camera's own step is moved (pixels
                                      // of a picture 2576 wide)
// The same for what the thread carries on: a thing just above goes on by next to nothing, so less will do - and
// a slow thing is carried on too.
static const float MK_CARRY_PX = 1.0f;
// ... and it goes this fast in the world, metres a second, across the view: above what the wind does to a tree's
// boughs (a third of a metre a second, measured by the pixels they went right before the camera), below a mech
// walking or a turning torso's arm
static const float MK_CARRY_MPS = 0.75f;
// (The plants near the ground sway faster than the boughs: up to somewhat under a metre a second, seen with
// [vr] world_move=2 on 2026-12-03 - none above one.) From this speed on a thing's whole way is carried on, and
// between the two a growing share of it
static const float MK_CARRY_FULL_MPS = 1.5f;
static unsigned g_mkNoteFrame[2] = {~0u, ~0u}; // the frame a draw of the cockpit told the depth buffer in

// The depth a view was last cleared to (draws.cpp). In the views from outside the game binds two depth buffers as
// large as the picture in the main camera's pass, and the first is not the scene's: it is cleared to 1 - the
// nearest there is where nearer is larger - and stays so. The scene's is cleared to 0.
struct MkCleared {
    ID3D11DepthStencilView *dsv;
    float depth;
};
static MkCleared g_mkCleared[8];
static unsigned g_mkClearedN;
void maskCleared(ID3D11DeviceContext *c, ID3D11DepthStencilView *dsv, float depth) {
    if (!g_maskOn || !dsv || (void *)c != (void *)g_imm) return;
    for (MkCleared &x : g_mkCleared)
        if (x.dsv == dsv) {
            x.depth = depth;
            return;
        }
    g_mkCleared[g_mkClearedN++ % 8] = {dsv, depth};
}
void maskTarget(ID3D11DeviceContext *c, ID3D11DepthStencilView *dsv) {
    const int e = g_camPassEye;
    if (!g_maskOn || !dsv || !g_camInMain || e < 0 || e > 1 || (void *)c != (void *)g_imm || g_mkZFrame[e] == g_frame)
        return;
    // (a view's texture and size: looked up once for a view)
    struct Seen {
        ID3D11DepthStencilView *dsv;
        ID3D11Texture2D *tex;
        UINT w, h;
    };
    static Seen seen[8];
    static unsigned n;
    const Seen *s = nullptr;
    for (const Seen &x : seen)
        if (x.dsv == dsv) s = &x;
    if (!s) {
        Seen &x = seen[n++ % 8];
        if (x.tex) x.tex->Release();
        x = {dsv, nullptr, 0, 0};
        ID3D11Resource *res = nullptr;
        dsv->GetResource(&res);
        if (res) {
            res->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&x.tex);
            res->Release();
        }
        if (x.tex) {
            D3D11_TEXTURE2D_DESC d;
            x.tex->GetDesc(&d);
            x.w = d.Width, x.h = d.Height;
        }
        s = &x;
    }
    if (!s->tex || !g_eyeTexW || s->w != g_eyeTexW || s->h != g_eyeTexH) return;
    for (const MkCleared &x : g_mkCleared)
        if (x.dsv == dsv && x.depth > 0.5f) return; // (not the scene's)
    if (g_mkZ[e]) g_mkZ[e]->Release();
    g_mkZ[e] = s->tex;
    g_mkZ[e]->AddRef();
    g_mkZFrame[e] = g_frame;
    g_mkReversed[e] = true; // (as the game has it; a draw of the cockpit tells for certain, maskNote)
}

void maskNote(ID3D11DeviceContext *c) {
    const int e = g_camPassEye;
    if (!g_maskOn || !g_camInMain || e < 0 || e > 1 || (void *)c != (void *)g_imm || g_mkNoteFrame[e] == g_frame)
        return;
    g_mkNoteFrame[e] = g_frame; // (once a pass, found or not)
    g_mkZFrame[e] = g_frame;
    ID3D11DepthStencilView *dsv = nullptr;
    c->OMGetRenderTargets(0, nullptr, &dsv);
    if (!dsv) return;
    ID3D11Resource *res = nullptr;
    dsv->GetResource(&res);
    dsv->Release();
    ID3D11Texture2D *t = nullptr;
    if (res) {
        res->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&t);
        res->Release();
    }
    if (g_mkZ[e]) g_mkZ[e]->Release();
    g_mkZ[e] = t;
    // the way the game's own state compares, when it tells (else: nearer is larger, as the game has it)
    ID3D11DepthStencilState *ds = nullptr;
    UINT ref = 0;
    c->OMGetDepthStencilState(&ds, &ref);
    g_mkReversed[e] = true;
    if (ds) {
        D3D11_DEPTH_STENCIL_DESC dd;
        ds->GetDesc(&dd);
        if (dd.DepthEnable && (dd.DepthFunc == D3D11_COMPARISON_LESS || dd.DepthFunc == D3D11_COMPARISON_LESS_EQUAL))
            g_mkReversed[e] = false;
        ds->Release();
    }
}

// [debug] level=1, every 600 frames for the left eye: how much of the mask is the cockpit, the arms, the world
// (the mask read back - the graphics card is waited for)
static void mkTell(ID3D11DeviceContext *c, int e) {
    if (!g_dbg || e != 0 || g_frame % 600 != 300 || !g_maskZ[0]) return;
    D3D11_TEXTURE2D_DESC d;
    g_maskZ[0]->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING, d.BindFlags = 0, d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D *st = nullptr;
    if (FAILED(g_dev->CreateTexture2D(&d, nullptr, &st)) || !st) return;
    c->CopyResource(st, g_maskZ[0]);
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ORIG(PFN_Map, c, VT_Ctx_Map)(c, st, 0, D3D11_MAP_READ, 0, &m))) {
        unsigned n = 0, ck = 0, armL = 0, armR = 0, nearW = 0;
        const unsigned lo = (unsigned)(0.95f * 65535), l1 = (unsigned)((MASK_ARM_R - 0.002f) * 65535),
                       hi = (unsigned)((MASK_ARM_R + MASK_ARM_SPAN + 0.002f) * 65535);
        for (UINT y = 0; y < d.Height; y += 4) {
            const uint16_t *row = (const uint16_t *)((const uint8_t *)m.pData + (size_t)y * m.RowPitch);
            for (UINT x = 0; x < d.Width; x += 4) {
                const unsigned v = row[x];
                ++n;
                if (v > hi)
                    ++ck;
                else if (v >= l1)
                    ++armR;
                else if (v >= lo)
                    ++armL;
                else if (v > (unsigned)(0.45f * 65535))
                    ++nearW;
            }
        }
        ORIG(PFN_Unmap, c, VT_Ctx_Unmap)(c, st, 0);
        const double k = n ? 100.0 / n : 0;
        logf("mask: frame %u, the left eye's %u x %u: the cockpit %.1f %%, the left arm %.2f %%, the right arm "
             "%.2f %%, the world nearer than %.0f m %.1f %%",
             g_frame, d.Width, d.Height, ck * k, armL * k, armR * k, 2 * MASK_NEAR, nearW * k);
    }
    st->Release();
}

// mw4hook's interface: the renderer's motion for an eye's picture, and the step back for what stands
struct MkMove {
    ID3D11ShaderResourceView *srv;
    UINT w, h;      // the motion's size
    float back[16]; // this frame's clip space -> the last frame's
    float world[16]; // this frame's clip space -> the world
    float dt;        // seconds since the frame before
};
static ID3D11PixelShader *g_mkMovePS;
static ID3D11PixelShader *g_mkMvPS; // (null: what moves is not carried on - it stays, from outside)
static ID3D11Buffer *g_mkMoveCB;
static int g_mkMoveState;
static bool mkMoveCreate() {
    if (!g_compile || !g_dev) return false;
    ID3DBlob *code = nullptr, *err = nullptr;
    HRESULT hr = g_compile(g_maskHlsl, sizeof(g_maskHlsl) - 1, "mask", nullptr, nullptr, "ps_move", "ps_5_0", 1 << 15,
                           0, &code, &err);
    if (FAILED(hr) || !code)
        logf("mask: the motion's shader failed to compile (0x%08lx): %s", hr,
             err ? (const char *)err->GetBufferPointer() : "");
    if (err) err->Release();
    if (FAILED(hr) || !code) return false;
    bool ok = SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
        g_dev, code->GetBufferPointer(), code->GetBufferSize(), nullptr, (void **)&g_mkMovePS));
    code->Release();
    code = nullptr, err = nullptr;
    hr = g_compile(g_maskHlsl, sizeof(g_maskHlsl) - 1, "mask", nullptr, nullptr, "ps_mv", "ps_5_0", 1 << 15, 0, &code,
                   &err);
    if (FAILED(hr) || !code)
        logf("mask: the shader for what moves, carried on, failed to compile (0x%08lx): %s", hr,
             err ? (const char *)err->GetBufferPointer() : "");
    if (err) err->Release();
    if (SUCCEEDED(hr) && code) {
        if (FAILED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                g_dev, code->GetBufferPointer(), code->GetBufferSize(), nullptr, (void **)&g_mkMvPS)))
            g_mkMvPS = nullptr;
        code->Release();
    }
    D3D11_BUFFER_DESC cd = {};
    cd.ByteWidth = 176, cd.Usage = D3D11_USAGE_DYNAMIC, cd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    return ok && SUCCEEDED(ORIG(PFN_CreateBuffer, g_dev, VT_Dev_CreateBuffer)(g_dev, &cd, nullptr, &g_mkMoveCB));
}

// The mask of an eye's picture, W x H, from that eye's depth buffer (g_mkZ). nearD: the near plane's distance;
// seated: the camera sits in the mech; zvGiven: the depth buffer as a shader reads it, dsvGiven: as the arms are
// tested against it (null: a view of our own)
static void mkWrite(ID3D11DeviceContext *c, int e, bool twin, UINT W, UINT H, float nearD, bool seated,
                    ID3D11ShaderResourceView *zvGiven, ID3D11DepthStencilView *dsvGiven, const MkMove *mv) {
    if (!g_maskOn || e < 0 || e > 1 || !W || !H || nearD <= 0 || g_cockpitRange <= 0) return;
    // (replay.cpp: the right eye is made of the left eye's draws, its depth is in the twin of the left eye's)
    const int from = twin ? 0 : e;
    if (g_mkZFrame[from] != g_frame || !g_mkZ[from]) return;
    ID3D11Texture2D *z = twin ? rpTwinOf(g_mkZ[from]) : g_mkZ[from];
    if (!z) return;
    if (g_mkState == 0) {
        g_mkState = mkCreate() ? 1 : -1;
        if (g_mkState != 1) logf("mask: no shaders - no mask, the cockpit turns with the world");
    }
    if (g_mkState != 1) return;
    ID3D11ShaderResourceView *zv = zvGiven ? zvGiven : (ID3D11ShaderResourceView *)mkView(z, true);
    D3D11_TEXTURE2D_DESC want = {}, have = {};
    want.Width = W, want.Height = H;
    if (g_maskZ[e]) g_maskZ[e]->GetDesc(&have);
    if (!g_maskZ[e] || have.Width != want.Width || have.Height != want.Height) {
        // (the old one stays: its view is kept, and its address must not become another texture's)
        D3D11_TEXTURE2D_DESC d = {};
        d.Width = want.Width, d.Height = want.Height, d.MipLevels = 1, d.ArraySize = 1;
        d.Format = DXGI_FORMAT_R16_UNORM, d.SampleDesc.Count = 1;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        g_maskZ[e] = nullptr;
        if (FAILED(g_dev->CreateTexture2D(&d, nullptr, &g_maskZ[e]))) g_maskZ[e] = nullptr;
    }
    if (!g_maskZ[e]) return;
    ID3D11RenderTargetView *rt = (ID3D11RenderTargetView *)mkView(g_maskZ[e], false);
    if (!zv || !rt) return;
    D3D11_TEXTURE2D_DESC zd, ed = want;
    z->GetDesc(&zd);
    // the cockpit's range in the depth buffer: n / distance where nearer is larger, 1 - n / distance where not (the
    // far plane is far away). A large cockpit reaches further than the range its near parts are told by (draws.cpp).
    // (our own cockpit lies at 0.92 of the depth range and nearer, mw5.cpp; the world reaches 0.8 only nearer than
    // the near plane)
    // From outside the mech (a mission's intro, the views from outside) nothing is the cockpit - but the mech the
    // camera goes about stays like one, where that is asked for (g_maskOutRange).
    if (mv && g_mkMoveState == 0) {
        g_mkMoveState = mkMoveCreate() ? 1 : -1;
        logf(g_mkMoveState == 1 ? "mask: what moves is told by the renderer's motion"
                                : "mask: no shader for the renderer's motion - from outside the world is turned only");
    }
    if (g_mkMoveState != 1) mv = nullptr;
    // What moves is carried on by the thread where it has textures for that (g_maskCarry) - from the seat too.
    // Else, from outside, it stays as it was drawn: the mask says cockpit there.
    const bool carry = mv && g_maskCarry && g_mkMvPS;
    const MkMove *stay = mv && !seated && !carry ? mv : nullptr;
    if (seated && !carry) mv = nullptr;
    const bool moves = !seated && (mv || maskMoveKnown());
    const float nd = !seated ? (!moves && g_maskOutRange > nearD ? nearD / g_maskOutRange : 2.0f)
                             : mw5Active() ? 0.8f : nearD / maskRange();
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ORIG(PFN_Map, c, VT_Ctx_Map)(c, g_mkCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
    const float k[8] = {nd, g_mkReversed[from] ? 1.0f : 0.0f, (float)zd.Width / (float)ed.Width,
                        (float)zd.Height / (float)ed.Height, nearD / MASK_NEAR, 0, 0, 0};
    memcpy(m.pData, k, sizeof k);
    ORIG(PFN_Unmap, c, VT_Ctx_Unmap)(c, g_mkCB, 0);

    // what is bound now
    ID3D11RenderTargetView *oRT[8] = {};
    ID3D11DepthStencilView *oDSV = nullptr;
    ID3D11BlendState *oBlend = nullptr;
    ID3D11DepthStencilState *oDS = nullptr;
    ID3D11RasterizerState *oRS = nullptr;
    ID3D11InputLayout *oIL = nullptr;
    ID3D11VertexShader *oVS = nullptr;
    ID3D11PixelShader *oPS = nullptr;
    ID3D11GeometryShader *oGS = nullptr;
    ID3D11HullShader *oHS = nullptr;
    ID3D11DomainShader *oDom = nullptr;
    ID3D11ShaderResourceView *oSRV = nullptr;
    ID3D11Buffer *oCB = nullptr, *oVCB = nullptr, *oVB = nullptr, *oIB = nullptr;
    UINT oStride = 0, oOff = 0, oIOff = 0;
    DXGI_FORMAT oIFmt = DXGI_FORMAT_UNKNOWN;
    D3D11_PRIMITIVE_TOPOLOGY oTopo;
    D3D11_VIEWPORT oVP[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT oVPN = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE, oMask = 0, oRef = 0;
    float oFactor[4];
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
    c->PSGetShaderResources(0, 1, &oSRV);
    c->PSGetConstantBuffers(0, 1, &oCB);
    c->VSGetConstantBuffers(1, 1, &oVCB);
    c->IAGetVertexBuffers(0, 1, &oVB, &oStride, &oOff);
    c->IAGetIndexBuffer(&oIB, &oIFmt, &oIOff);

    const float one[4] = {1, 1, 1, 1};
    const D3D11_VIEWPORT vp = {0, 0, (float)ed.Width, (float)ed.Height, 0, 1};
    // (the depth buffer must not be bound while it is read)
    ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 1, &rt, nullptr);
    ORIG(MkPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, 1, &vp);
    c->IASetInputLayout(nullptr);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, g_mkVS, nullptr, 0);
    ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_mkPS, nullptr, 0);
    c->GSSetShader(nullptr, nullptr, 0);
    c->HSSetShader(nullptr, nullptr, 0);
    c->DSSetShader(nullptr, nullptr, 0);
    c->OMSetBlendState(g_mkBlend, one, 0xffffffff);
    c->OMSetDepthStencilState(g_mkDepth, 0);
    c->RSSetState(g_mkRaster);
    c->PSSetShaderResources(0, 1, &zv);
    ORIG(PFN_SetCB, c, VT_Ctx_PSSetConstantBuffers)(c, 0, 1, &g_mkCB);
    crDraw3(c, 0);

    // What moves, from outside the mech, by the renderer's motion (mw4hook's interface)
    D3D11_MAPPED_SUBRESOURCE mm;
    if (stay && SUCCEEDED(ORIG(PFN_Map, c, VT_Ctx_Map)(c, g_mkMoveCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &mm))) {
        float v[24] = {};
        memcpy(v, mv->back, sizeof mv->back);
        v[16] = (float)mv->w / (float)ed.Width, v[17] = (float)mv->h / (float)ed.Height;
        v[18] = 1.0f / (float)ed.Width, v[19] = 1.0f / (float)ed.Height;
        v[20] = MK_MOVE_PX * (float)ed.Width / 2576.0f;
        memcpy(mm.pData, v, sizeof v);
        ORIG(PFN_Unmap, c, VT_Ctx_Unmap)(c, g_mkMoveCB, 0);
        ID3D11ShaderResourceView *none = nullptr;
        ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_mkMovePS, nullptr, 0);
        c->PSSetShaderResources(1, 1, &mv->srv);
        ORIG(PFN_SetCB, c, VT_Ctx_PSSetConstantBuffers)(c, 2, 1, &g_mkMoveCB);
        crDraw3(c, 0);
        c->PSSetShaderResources(1, 1, &none);
        g_mkApiMoveFrame = g_frame;
    }

    // What moves, from outside the mech: a disc about each such object, where the picture is at its distance.
    D3D11_MAPPED_SUBRESOURCE om;
    if (moves && g_mkObjN && g_P00 > 0 && g_P11 > 0 &&
        SUCCEEDED(ORIG(PFN_Map, c, VT_Ctx_Map)(c, g_mkObjVB, 0, D3D11_MAP_WRITE_DISCARD, 0, &om))) {
        float *v = (float *)om.pData;
        UINT nv = 0;
        for (int i = 0; i < g_mkObjN; ++i) {
            const float *o = g_mkObj[i][e];
            const float w = o[3];
            if (!(w > g_near)) continue;
            const float cx = o[0] / w, cy = o[1] / w, rx = MK_OBJ_R * g_P00 / w, ry = MK_OBJ_R * g_P11 / w;
            const float lo = g_near / (w + MK_OBJ_R), hi = w - MK_OBJ_R > g_near ? g_near / (w - MK_OBJ_R) : 2.0f;
            static const float q[6][2] = {{-1, -1}, {-1, 1}, {1, -1}, {1, -1}, {-1, 1}, {1, 1}};
            for (const float *p : q) {
                v[0] = cx + p[0] * rx, v[1] = cy + p[1] * ry, v[2] = p[0], v[3] = p[1], v[4] = lo, v[5] = hi;
                v += 6;
            }
            nv += 6;
        }
        ORIG(PFN_Unmap, c, VT_Ctx_Unmap)(c, g_mkObjVB, 0);
        if (nv) {
            UINT stride = 24, off = 0;
            c->IASetInputLayout(g_mkObjIL);
            c->IASetVertexBuffers(0, 1, &g_mkObjVB, &stride, &off);
            ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, g_mkObjVS, nullptr, 0);
            ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_mkObjPS, nullptr, 0);
            crDrawN(c, nv, 0);
        }
    }

    // The mech's arms, drawn in this frame for this eye: once more, as the cockpit. Tested against the pass's depth
    // buffer where it is as large as the mask (what the world drew before an arm stays the world).
    // (mw4hook's interface: no hook sits in Direct3D's draw, it is called as it is)
    if (seated && mw5Active() && g_armsOn && g_armN && g_m5ArmFrame[e] == g_frame && (g_m5LateDraw || g_apiMode)) {
        if (g_mkArmState == 0) {
            g_mkArmState = mkArmCreate() ? 1 : -1;
            if (g_mkArmState != 1) logf("mask: no shaders for the mech's arms - they turn with the world");
        }
        D3D11_MAPPED_SUBRESOURCE am;
        if (g_mkArmState == 1 &&
            SUCCEEDED(ORIG(PFN_Map, c, VT_Ctx_Map)(c, g_mkArmCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &am))) {
            float a[28] = {};
            memcpy(a, g_m5ArmM[e], 12 * sizeof(float));
            a[15] = 1;
            a[20] = 1, a[21] = MASK_ARM_SPAN;
            a[24] = g_m5ArmOff[e][0], a[25] = g_m5ArmOff[e][1];
            memcpy(a + 16, g_m5ArmM[e] + 12, 4 * sizeof(float));
            memcpy(am.pData, a, sizeof a);
            ORIG(PFN_Unmap, c, VT_Ctx_Unmap)(c, g_mkArmCB, 0);
            const bool rev = a[19] > 0;
            ID3D11ShaderResourceView *none = nullptr;
            c->PSSetShaderResources(0, 1, &none); // (the depth buffer is tested against now)
            ID3D11DepthStencilView *dv =
                zd.Width != ed.Width || zd.Height != ed.Height ? nullptr : dsvGiven ? dsvGiven : mkDepthView(z);
            ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 1, &rt, dv);
            c->OMSetDepthStencilState(dv ? g_mkArmDepth[rev ? 1 : 0] : g_mkDepth, 0);
            c->IASetInputLayout(g_mkArmIL);
            ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, g_mkArmVS, nullptr, 0);
            ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_mkArmPS, nullptr, 0);
            ORIG(PFN_SetCB, c, VT_Ctx_VSSetConstantBuffers)(c, 1, 1, &g_mkArmCB);
            float base[12];
            memcpy(base, a, sizeof base);
            int shifted = 0;
            for (int i = 0; i < g_armN; ++i) {
                const ArmPart &p = g_arm[i];
                const int how = p.swing * 3 + p.turn;
                if (how != shifted) { // (an arm ahead of or behind its place and turned, as mw5.cpp drew it)
                    shifted = how;
                    float place[12];
                    armsPlace(p.swing, p.turn, g_m5ArmSw[e], place);
                    mcMul34(base, place, a);
                    a[20] = p.swing > 0 ? MASK_ARM_R : p.swing < 0 ? MASK_ARM_L : 1.0f;
                    if (FAILED(ORIG(PFN_Map, c, VT_Ctx_Map)(c, g_mkArmCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &am))) break;
                    memcpy(am.pData, a, sizeof a);
                    ORIG(PFN_Unmap, c, VT_Ctx_Unmap)(c, g_mkArmCB, 0);
                }
                UINT stride = 32, off = 0;
                c->IASetVertexBuffers(0, 1, &p.vb, &stride, &off);
                c->IASetIndexBuffer(p.ib, DXGI_FORMAT_R32_UINT, 0);
                if (g_m5LateDraw)
                    g_m5LateDraw(c, p.nIdx, 0, 0);
                else
                    c->DrawIndexed(p.nIdx, 0, 0);
            }
        }
    }

    // What moves, for the thread to carry on: its own way, into a picture half as large (mask.h, g_maskMv). Last:
    // it reads the mask made above.
    if (carry) {
        static ID3D11Texture2D *mkOf[2];           // the mask its view is of
        static ID3D11ShaderResourceView *mkSrv[2];
        if (mkOf[e] != g_maskZ[e]) {
            mkOf[e] = g_maskZ[e], mkSrv[e] = nullptr; // (a mask of another size: the old one and its view stay)
            if (FAILED(g_dev->CreateShaderResourceView(g_maskZ[e], nullptr, &mkSrv[e]))) mkSrv[e] = nullptr;
        }
        D3D11_TEXTURE2D_DESC hd = {};
        if (g_maskMv[e]) g_maskMv[e]->GetDesc(&hd);
        const UINT hw = max(1u, ed.Width / 2), hh = max(1u, ed.Height / 2);
        if (!g_maskMv[e] || hd.Width != hw || hd.Height != hh) {
            D3D11_TEXTURE2D_DESC d = {};
            d.Width = hw, d.Height = hh, d.MipLevels = 1, d.ArraySize = 1;
            d.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, d.SampleDesc.Count = 1;
            d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            g_maskMv[e] = nullptr;
            if (FAILED(g_dev->CreateTexture2D(&d, nullptr, &g_maskMv[e]))) g_maskMv[e] = nullptr;
        }
        ID3D11RenderTargetView *hrt = g_maskMv[e] ? (ID3D11RenderTargetView *)mkView(g_maskMv[e], false) : nullptr;
        D3D11_MAPPED_SUBRESOURCE cm;
        if (hrt && mkSrv[e] && SUCCEEDED(ORIG(PFN_Map, c, VT_Ctx_Map)(c, g_mkMoveCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &cm))) {
            float v[44] = {};
            v[40] = g_maskMvSlow ? 1.0f : 0.0f;
            memcpy(v, mv->back, sizeof mv->back);
            memcpy(v + 24, mv->world, sizeof mv->world);
            v[22] = MK_CARRY_MPS * mv->dt, v[23] = MK_CARRY_FULL_MPS * mv->dt;
            v[16] = (float)mv->w / (float)ed.Width, v[17] = (float)mv->h / (float)ed.Height;
            v[18] = 1.0f / (float)ed.Width, v[19] = 1.0f / (float)ed.Height;
            v[20] = MK_MOVE_PX * (float)ed.Width / 2576.0f, v[21] = MK_CARRY_PX * (float)ed.Width / 2576.0f;
            memcpy(cm.pData, v, sizeof v);
            ORIG(PFN_Unmap, c, VT_Ctx_Unmap)(c, g_mkMoveCB, 0);
            const D3D11_VIEWPORT hvp = {0, 0, (float)hw, (float)hh, 0, 1};
            ID3D11ShaderResourceView *none = nullptr;
            ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 1, &hrt, nullptr); // (the mask is read now)
            ORIG(MkPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, 1, &hvp);
            c->IASetInputLayout(nullptr);
            c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, g_mkVS, nullptr, 0);
            ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_mkMvPS, nullptr, 0);
            c->OMSetBlendState(g_mkBlend, one, 0xffffffff);
            c->OMSetDepthStencilState(g_mkDepth, 0);
            c->RSSetState(g_mkRaster);
            c->PSSetShaderResources(0, 1, &zv);
            c->PSSetShaderResources(1, 1, &mv->srv);
            c->PSSetShaderResources(2, 1, &mkSrv[e]);
            ORIG(PFN_SetCB, c, VT_Ctx_PSSetConstantBuffers)(c, 0, 1, &g_mkCB);
            ORIG(PFN_SetCB, c, VT_Ctx_PSSetConstantBuffers)(c, 2, 1, &g_mkMoveCB);
            crDraw3(c, 0);
            c->PSSetShaderResources(1, 1, &none);
            c->PSSetShaderResources(2, 1, &none);
            g_maskMvFrame[e] = g_frame;
            g_mkApiMoveFrame = g_frame;
        }
    }

    // back
    c->IASetVertexBuffers(0, 1, &oVB, &oStride, &oOff);
    c->IASetIndexBuffer(oIB, oIFmt, oIOff);
    ORIG(PFN_SetCB, c, VT_Ctx_VSSetConstantBuffers)(c, 1, 1, &oVCB);
    c->PSSetShaderResources(0, 1, &oSRV);
    ORIG(PFN_SetCB, c, VT_Ctx_PSSetConstantBuffers)(c, 0, 1, &oCB);
    ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 8, oRT, oDSV);
    if (oVPN) ORIG(MkPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, oVPN, oVP);
    ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, oVS, nullptr, 0);
    ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, oPS, nullptr, 0);
    c->GSSetShader(oGS, nullptr, 0);
    c->HSSetShader(oHS, nullptr, 0);
    c->DSSetShader(oDom, nullptr, 0);
    c->OMSetBlendState(oBlend, oFactor, oMask);
    c->OMSetDepthStencilState(oDS, oRef);
    c->RSSetState(oRS);
    c->IASetInputLayout(oIL);
    c->IASetPrimitiveTopology(oTopo);
    for (ID3D11RenderTargetView *v : oRT)
        if (v) v->Release();
    IUnknown *rel[] = {oDSV, oBlend, oDS, oRS, oIL, oVS, oPS, oGS, oHS, oDom, oSRV, oCB, oVCB, oVB, oIB};
    for (IUnknown *u : rel)
        if (u) u->Release();
    g_maskFrame[e] = g_frame;
    mkTell(c, e);
}

void maskWrite(ID3D11DeviceContext *c, int e, bool twin, ID3D11Texture2D *eyeTex) {
    if (!g_maskOn || !eyeTex) return;
    D3D11_TEXTURE2D_DESC d;
    eyeTex->GetDesc(&d);
    mkWrite(c, e, twin, d.Width, d.Height, g_near, g_mechSeated && !g_mechSeat.outside, nullptr, nullptr, nullptr);
}

void maskWriteApi(ID3D11DeviceContext *c, int e, ID3D11Texture2D *depth, ID3D11ShaderResourceView *depthSrv,
                  ID3D11DepthStencilView *depthDsv, bool reversed, float nearD, bool seated, UINT w, UINT h,
                  ID3D11Texture2D *motion, const float *worldToClip) {
    if (!g_maskOn || e < 0 || e > 1 || !depth) return;
    // the renderer's motion, and the step from this frame's picture back to the last frame's for what stands
    static float wWas[2][16];
    static unsigned wFrame[2] = {~0u, ~0u};
    static ID3D11Texture2D *mTexOf[2]; // (each eye has a texture of its own)
    static ID3D11ShaderResourceView *mSrvOf[2];
    ID3D11Texture2D *&mTex = mTexOf[e];
    ID3D11ShaderResourceView *&mSrv = mSrvOf[e];
    MkMove mv = {}, *move = nullptr;
    McM4 inv;
    // the time since this eye's frame before, for how fast a thing goes (between a 90th and a 10th of a second)
    static LARGE_INTEGER tWas[2];
    static float dtOf[2] = {1 / 30.0f, 1 / 30.0f};
    LARGE_INTEGER tNow, tf;
    QueryPerformanceCounter(&tNow), QueryPerformanceFrequency(&tf);
    if (tWas[e].QuadPart) {
        const float dt = (float)(tNow.QuadPart - tWas[e].QuadPart) / (float)tf.QuadPart;
        dtOf[e] = dt < 1 / 90.0f ? 1 / 90.0f : dt > 0.1f ? 0.1f : dt;
    }
    tWas[e] = tNow;
    if (motion && worldToClip && wFrame[e] + 1 == g_frame && mcM4InvView(worldToClip, &inv)) {
        D3D11_TEXTURE2D_DESC md;
        motion->GetDesc(&md);
        if (mTex != motion) {
            if (mSrv) mSrv->Release();
            if (mTex) mTex->Release();
            mTex = motion, mSrv = nullptr;
            motion->AddRef();
            const bool ok = md.SampleDesc.Count == 1 && (md.BindFlags & D3D11_BIND_SHADER_RESOURCE) &&
                            SUCCEEDED(g_dev->CreateShaderResourceView(motion, nullptr, &mSrv));
            static unsigned told;
            if (told++ < 6)
                logf("mask: the renderer's motion for eye %d is %u x %u, format %d, %u slices - %s", e, md.Width,
                     md.Height, (int)md.Format, md.ArraySize, ok ? "read for what moves" : "not readable");
        }
        if (mSrv) {
            mcM4ToFloats(mcM4Mul(mcM4OfFloats(wWas[e]), inv), mv.back);
            mcM4ToFloats(inv, mv.world);
            mv.dt = dtOf[e];
            mv.srv = mSrv, mv.w = md.Width, mv.h = md.Height;
            move = &mv;
        }
    }
    if (worldToClip) memcpy(wWas[e], worldToClip, sizeof wWas[e]), wFrame[e] = g_frame;
    if (g_mkZ[e] != depth) {
        if (g_mkZ[e]) g_mkZ[e]->Release();
        g_mkZ[e] = depth;
        depth->AddRef();
    }
    g_mkZFrame[e] = g_frame;
    g_mkReversed[e] = reversed;
    mkWrite(c, e, false, w, h, nearD, seated, depthSrv, depthDsv, move);
}
