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
    float v = nd > k.x ? 1 : 0.9 * min(1, nd / q.x);
    return float4(v, v, v, v);
}
// the mech's arms into the mask: the shapes as mw5.cpp drew them, a little nearer, so that they pass the test
// against the pass's depth buffer where they are seen and fail it where the world lies before them
cbuffer A : register(b1) {
    row_major float4x4 M; // an arm's shape -> this eye's view space (x right, y up, z forward)
    float4 proj;          // P00, P11, the near plane, above 0: nearer is larger
    float4 arm;           // x: the mask's value for this arm at no distance (mask.h; 1 and more: the cockpit's);
                          // y: the span for its distance
};
struct VA { float4 p : SV_Position; float3 a : TEXCOORD0; };
VA vs_arm(float3 p : POSITION) {
    VA o;
    float3 v = mul(M, float4(p, 1)).xyz;
    float n = proj.z * 1.001;
    o.p = float4(proj.x * v.x, proj.y * v.y, proj.w > 0 ? n : v.z - n, v.z);
    o.a = float3(v.z, arm.x, arm.y);
    return o;
}
// what moves, from outside the mech: a disc about each such object's origin, where the picture is at its distance
struct VO { float4 p : SV_Position; float2 l : TEXCOORD0; float3 r : TEXCOORD1; };
VO vs_obj(float2 p : POSITION, float2 l : TEXCOORD0, float3 r : TEXCOORD1) {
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
    return float4(i.r.z, i.r.z, i.r.z, i.r.z); // (which thing: mask.h)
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
static const float MK_OBJ_R = 4.0f;          // an object's parts lie within this of its origin (the world's units)
// core.h, mcObjMoved: more than this, and it has moved. A third of a pixel: a thing just above goes on by next to
// nothing, so one that is now above and now below (they all are, a little, while the head moves) does not show.
static const double MK_OBJ_MOVED = 0.0003;
static float g_mkObj[MK_OBJS][2][4];         // the origins of what moved, in each eye's clip space
// each one's number for the thread (mask.h). MK_STAY: none - it stays as it was drawn; MK_PENDING: to be found by
// the thing next to it (mkResolve); MK_SKIP: none - it is left the world's
enum { MK_STAY = -1, MK_PENDING = -2, MK_SKIP = -3 };
static int8_t g_mkObjSlot[MK_OBJS];
static bool g_mkObjSeat[MK_OBJS];            // it was seen from the mech's seat
static unsigned g_mkResolved = ~0u;          // the frame the pending ones were looked at in
static float g_mkSlot[MASK_OBJS][4];         // each number's way since the frame before and its distance
static int g_mkSlotN;
static McM4 g_mkKinv;                        // this frame's times the last frame's inverse
static McProj g_mkProj;                      // this frame's projection
static int g_mkObjN;
static unsigned g_mkObjFrame = ~0u;          // the frame they are of
static bool g_mkObjOk;                       // ... and in it the camera's own way is known
static float g_mkW[2][16];                   // the main camera's world -> clip: this pass's, the pass's before
static unsigned g_mkWPass[2] = {~0u, ~0u};   // which passes: the frame twice, plus one for the right eye's
static McM4 g_mkK;                           // the last frame's times this frame's inverse
static unsigned g_mkKFrame = ~0u;            // the frame it was worked out in (or could not be)
static unsigned g_mkSeen, g_mkMoved;         // (told in the log: objects looked at, and found moving)
static unsigned g_mkNoWay, g_mkNoSlot;       // ... of them without a way to go by, and without a number left
static unsigned g_mkFrames, g_mkFramesOk;    // ... frames with rigid objects, and with the camera's step known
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

bool maskMoveKnown() { return g_mkObjFrame == g_frame && g_mkObjOk && g_mkObjState == 1; }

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
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0}};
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
    vd.ByteWidth = MK_OBJS * 6 * 28, vd.Usage = D3D11_USAGE_DYNAMIC, vd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    return SUCCEEDED(ORIG(PFN_CreateBuffer, g_dev, VT_Dev_CreateBuffer)(g_dev, &vd, nullptr, &g_mkObjVB));
}

// The things without a way of their own take the number of the nearest thing that has one, 8 units away at most
// (a part of the same mech). None there: from outside the thing stays as it was drawn; from the seat that would
// make it the cockpit's - it would not turn with the world as the mech turns - so it is left the world's.
static void mkResolve() {
    if (g_mkResolved == g_frame) return;
    g_mkResolved = g_frame;
    for (int i = 0; i < g_mkObjN; ++i) {
        if (g_mkObjSlot[i] != MK_PENDING) continue;
        const float *a = g_mkObj[i][0];
        int best = g_mkObjSeat[i] ? MK_SKIP : MK_STAY;
        float bestD = 64.0f;
        for (int j = 0; j < g_mkObjN; ++j) {
            if (g_mkObjSlot[j] < 0) continue;
            const float *b = g_mkObj[j][0];
            // (clip space: x and y over the projection's scales are the view's, w the distance)
            const float d[3] = {(a[0] - b[0]) / g_P00, (a[1] - b[1]) / g_P11, a[3] - b[3]};
            const float dd = mcDot3(d, d);
            if (dd < bestD) best = g_mkObjSlot[j], bestD = dd;
        }
        g_mkObjSlot[i] = (int8_t)best;
    }
}

int maskObjects(float (*out)[4]) {
    if (!maskMoveKnown()) return 0;
    memcpy(out, g_mkSlot, sizeof(float) * 4 * g_mkSlotN);
    return g_mkSlotN;
}

void maskObject(ID3D11DeviceContext *c) {
    if ((void *)c != (void *)g_imm || !g_camInMain || g_camPassEye != 0) return;
    float to[16], prev[16];
    if (!rpObjClip(c, to, prev)) return;
    if (g_mkObjFrame != g_frame) { // the frame's first: the camera's own way from the last frame to this one
        ++g_mkFrames;
        if (g_mkObjOk) ++g_mkFramesOk;
        if (g_dbg && g_mkObjFrame != ~0u && g_frame % 200 < 2 && g_mkSeen)
            logf("mask: what moves - %u rigid objects in a frame, %u of them moving (the one that stood least "
                 "still: %.5f; the one that moved least: %.5f; moved is above %.5f), %d ways among them, %u "
                 "without a way, %u without a number; the camera's step known in %u of %u frames",
                 g_mkSeen, g_mkMoved, g_mkStoodMax, g_mkMovedMin, MK_OBJ_MOVED, g_mkSlotN, g_mkNoWay, g_mkNoSlot,
                 g_mkFramesOk, g_mkFrames);
        g_mkObjFrame = g_frame, g_mkObjN = 0, g_mkSlotN = 0;
        g_mkSeen = g_mkMoved = g_mkNoWay = g_mkNoSlot = 0, g_mkStoodMax = 0, g_mkMovedMin = 1e9;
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
        McM4 inv, invPrev;
        g_mkProj = mcProjFrom(g_mkW[0]);
        g_mkObjOk = g_mkWPass[1] == (g_frame - 1) * 2 + (g_rpLive ? 0u : 1u) && mcM4InvView(g_mkW[0], &inv) &&
                    mcM4InvView(g_mkW[1], &invPrev);
        if (g_mkObjOk) {
            g_mkK = mcM4Mul(mcM4OfFloats(g_mkW[1]), inv);
            g_mkKinv = mcM4Mul(mcM4OfFloats(g_mkW[0]), invPrev);
        }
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
    // Its number for the thread: the one of a thing that goes nearly the same way at about the same distance (the
    // parts of a mech's body; a foot on the ground has its own, and stands), else the next; and when the numbers
    // run out, the one that fits best.
    float way[3];
    mcObjWay(g_mkProj, g_mkKinv, to, prev, way);
    // (An object without a matrix of the last frame - its origin lay at the camera then, so it says - has no way
    // to go by: 26 units in a frame, and the picture about it tore. More than 5 units a frame is none either.
    // Such a part takes the way of the thing next to it, mkResolve.)
    const bool wayOk = prev[15] > 0.5f * g_near && mcDot3(way, way) < 25.0f;
    int slot = MK_PENDING;
    if (wayOk) {
        int best = -1;
        float bestD = 1e9f;
        for (int n = 0; n < g_mkSlotN; ++n) {
            const float *q = g_mkSlot[n];
            const float d[3] = {way[0] - q[0], way[1] - q[1], way[2] - q[2]};
            const float dd = mcDot3(d, d);
            if (fabsf(to[15] - q[3]) < 0.15f * q[3] + 2.0f && dd < bestD) best = n, bestD = dd;
        }
        const float tol = 0.1f + 0.05f * sqrtf(mcDot3(way, way));
        if (best >= 0 && bestD < tol * tol) {
            slot = best;
        } else if (g_mkSlotN < MASK_OBJS) {
            slot = g_mkSlotN++;
            g_mkSlot[slot][0] = way[0], g_mkSlot[slot][1] = way[1], g_mkSlot[slot][2] = way[2];
            g_mkSlot[slot][3] = to[15];
        } else {
            slot = best >= 0 ? best : MK_PENDING;
            ++g_mkNoSlot;
        }
    } else {
        ++g_mkNoWay;
    }
    g_mkObjSlot[g_mkObjN] = (int8_t)slot;
    g_mkObjSeat[g_mkObjN] = g_mechSeated && !g_mechSeat.outside;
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
    cd.ByteWidth = 96, cd.Usage = D3D11_USAGE_DYNAMIC, cd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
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

void maskWrite(ID3D11DeviceContext *c, int e, bool twin, ID3D11Texture2D *eyeTex) {
    if (!g_maskOn || e < 0 || e > 1 || !eyeTex || g_near <= 0 || g_cockpitRange <= 0) return;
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
    ID3D11ShaderResourceView *zv = (ID3D11ShaderResourceView *)mkView(z, true);
    D3D11_TEXTURE2D_DESC want, have = {};
    eyeTex->GetDesc(&want);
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
    D3D11_TEXTURE2D_DESC zd, ed;
    z->GetDesc(&zd);
    eyeTex->GetDesc(&ed);
    // the cockpit's range in the depth buffer: n / distance where nearer is larger, 1 - n / distance where not (the
    // far plane is far away). A large cockpit reaches further than the range its near parts are told by (draws.cpp).
    // (our own cockpit lies at 0.92 of the depth range and nearer, mw5.cpp; the world reaches 0.8 only nearer than
    // the near plane)
    // From outside the mech (a mission's intro, the views from outside) nothing is the cockpit - but the mech the
    // camera goes about stays like one, where that is asked for (g_maskOutRange).
    const bool seated = g_mechSeated && !g_mechSeat.outside;
    const bool known = maskMoveKnown(), moves = !seated && known;
    const float nd = !seated ? (!moves && g_maskOutRange > g_near ? g_near / g_maskOutRange : 2.0f)
                             : mw5Active() ? 0.8f : g_near / maskRange();
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ORIG(PFN_Map, c, VT_Ctx_Map)(c, g_mkCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
    const float k[8] = {nd, g_mkReversed[from] ? 1.0f : 0.0f, (float)zd.Width / (float)ed.Width,
                        (float)zd.Height / (float)ed.Height, g_near / MASK_NEAR, 0, 0, 0};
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

    // What moves, from outside the mech: a disc about each such object, where the picture is at its distance.
    D3D11_MAPPED_SUBRESOURCE om;
    if (known && g_mkObjN && g_P00 > 0 && g_P11 > 0 &&
        SUCCEEDED(ORIG(PFN_Map, c, VT_Ctx_Map)(c, g_mkObjVB, 0, D3D11_MAP_WRITE_DISCARD, 0, &om))) {
        float *v = (float *)om.pData;
        UINT nv = 0;
        mkResolve();
        for (int i = 0; i < g_mkObjN; ++i) {
            const float *o = g_mkObj[i][e];
            const float w = o[3];
            if (!(w > g_near) || g_mkObjSlot[i] == MK_SKIP) continue;
            const float cx = o[0] / w, cy = o[1] / w, rx = MK_OBJ_R * g_P00 / w, ry = MK_OBJ_R * g_P11 / w;
            const float lo = g_near / (w + MK_OBJ_R), hi = w - MK_OBJ_R > g_near ? g_near / (w - MK_OBJ_R) : 2.0f;
            const float val = g_mkObjSlot[i] < 0 ? 1.0f : MASK_OBJ0 + ((float)g_mkObjSlot[i] + 0.5f) * MASK_OBJ_STEP;
            static const float q[6][2] = {{-1, -1}, {-1, 1}, {1, -1}, {1, -1}, {-1, 1}, {1, 1}};
            for (const float *p : q) {
                v[0] = cx + p[0] * rx, v[1] = cy + p[1] * ry, v[2] = p[0], v[3] = p[1], v[4] = lo, v[5] = hi;
                v[6] = val;
                v += 7;
            }
            nv += 6;
        }
        ORIG(PFN_Unmap, c, VT_Ctx_Unmap)(c, g_mkObjVB, 0);
        if (nv) {
            UINT stride = 28, off = 0;
            c->IASetInputLayout(g_mkObjIL);
            c->IASetVertexBuffers(0, 1, &g_mkObjVB, &stride, &off);
            ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, g_mkObjVS, nullptr, 0);
            ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_mkObjPS, nullptr, 0);
            crDrawN(c, nv, 0);
        }
    }

    // The mech's arms, drawn in this frame for this eye: once more, as the cockpit. Tested against the pass's depth
    // buffer where it is as large as the mask (what the world drew before an arm stays the world).
    if (seated && mw5Active() && g_armsOn && g_armN && g_m5ArmFrame[e] == g_frame && g_m5LateDraw) {
        if (g_mkArmState == 0) {
            g_mkArmState = mkArmCreate() ? 1 : -1;
            if (g_mkArmState != 1) logf("mask: no shaders for the mech's arms - they turn with the world");
        }
        D3D11_MAPPED_SUBRESOURCE am;
        if (g_mkArmState == 1 &&
            SUCCEEDED(ORIG(PFN_Map, c, VT_Ctx_Map)(c, g_mkArmCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &am))) {
            float a[24] = {};
            memcpy(a, g_m5ArmM[e], 12 * sizeof(float));
            a[15] = 1;
            a[20] = 1, a[21] = MASK_ARM_SPAN;
            memcpy(a + 16, g_m5ArmM[e] + 12, 4 * sizeof(float));
            memcpy(am.pData, a, sizeof a);
            ORIG(PFN_Unmap, c, VT_Ctx_Unmap)(c, g_mkArmCB, 0);
            const bool rev = a[19] > 0;
            ID3D11ShaderResourceView *none = nullptr;
            c->PSSetShaderResources(0, 1, &none); // (the depth buffer is tested against now)
            ID3D11DepthStencilView *dv = zd.Width == ed.Width && zd.Height == ed.Height ? mkDepthView(z) : nullptr;
            ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 1, &rt, dv);
            c->OMSetDepthStencilState(dv ? g_mkArmDepth[rev ? 1 : 0] : g_mkDepth, 0);
            c->IASetInputLayout(g_mkArmIL);
            ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, g_mkArmVS, nullptr, 0);
            ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_mkArmPS, nullptr, 0);
            ORIG(PFN_SetCB, c, VT_Ctx_VSSetConstantBuffers)(c, 1, 1, &g_mkArmCB);
            const float m3[3] = {a[3], a[7], a[11]};
            int shifted = 0;
            for (int i = 0; i < g_armN; ++i) {
                const ArmPart &p = g_arm[i];
                if (p.swing != shifted) { // (an arm ahead of or behind its place, as mw5.cpp drew it)
                    shifted = p.swing;
                    for (int r = 0; r < 3; ++r) a[r * 4 + 3] = m3[r] + a[r * 4 + 2] * g_m5ArmSw[e] * (float)shifted;
                    a[20] = shifted > 0 ? MASK_ARM_R : shifted < 0 ? MASK_ARM_L : 1.0f;
                    if (FAILED(ORIG(PFN_Map, c, VT_Ctx_Map)(c, g_mkArmCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &am))) break;
                    memcpy(am.pData, a, sizeof a);
                    ORIG(PFN_Unmap, c, VT_Ctx_Unmap)(c, g_mkArmCB, 0);
                }
                UINT stride = 32, off = 0;
                c->IASetVertexBuffers(0, 1, &p.vb, &stride, &off);
                c->IASetIndexBuffer(p.ib, DXGI_FORMAT_R32_UINT, 0);
                g_m5LateDraw(c, p.nIdx, 0, 0);
            }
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
}
