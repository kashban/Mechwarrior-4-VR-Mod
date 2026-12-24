// ---------------------------------------------------------------------------------------------
// A calmer picture: smoothed edges in the eyes' pictures ([vr] edge_aa), and each eye's picture mixed with its
// frames before ([vr] temporal_aa, further down). Both on as the mod comes.
//
// The edges:
//
// The renderer's own anti-aliasing is temporal (taa in mw4hook.ini) and must stay off with the mod: it moves every
// frame by a part of a pixel and puts the last frames together again, and what reaches an eye is the moved frame
// alone. Without it every edge is a staircase. A still picture shows no noise then - measured: two frames of a head
// that does not move differ by 0.1 to 0.3 of 255 - but a head in a headset never is still, and with each small
// movement the staircases' steps jump from pixel to pixel: edges crawl, leaves and far things flicker.
//
// What is done here is one pass over the finished picture, after the idea of FXAA (T. Lottes): where the
// brightness changes sharply between neighbours the picture is blurred along the edge, not across it, so a step of
// the staircase becomes a ramp. It knows nothing of the scene - no depth, no last frame - and costs one full-screen
// draw an eye. Things thinner than a pixel still flicker: those only more samples or the frames before can mend.
//
// The picture is copied to a texture of the mod's and drawn back filtered. It is read and written with the same
// kind of view, so its values pass unchanged where nothing is blurred.

#include "mod.h"

typedef void(STDMETHODCALLTYPE *AaPFN_Viewports)(ID3D11DeviceContext *, UINT, const D3D11_VIEWPORT *);
typedef void(STDMETHODCALLTYPE *AaPFN_Draw)(ID3D11DeviceContext *, UINT, UINT);

static const char g_aaHlsl[] = R"HLSL(
Texture2D t : register(t0);
SamplerState s : register(s0);
// the whole picture with one triangle; no vertex buffer
float4 vs(uint id : SV_VertexID) : SV_Position {
    return float4(float(id & 1) * 4 - 1, 1 - float(id >> 1) * 4, 0, 1);
}
// how bright a colour looks. lin: the values are linear light - an edge is judged by what the eye sees of it
float luma(float3 c, bool lin) {
    float l = dot(saturate(c), float3(0.299, 0.587, 0.114));
    return lin ? sqrt(l) : l;
}
// [vr] sharpen (0 as the mod comes: nothing): away from an edge a pixel is pushed away from the mean of the four
// beside it, as far as the five of them reach and no further - a picture shown larger than it was drawn looks
// firmer, and no rim gets a halo
#ifndef SHARP
#define SHARP 0.0
#define SHARP_ON 0
#endif
float4 crisp(float4 m, float2 uv, float2 px) {
#if SHARP_ON
    const float3 n0 = t.SampleLevel(s, uv + float2(0, -1) * px, 0).rgb, n1 = t.SampleLevel(s, uv + float2(-1, 0) * px, 0).rgb;
    const float3 n2 = t.SampleLevel(s, uv + float2(1, 0) * px, 0).rgb, n3 = t.SampleLevel(s, uv + float2(0, 1) * px, 0).rgb;
    const float3 lo = min(m.rgb, min(min(n0, n1), min(n2, n3))), hi = max(m.rgb, max(max(n0, n1), max(n2, n3)));
    return float4(clamp(m.rgb + SHARP * (m.rgb - 0.25 * (n0 + n1 + n2 + n3)), lo, hi), m.a);
#else
    return m;
#endif
}
float4 aa(float4 pos, bool lin) {
    float w, h;
    t.GetDimensions(w, h);
    const float2 px = 1 / float2(w, h);
    const float2 uv = pos.xy * px;
    const float4 m = t.SampleLevel(s, uv, 0);
    // the four corners, half a pixel out: each sample is the mean of four pixels
    const float lNW = luma(t.SampleLevel(s, uv + float2(-0.5, -0.5) * px, 0).rgb, lin);
    const float lNE = luma(t.SampleLevel(s, uv + float2(0.5, -0.5) * px, 0).rgb, lin);
    const float lSW = luma(t.SampleLevel(s, uv + float2(-0.5, 0.5) * px, 0).rgb, lin);
    const float lSE = luma(t.SampleLevel(s, uv + float2(0.5, 0.5) * px, 0).rgb, lin);
    const float lM = luma(m.rgb, lin);
    const float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
    const float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
    // no edge here: a contrast too small to see, or small against the brightness around
    if (lMax - lMin < max(0.03, lMax * 0.10)) return crisp(m, uv, px);
    // along the edge: across the brightness's slope
    float2 dir = float2(-((lNW + lNE) - (lSW + lSE)), (lNW + lSW) - (lNE + lSE));
    const float reduce = max((lNW + lNE + lSW + lSE) * 0.25 * 0.125, 1.0 / 128.0);
    dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + reduce), -8, 8) * px;
    // two samples near, two more far along the edge; the wide blur is taken only where it stays within what the
    // neighbours hold - beyond the edge's end it would bring another thing's colour in
    const float4 a = 0.5 * (t.SampleLevel(s, uv + dir * (1.0 / 3.0 - 0.5), 0) + t.SampleLevel(s, uv + dir * (2.0 / 3.0 - 0.5), 0));
    const float4 b = a * 0.5 + 0.25 * (t.SampleLevel(s, uv - dir * 0.5, 0) + t.SampleLevel(s, uv + dir * 0.5, 0));
    const float lB = luma(b.rgb, lin);
    const float4 c = (lB < lMin || lB > lMax) ? a : b;
    return float4(c.rgb, m.a);
}
float4 ps(float4 pos : SV_Position) : SV_Target { return aa(pos, false); }
float4 ps_lin(float4 pos : SV_Position) : SV_Target { return aa(pos, true); }
)HLSL"
    // the frames before mixed in (see below, aaTemporal): t is this frame's picture here, in linear light
    R"HLSL(
Texture2D hist : register(t1); // what the frames before came to
Texture2D mot : register(t2);  // xy: a pixel's place in this frame less its place in the last, parts of the picture
Texture2D<float> dep : register(t3);
Texture2D gone : register(t4); // what each pixel of the frame before was (kept, below)
cbuffer P : register(b0) {
    float4 g_p; // x: this frame's least share; y: 1 = nearer is a larger depth; z: 1 = the depth is told;
                // w: how much the mixed picture is sharpened
    float4 g_q; // x: the game's own cockpit is nearer than this depth (0: none in the picture); y: 1 = what the
                // frame before's pixels were is told
    // ps_seat alone:
    float4 g_m[3]; // the eye's view a frame ago from its view now, for what is fixed to the cockpit
    float4 g_v;    // the view: clip x = g_v.x x + g_v.z z, clip y = g_v.y y + g_v.w z
    float4 g_k;    // x: the cockpit's depths lie above this; y: (depth - x) * distance; z: a new frame's share
};
// bright things brought into 0..1 and back: mixed as they are, one glint outweighs all its neighbours
float3 squash(float3 c) {
    c = max(c, 0);
    return c / (1 + max(c.r, max(c.g, c.b)));
}
float3 widen(float3 c) { return c / max(1 - max(c.r, max(c.g, c.b)), 1e-4); }
// the old picture at a place between its pixels, by the Catmull-Rom curve (sharper than a straight mean: mixed
// frame after frame, that mean blurs the picture). Its 16 pixels are read as 9 means of neighbours.
float3 old(float2 uv, float2 size) {
    const float2 at = uv * size;
    const float2 base = floor(at - 0.5) + 0.5;
    const float2 f = at - base;
    const float2 w0 = f * (-0.5 + f * (1 - 0.5 * f));
    const float2 w1 = 1 + f * f * (-2.5 + 1.5 * f);
    const float2 w2 = f * (0.5 + f * (2 - 1.5 * f));
    const float2 w3 = f * f * (-0.5 + 0.5 * f);
    const float2 w12 = w1 + w2;
    const float2 p0 = (base - 1) / size, p3 = (base + 2) / size, p12 = (base + w2 / w12) / size;
    float3 r = 0;
    r += hist.SampleLevel(s, float2(p0.x, p0.y), 0).rgb * w0.x * w0.y;
    r += hist.SampleLevel(s, float2(p12.x, p0.y), 0).rgb * w12.x * w0.y;
    r += hist.SampleLevel(s, float2(p3.x, p0.y), 0).rgb * w3.x * w0.y;
    r += hist.SampleLevel(s, float2(p0.x, p12.y), 0).rgb * w0.x * w12.y;
    r += hist.SampleLevel(s, float2(p12.x, p12.y), 0).rgb * w12.x * w12.y;
    r += hist.SampleLevel(s, float2(p3.x, p12.y), 0).rgb * w3.x * w12.y;
    r += hist.SampleLevel(s, float2(p0.x, p3.y), 0).rgb * w0.x * w3.y;
    r += hist.SampleLevel(s, float2(p12.x, p3.y), 0).rgb * w12.x * w3.y;
    r += hist.SampleLevel(s, float2(p3.x, p3.y), 0).rgb * w3.x * w3.y;
    return r;
}
// What a pixel is, for the next frame, in ten bits each: its way (an eighth of the picture at most) and how near it is
// (the depth's logarithm: a step is a seventieth of the distance).
float4 kept(float2 way, float z) {
    return float4(saturate(way * 4 + 0.5), saturate(1 + log2(max(g_p.y > 0.5 ? z : 1 - z, 1e-6)) / 20), 1);
}
// 1: what lay in this pixel's old place (the pixels its colour is mixed from there) was nearer and went another way:
// it was before this place and has gone on. Both are asked: leaves that come and go within a pixel are nearer, too,
// but stay; and as the head begins to turn every way is another than a frame ago, but nothing is nearer.
float passed(float2 was, float4 me, float2 size, int2 last) {
    const int2 b = int2(floor(was * size - 0.5));
    float most = 0;
    for (int i = 0; i < 4; ++i) {
        const float4 k = gone.Load(int3(clamp(b + int2(i & 1, i >> 1), 0, last), 0));
        if ((k.z - me.z) * 20 > 0.3) most = max(most, saturate((length((k.xy - me.xy) * size) / 4 - 2) / 4));
    }
    return most;
}
float4 ps_time(float4 pos : SV_Position, out float4 me : SV_Target1) : SV_Target0 {
    float w, h, mw, mh;
    t.GetDimensions(w, h);
    mot.GetDimensions(mw, mh);
    const float2 size = float2(w, h);
    const int2 ip = int2(pos.xy), last = int2(size) - 1;
    const float4 now = t.Load(int3(ip, 0));
    float z = g_p.z > 0.5 ? dep.Load(int3(ip, 0)) : 0;
    me = kept(mot.Load(int3(int2(pos.xy / size * float2(mw, mh)), 0)).xy, z);
    // the game's own cockpit goes with the head, not with the world its way is told of: the frame alone
    if (g_p.z > 0.5 && g_q.x > 0) {
        if (g_p.y > 0.5 ? z > g_q.x : z < g_q.x) return now;
    }
    const float3 c = squash(now.rgb);
    // what the neighbours show now
    float3 lo = c, hi = c;
    static const int2 ring[8] = {int2(-1, -1), int2(0, -1), int2(1, -1), int2(-1, 0), int2(1, 0), int2(-1, 1), int2(0, 1), int2(1, 1)};
    for (int i = 0; i < 8; ++i) {
        const float3 n = squash(t.Load(int3(clamp(ip + ring[i], 0, last), 0)).rgb);
        lo = min(lo, n), hi = max(hi, n);
    }
    // whose way: of the nearest of the pixel and the four beside it - a rim goes with its thing, not with the
    // ground behind it
    int2 whose = ip;
    if (g_p.z > 0.5) {
        static const int2 cross[4] = {int2(0, -1), int2(-1, 0), int2(1, 0), int2(0, 1)};
        for (int j = 0; j < 4; ++j) {
            const int2 q = clamp(ip + cross[j], 0, last);
            const float zq = dep.Load(int3(q, 0));
            if (g_p.y > 0.5 ? zq > z : zq < z) z = zq, whose = q;
        }
    }
    const float2 way = mot.Load(int3(int2((float2(whose) + 0.5) / size * float2(mw, mh)), 0)).xy;
    me = kept(way, z);
    const float2 was = pos.xy / size - way;
    if (any(was < 0) || any(was > 1)) return now; // it came in from beyond the picture's edge
    const float3 o = clamp(squash(old(was, size)), lo, hi);
    // what goes fast across the picture takes more of the new frame: its old picture is a little off anyway
    float share = lerp(g_p.x, max(g_p.x, 0.3), saturate(length(way * size) / 40));
    // The colour of what has passed is not this pixel's. The neighbours do not keep it out where they are
    // many-coloured: before leaves a mech walking to the side, seen from outside, trailed a row of pale copies of its
    // aerials (recording of 2026-12-24).
    if (g_q.y > 0.5) share = lerp(share, 1, passed(was, me, size, last));
    return float4(widen(lerp(o, c, share)), now.a);
}
// Our cockpit's pixels (its depths are its own, mw5.cpp), each looked up where the cockpit had it in the eye's view a
// frame ago. One pixel beyond its rim goes with it: the rim itself is what flickers.
float4 ps_seat(float4 pos : SV_Position) : SV_Target {
    float w, h;
    t.GetDimensions(w, h);
    const float2 size = float2(w, h);
    const int2 ip = int2(pos.xy), last = int2(size) - 1;
    const float4 now = t.Load(int3(ip, 0));
    static const int2 ring[8] = {int2(0, -1), int2(-1, 0), int2(1, 0), int2(0, 1), int2(-1, -1), int2(1, -1), int2(-1, 1), int2(1, 1)};
    float z = dep.Load(int3(ip, 0));
    for (int j = 0; j < 4; ++j) z = max(z, dep.Load(int3(clamp(ip + ring[j], 0, last), 0)));
    if (z <= g_k.x + 1e-5) return now;
    const float d = g_k.y / (z - g_k.x);
    const float2 at = float2(pos.x / w * 2 - 1, 1 - pos.y / h * 2);
    const float4 p = float4((at - g_v.zw) / g_v.xy * d, d, 1);
    const float3 q = float3(dot(g_m[0], p), dot(g_m[1], p), dot(g_m[2], p));
    if (q.z < 1e-4) return now;
    const float2 to = g_v.xy * q.xy / q.z + g_v.zw;
    const float2 was = float2(0.5 + 0.5 * to.x, 0.5 - 0.5 * to.y);
    if (any(was < 0) || any(was > 1)) return now;
    const float3 c = squash(now.rgb);
    float3 lo = c, hi = c;
    for (int i = 0; i < 8; ++i) {
        const float3 n = squash(t.Load(int3(clamp(ip + ring[i], 0, last), 0)).rgb);
        lo = min(lo, n), hi = max(hi, n);
    }
    return float4(widen(lerp(clamp(squash(old(was, size)), lo, hi), c, g_k.z)), now.a);
}
// The mixed picture on its way back into the renderer's: each pixel pushed away from the mean of the four beside
// it, as far as the five of them reach and no further - what the mixing softened is firm again, and no rim gets a
// halo. (t is the mixed picture here. What is kept for the next frame stays as mixed: sharpened again frame after
// frame it would grow ridges.)
float4 ps_sharp(float4 pos : SV_Position) : SV_Target {
    float w, h;
    t.GetDimensions(w, h);
    const int2 ip = int2(pos.xy), last = int2(w, h) - 1;
    const float4 m = t.Load(int3(ip, 0));
    const float3 c = squash(m.rgb);
    static const int2 cross[4] = {int2(0, -1), int2(-1, 0), int2(1, 0), int2(0, 1)};
    float3 lo = c, hi = c, sum = 0;
    for (int i = 0; i < 4; ++i) {
        const float3 n = squash(t.Load(int3(clamp(ip + cross[i], 0, last), 0)).rgb);
        lo = min(lo, n), hi = max(hi, n), sum += n;
    }
    return float4(widen(clamp(c + g_p.w * (c - 0.25 * sum), lo, hi)), m.a);
}
)HLSL";

static int g_aaOn = 1;
static char g_aaSharp[16] = "0.0"; // [vr] sharpen, as the shader's text takes it; read before the shaders are made
static int g_aaGfx; // 0: not made yet, 1: ready, -1: failed
static ID3D11VertexShader *g_aaVS;
static ID3D11PixelShader *g_aaPS[2]; // values for a display; linear light
static ID3D11PixelShader *g_aaSoftPS[2]; // the same without [vr] sharpen; made when first asked for
static ID3D11BlendState *g_aaBlend;
static ID3D11DepthStencilState *g_aaDepth;
static ID3D11RasterizerState *g_aaRaster;
static ID3D11SamplerState *g_aaSampler;
static ID3D11Texture2D *g_aaCopy; // the picture before the filter
static ID3D11ShaderResourceView *g_aaCopySrv;
static D3D11_TEXTURE2D_DESC g_aaCopyD;
static bool g_aaTold;

static void taReadIni(const wchar_t *ini);
void aaReadIni() {
    const std::wstring p = g_dir + L"mw4vr.ini";
    const int on = GetPrivateProfileIntW(L"vr", L"edge_aa", 1, p.c_str()) != 0;
    static int told = -1; // (the settings are read again while the game runs: said once, and when it changes)
    g_aaOn = on;
    if (told != on) logf("aa: edge_aa=%d (the eyes' pictures' edges are %s)", on, on ? "smoothed" : "left as rendered");
    told = on;
    if (!g_aaGfx) {
        wchar_t sv[16];
        GetPrivateProfileStringW(L"vr", L"sharpen", L"0", sv, 16, p.c_str());
        const double k = _wtof(sv);
        snprintf(g_aaSharp, sizeof(g_aaSharp), "%.3f", k > 0 && k <= 4 ? k : 0.0);
        static bool said;
        if (k > 0 && k <= 4 && !said) said = true, logf("aa: sharpen=%s (away from edges the eyes' pictures are firmed)", g_aaSharp);
    }
    taReadIni(p.c_str());
}

// The format a picture is read and written in by the filter, and whether its values are linear light there.
// A texture without a type of its own (the runtime's images often are) is taken as it is filled: values for a
// display.
static DXGI_FORMAT aaViewFormat(DXGI_FORMAT f, bool *linear) {
    *linear = false;
    switch (f) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_B8G8R8X8_TYPELESS:
        return DXGI_FORMAT_B8G8R8X8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
        return DXGI_FORMAT_R10G10B10A2_UNORM;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
        *linear = true;
        return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R11G11B10_FLOAT:
        *linear = true;
        return f;
    default:
        return f;
    }
}

static bool aaGfxCreate() {
    if (!g_compile || !g_dev) return false;
    ID3DBlob *code[3] = {}, *err[3] = {};
    // (each call written out: tests/test_shaders.py finds them and compiles the same text with fxc)
    HRESULT hr[3];
    const D3D_SHADER_MACRO defs[] = {{"SHARP", g_aaSharp}, {"SHARP_ON", atof(g_aaSharp) > 0 ? "1" : "0"}, {nullptr, nullptr}};
    hr[0] = g_compile(g_aaHlsl, sizeof(g_aaHlsl) - 1, "aa", defs, nullptr, "vs", "vs_5_0", 1 << 15, 0, &code[0],
                      &err[0]);
    hr[1] = g_compile(g_aaHlsl, sizeof(g_aaHlsl) - 1, "aa", defs, nullptr, "ps", "ps_5_0", 1 << 15, 0, &code[1],
                      &err[1]);
    hr[2] = g_compile(g_aaHlsl, sizeof(g_aaHlsl) - 1, "aa", defs, nullptr, "ps_lin", "ps_5_0", 1 << 15, 0,
                      &code[2], &err[2]);
    bool ok = true;
    for (int i = 0; i < 3; ++i) {
        if (FAILED(hr[i]) || !code[i]) {
            logf("aa: shader %d failed to compile (0x%08lx): %s", i, hr[i],
                 err[i] ? (const char *)err[i]->GetBufferPointer() : "");
            ok = false;
        }
        if (err[i]) err[i]->Release();
    }
    // (the device's own functions: these are not the game's shaders)
    if (ok)
        ok = SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreateVertexShader)(
                 g_dev, code[0]->GetBufferPointer(), code[0]->GetBufferSize(), nullptr, (void **)&g_aaVS)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, (void **)&g_aaPS[0])) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[2]->GetBufferPointer(), code[2]->GetBufferSize(), nullptr, (void **)&g_aaPS[1]));
    for (ID3DBlob *b : code)
        if (b) b->Release();
    if (!ok) return false;
    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_DEPTH_STENCIL_DESC dd = {};
    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID, rd.CullMode = D3D11_CULL_NONE, rd.DepthClipEnable = TRUE;
    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    return SUCCEEDED(g_dev->CreateBlendState(&bd, &g_aaBlend)) &&
           SUCCEEDED(g_dev->CreateDepthStencilState(&dd, &g_aaDepth)) &&
           SUCCEEDED(g_dev->CreateRasterizerState(&rd, &g_aaRaster)) &&
           SUCCEEDED(g_dev->CreateSamplerState(&sd, &g_aaSampler));
}

// the edge filter without the sharpening (a calm rim, inset.cpp)
static ID3D11PixelShader *aaSoft(int linear) {
    static bool made;
    if (made) return g_aaSoftPS[linear];
    made = true;
    ID3DBlob *code[2] = {}, *err[2] = {};
    HRESULT hr[2];
    hr[0] = g_compile(g_aaHlsl, sizeof(g_aaHlsl) - 1, "aa", nullptr, nullptr, "ps", "ps_5_0", 1 << 15, 0, &code[0],
                      &err[0]);
    hr[1] = g_compile(g_aaHlsl, sizeof(g_aaHlsl) - 1, "aa", nullptr, nullptr, "ps_lin", "ps_5_0", 1 << 15, 0,
                      &code[1], &err[1]);
    for (int i = 0; i < 2; ++i) {
        if (SUCCEEDED(hr[i]) && code[i])
            ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(g_dev, code[i]->GetBufferPointer(),
                                                                   code[i]->GetBufferSize(), nullptr,
                                                                   (void **)&g_aaSoftPS[i]);
        if (!g_aaSoftPS[i]) logf("aa: the edge filter without sharpening could NOT be made (%d, 0x%08lx)", i, hr[i]);
        if (code[i]) code[i]->Release();
        if (err[i]) err[i]->Release();
    }
    return g_aaSoftPS[linear];
}

// the texture the picture is copied to: as the picture's, readable by a shader
static bool aaCopyFor(const D3D11_TEXTURE2D_DESC &d, DXGI_FORMAT view) {
    // (pictures of two sizes in one frame, inset.cpp: the copy not used now is kept aside)
    static ID3D11Texture2D *aside;
    static ID3D11ShaderResourceView *asideSrv;
    static D3D11_TEXTURE2D_DESC asideD;
    if (aside && asideD.Width == d.Width && asideD.Height == d.Height && asideD.Format == d.Format) {
        std::swap(aside, g_aaCopy);
        std::swap(asideSrv, g_aaCopySrv);
        std::swap(asideD, g_aaCopyD);
    }
    if (g_aaCopy && g_aaCopyD.Width == d.Width && g_aaCopyD.Height == d.Height && g_aaCopyD.Format == d.Format)
        return g_aaCopySrv != nullptr;
    if (insetOn()) {
        if (asideSrv) asideSrv->Release();
        if (aside) aside->Release();
        aside = g_aaCopy, asideSrv = g_aaCopySrv, asideD = g_aaCopyD;
    } else {
        if (g_aaCopySrv) g_aaCopySrv->Release();
        if (g_aaCopy) g_aaCopy->Release();
    }
    g_aaCopySrv = nullptr, g_aaCopy = nullptr;
    D3D11_TEXTURE2D_DESC n = d;
    n.MipLevels = 1, n.ArraySize = 1;
    n.Usage = D3D11_USAGE_DEFAULT;
    n.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    n.CPUAccessFlags = 0, n.MiscFlags = 0;
    g_aaCopyD = n;
    if (FAILED(g_dev->CreateTexture2D(&n, nullptr, &g_aaCopy)) || !g_aaCopy) return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
    sd.Format = view, sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MipLevels = 1;
    return SUCCEEDED(g_dev->CreateShaderResourceView(g_aaCopy, &sd, &g_aaCopySrv)) && g_aaCopySrv;
}

// The runtime's own Draw: the mod's hook sits in its code, and looks at the game's shaders the mod remembers.
void aaDraw(ID3D11DeviceContext *c, UINT n) {
    void *fn = (*(void ***)c)[VT_Ctx_Draw];
    for (int v = 0; v < HP_VARS; ++v)
        if (g_hpAddr[SL_DRAW][v] == fn && g_tr[SL_DRAW][v]) {
            ((AaPFN_Draw)g_tr[SL_DRAW][v])(c, n, 0);
            return;
        }
    ((AaPFN_Draw)fn)(c, n, 0); // not one the mod hooked
}

// What a pass of ours changes on the context, and its way back: the renderer goes on drawing after us.
struct AaState {
    enum { SRVS = 5, SAMPS = 2 };
    ID3D11RenderTargetView *rt[8] = {};
    ID3D11DepthStencilView *dsv = nullptr;
    ID3D11BlendState *blend = nullptr;
    ID3D11DepthStencilState *ds = nullptr;
    ID3D11RasterizerState *rs = nullptr;
    ID3D11InputLayout *il = nullptr;
    ID3D11VertexShader *vs = nullptr;
    ID3D11PixelShader *ps = nullptr;
    ID3D11GeometryShader *gs = nullptr;
    ID3D11HullShader *hs = nullptr;
    ID3D11DomainShader *dom = nullptr;
    ID3D11ShaderResourceView *srv[SRVS] = {};
    ID3D11SamplerState *samp[SAMPS] = {};
    ID3D11Buffer *cb = nullptr;
    D3D11_PRIMITIVE_TOPOLOGY topo = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    D3D11_VIEWPORT vp[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT vpN = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE, mask = 0, ref = 0;
    float factor[4];

    // what is set is kept, and the full-screen pass's own state set (vsOf, psOf: its shaders)
    void begin(ID3D11DeviceContext *c, ID3D11VertexShader *vsOf, ID3D11PixelShader *psOf) {
        c->OMGetRenderTargets(8, rt, &dsv);
        c->OMGetBlendState(&blend, factor, &mask);
        c->OMGetDepthStencilState(&ds, &ref);
        c->RSGetState(&rs);
        c->RSGetViewports(&vpN, vp);
        c->IAGetInputLayout(&il);
        c->IAGetPrimitiveTopology(&topo);
        c->VSGetShader(&vs, nullptr, nullptr);
        c->PSGetShader(&ps, nullptr, nullptr);
        c->GSGetShader(&gs, nullptr, nullptr);
        c->HSGetShader(&hs, nullptr, nullptr);
        c->DSGetShader(&dom, nullptr, nullptr);
        c->PSGetShaderResources(0, SRVS, srv);
        c->PSGetSamplers(0, SAMPS, samp);
        c->PSGetConstantBuffers(0, 1, &cb);
        const float one[4] = {1, 1, 1, 1};
        ID3D11ShaderResourceView *none[SRVS] = {};
        c->IASetInputLayout(nullptr);
        c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, vsOf, nullptr, 0);
        ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, psOf, nullptr, 0);
        c->GSSetShader(nullptr, nullptr, 0);
        c->HSSetShader(nullptr, nullptr, 0);
        c->DSSetShader(nullptr, nullptr, 0);
        c->OMSetBlendState(g_aaBlend, one, 0xffffffff);
        c->OMSetDepthStencilState(g_aaDepth, 0);
        c->RSSetState(g_aaRaster);
        c->PSSetShaderResources(0, SRVS, none); // (a picture bound to be read cannot be drawn into)
    }
    void end(ID3D11DeviceContext *c) {
        ID3D11ShaderResourceView *none[SRVS] = {};
        c->PSSetShaderResources(0, SRVS, none);
        ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 8, rt, dsv);
        if (vpN) ORIG(AaPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, vpN, vp);
        c->PSSetShaderResources(0, SRVS, srv);
        c->PSSetSamplers(0, SAMPS, samp);
        c->PSSetConstantBuffers(0, 1, &cb);
        ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, vs, nullptr, 0);
        ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, ps, nullptr, 0);
        c->GSSetShader(gs, nullptr, 0);
        c->HSSetShader(hs, nullptr, 0);
        c->DSSetShader(dom, nullptr, 0);
        c->OMSetBlendState(blend, factor, mask);
        c->OMSetDepthStencilState(ds, ref);
        c->RSSetState(rs);
        c->IASetInputLayout(il);
        c->IASetPrimitiveTopology(topo);
        for (ID3D11RenderTargetView *v : rt)
            if (v) v->Release();
        for (ID3D11ShaderResourceView *v : srv)
            if (v) v->Release();
        for (ID3D11SamplerState *v : samp)
            if (v) v->Release();
        IUnknown *rel[] = {dsv, blend, ds, rs, il, vs, ps, gs, hs, dom, cb};
        for (IUnknown *u : rel)
            if (u) u->Release();
    }
};

void aaApply(ID3D11DeviceContext *c, ID3D11Texture2D *tex, bool firm) {
    if (!g_aaOn || !c || !tex || !g_dev || g_aaGfx < 0) return;
    if (!g_aaGfx) {
        g_aaGfx = aaGfxCreate() ? 1 : -1;
        if (g_aaGfx < 0) {
            logf("aa: the filter could not be set up - the eyes' pictures stay as rendered");
            return;
        }
    }
    D3D11_TEXTURE2D_DESC d;
    tex->GetDesc(&d);
    bool linear;
    const DXGI_FORMAT view = aaViewFormat(d.Format, &linear);
    ID3D11RenderTargetView *rtv = nullptr;
    D3D11_RENDER_TARGET_VIEW_DESC rd = {};
    rd.Format = view, rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    const bool ok = d.SampleDesc.Count == 1 && (d.BindFlags & D3D11_BIND_RENDER_TARGET) && aaCopyFor(d, view) &&
                    SUCCEEDED(g_dev->CreateRenderTargetView(tex, &rd, &rtv)) && rtv;
    if (!g_aaTold) {
        g_aaTold = true;
        logf("aa: an eye's picture %ux%u, format %d (%s)%s", d.Width, d.Height, (int)d.Format,
             linear ? "linear light" : "values for a display", ok ? "" : " - cannot be filtered, left as rendered");
    }
    if (!ok) {
        if (rtv) rtv->Release();
        return;
    }
    c->CopySubresourceRegion(g_aaCopy, 0, 0, 0, 0, tex, 0, nullptr);

    AaState st;
    ID3D11PixelShader *soft = firm ? nullptr : aaSoft(linear ? 1 : 0);
    st.begin(c, g_aaVS, soft ? soft : g_aaPS[linear ? 1 : 0]);
    const D3D11_VIEWPORT vp = {0, 0, (float)d.Width, (float)d.Height, 0, 1};
    c->PSSetSamplers(0, 1, &g_aaSampler);
    ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 1, &rtv, nullptr);
    ORIG(AaPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, 1, &vp);
    c->PSSetShaderResources(0, 1, &g_aaCopySrv);
    aaDraw(c, 3);
    st.end(c);
    rtv->Release();
}

// ---------------------------------------------------------------------------------------------
// The frames before, mixed into each eye's picture ([vr] temporal_aa; mw4hook's interface only).
//
// What the edge filter above cannot mend - leaves and grass cut out of their cards, things thinner than a pixel -
// flickers because each frame asks every pixel once, and the answer changes with the smallest movement. Here an
// eye's picture is mixed with what the same eye's frames before came to: each pixel looks where it was a frame
// ago (the renderer tells every pixel's way, `motion` at WORLD_DONE; near a rim the way of what is nearest), takes
// the old picture there, and holds it to what its own neighbours show now - a place that was hidden a frame ago,
// or a way that is wrong, cannot bring in a colour the picture does not have there. A small share of the new
// frame is added (temporal_aa_share): the less, the calmer and the softer.
//
// It is done in linear light before the renderer's own work on the picture (its tone curve, the HUD) and before
// our cockpit is drawn into it: the cockpit and its monitors have no way of their own in the renderer's motion,
// and mixed along the world's behind them they smear as the mech walks. The game's own cockpit, where that is the
// one drawn, is known by its depth and left as the frame has it. The edge filter is what smooths a cockpit.
//
// Mixing softens: every frame the old picture is read between its pixels. So the mixed picture is sharpened on its
// way back into the renderer's (temporal_aa_sharpen, 0 = not at all).


static int g_taOn = 1;
static float g_taShare = 0.1f, g_taSharp = 0.5f;
static int g_taGfx; // 0: not made yet, 1: ready, -1: failed
static ID3D11PixelShader *g_taPS, *g_taSharpPS;
static ID3D11Buffer *g_taCb;
static float g_taCbIs[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
struct TaEye {
    ID3D11Texture2D *tex[2] = {}; // the picture the frames came to: the last one's, and the one being made
    ID3D11ShaderResourceView *srv[2] = {};
    ID3D11RenderTargetView *rtv[2] = {};
    ID3D11Texture2D *way[2] = {}; // what their pixels were (the shader's kept)
    ID3D11ShaderResourceView *waySrv[2] = {};
    ID3D11RenderTargetView *wayRtv[2] = {};
    int at = 0;            // which of the two holds the last frame's
    unsigned frame = ~0u;  // the frame it was made in
    UINT w = 0, h = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    ID3D11Texture2D *colour = nullptr, *motion = nullptr; // the renderer's textures the views below are of
    ID3D11ShaderResourceView *colourSrv = nullptr, *motionSrv = nullptr;
};
static TaEye g_ta[4]; // (the third and fourth: the eyes' middles, inset.cpp)
static int g_taTold;

static void taReadIni(const wchar_t *ini) {
    const int on = GetPrivateProfileIntW(L"vr", L"temporal_aa", 1, ini) != 0;
    wchar_t b[32];
    GetPrivateProfileStringW(L"vr", L"temporal_aa_share", L"0.1", b, 32, ini);
    float share = (float)_wtof(b);
    share = share < 0.02f ? 0.02f : share > 1 ? 1 : share;
    GetPrivateProfileStringW(L"vr", L"temporal_aa_sharpen", L"0.5", b, 32, ini);
    float sharp = (float)_wtof(b);
    sharp = sharp < 0 ? 0 : sharp > 2 ? 2 : sharp;
    static int toldOn = -1;
    static float toldShare = -1, toldSharp = -1;
    if (toldOn != on || toldShare != share || toldSharp != sharp)
        logf("aa: temporal_aa=%d, a new frame's share %.2f, sharpened by %.2f (each eye's picture is %s)", on, share,
             sharp, on ? "mixed with its frames before" : "the frame alone");
    toldOn = on, toldShare = share, toldSharp = sharp;
    g_taOn = on, g_taShare = share, g_taSharp = sharp;
}

// The filters' keys, once a frame: what a key changes is written to mw4vr.ini (so it stays), read back, and told
// in the headset for two seconds.
//   Ctrl+F2: the temporal filter on / off; with Shift: the edge filter
//   Ctrl+F3 / F4: the mixed picture sharpened less / more; with Shift: a new frame's share less / more
void aaKeys() {
    static const float shares[] = {0.03f, 0.05f, 0.07f, 0.1f, 0.15f, 0.2f, 0.3f, 0.5f, 1.0f};
    enum { SHARES = sizeof shares / sizeof shares[0] };
    static bool was[3];
    const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000),
               shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    const int keys[3] = {VK_F2, VK_F3, VK_F4};
    for (int k = 0; k < 3; ++k) {
        const bool down = ctrl && (GetAsyncKeyState(keys[k]) & 0x8000);
        const bool hit = down && !was[k];
        was[k] = down;
        if (!hit) continue;
        const std::wstring ini = g_dir + L"mw4vr.ini";
        const wchar_t *key;
        wchar_t b[32];
        if (k == 0) {
            key = shift ? L"edge_aa" : L"temporal_aa";
            swprintf(b, 32, L"%d", (shift ? g_aaOn : g_taOn) ? 0 : 1);
        } else if (shift) {
            int at = 0; // the step nearest to the share as it is
            for (int i = 1; i < SHARES; ++i)
                if (fabsf(shares[i] - g_taShare) < fabsf(shares[at] - g_taShare)) at = i;
            at += k == 1 ? -1 : 1;
            at = at < 0 ? 0 : at >= SHARES ? SHARES - 1 : at;
            key = L"temporal_aa_share";
            swprintf(b, 32, L"%.2f", shares[at]);
        } else {
            float s = floorf(g_taSharp * 10 + 0.5f) / 10 + (k == 1 ? -0.1f : 0.1f);
            s = s < 0 ? 0 : s > 2 ? 2 : s;
            key = L"temporal_aa_sharpen";
            swprintf(b, 32, L"%.1f", s);
        }
        WritePrivateProfileStringW(L"vr", key, b, ini.c_str());
        aaReadIni();
        wchar_t note[128];
        if (k == 0 && shift)
            swprintf(note, 128, L"Edge smoothing %s", g_aaOn ? L"on" : L"off");
        else if (!g_taOn)
            swprintf(note, 128, L"Temporal smoothing off");
        else
            swprintf(note, 128, L"Temporal smoothing on: sharpen %.1f, share %.2f", g_taSharp, g_taShare);
        noteShow(note, 2);
        Beep(k == 0 ? 800 : k == 1 ? 600 : 1000, 40);
    }
}

static bool taGfxCreate() {
    if (!g_compile || !g_dev) return false;
    if (!g_aaGfx) g_aaGfx = aaGfxCreate() ? 1 : -1; // (the vertex shader and the states are the edge filter's)
    if (g_aaGfx < 0) return false;
    ID3DBlob *code = nullptr, *err = nullptr;
    // (the call written out: tests/test_shaders.py finds it and compiles the same text with fxc)
    const HRESULT hr =
        g_compile(g_aaHlsl, sizeof(g_aaHlsl) - 1, "aa", nullptr, nullptr, "ps_time", "ps_5_0", 1 << 15, 0, &code, &err);
    if (FAILED(hr) || !code)
        logf("aa: the temporal shader failed to compile (0x%08lx): %s", hr,
             err ? (const char *)err->GetBufferPointer() : "");
    if (err) err->Release();
    if (FAILED(hr) || !code) return false;
    bool ok = SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
        g_dev, code->GetBufferPointer(), code->GetBufferSize(), nullptr, (void **)&g_taPS));
    code->Release();
    if (!ok) return false;
    code = nullptr, err = nullptr;
    const HRESULT hs = g_compile(g_aaHlsl, sizeof(g_aaHlsl) - 1, "aa", nullptr, nullptr, "ps_sharp", "ps_5_0", 1 << 15,
                                 0, &code, &err);
    if (FAILED(hs) || !code)
        logf("aa: the sharpening shader failed to compile (0x%08lx): %s", hs,
             err ? (const char *)err->GetBufferPointer() : "");
    if (err) err->Release();
    if (FAILED(hs) || !code) return false;
    ok = SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
        g_dev, code->GetBufferPointer(), code->GetBufferSize(), nullptr, (void **)&g_taSharpPS));
    code->Release();
    return ok;
}

// the shader's numbers: a buffer made anew when they change (they do when a setting does)
static bool taNumbers(float share, bool reversed, bool depth, float sharp, float cockpit, bool ways) {
    const float v[8] = {share, reversed ? 1.0f : 0.0f, depth ? 1.0f : 0.0f, sharp, cockpit, ways ? 1.0f : 0.0f, 0, 0};
    if (g_taCb && !memcmp(v, g_taCbIs, sizeof v)) return true;
    if (g_taCb) g_taCb->Release();
    g_taCb = nullptr;
    D3D11_BUFFER_DESC bd = {};
    bd.ByteWidth = sizeof v, bd.Usage = D3D11_USAGE_IMMUTABLE, bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    const D3D11_SUBRESOURCE_DATA init = {v, 0, 0};
    if (FAILED(g_dev->CreateBuffer(&bd, &init, &g_taCb)) || !g_taCb) return false;
    memcpy(g_taCbIs, v, sizeof v);
    return true;
}

// a 16 bit float picture without a type of its own is read and drawn as floats
static DXGI_FORMAT taViewFormat(DXGI_FORMAT f) {
    return f == DXGI_FORMAT_R16G16B16A16_TYPELESS ? DXGI_FORMAT_R16G16B16A16_FLOAT : f;
}

// a view of one of the renderer's textures, kept as long as the renderer hands the same texture
static ID3D11ShaderResourceView *taViewOf(ID3D11Texture2D *tex, ID3D11Texture2D *&of, ID3D11ShaderResourceView *&srv) {
    if (of == tex) return srv;
    if (srv) srv->Release();
    if (of) of->Release();
    of = tex, srv = nullptr;
    tex->AddRef();
    D3D11_TEXTURE2D_DESC d;
    tex->GetDesc(&d);
    if (d.SampleDesc.Count != 1 || d.ArraySize != 1 || !(d.BindFlags & D3D11_BIND_SHADER_RESOURCE)) return nullptr;
    D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
    sd.Format = taViewFormat(d.Format), sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MipLevels = 1;
    if (FAILED(g_dev->CreateShaderResourceView(tex, &sd, &srv))) srv = nullptr;
    return srv;
}

// an eye's two pictures of its own, as the renderer's colour
static bool taPictures(TaEye &t, const D3D11_TEXTURE2D_DESC &d) {
    if (t.tex[0] && t.w == d.Width && t.h == d.Height && t.format == d.Format) return t.rtv[1] != nullptr;
    for (int i = 0; i < 2; ++i) {
        if (t.rtv[i]) t.rtv[i]->Release();
        if (t.srv[i]) t.srv[i]->Release();
        if (t.tex[i]) t.tex[i]->Release();
        t.rtv[i] = nullptr, t.srv[i] = nullptr, t.tex[i] = nullptr;
    }
    t.w = d.Width, t.h = d.Height, t.format = d.Format, t.frame = ~0u;
    D3D11_TEXTURE2D_DESC n = d;
    n.MipLevels = 1, n.ArraySize = 1;
    n.Usage = D3D11_USAGE_DEFAULT;
    n.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    n.CPUAccessFlags = 0, n.MiscFlags = 0;
    D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
    sd.Format = taViewFormat(d.Format), sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MipLevels = 1;
    D3D11_RENDER_TARGET_VIEW_DESC rd = {};
    rd.Format = sd.Format, rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    for (int i = 0; i < 2; ++i)
        if (FAILED(g_dev->CreateTexture2D(&n, nullptr, &t.tex[i])) || !t.tex[i] ||
            FAILED(g_dev->CreateShaderResourceView(t.tex[i], &sd, &t.srv[i])) ||
            FAILED(g_dev->CreateRenderTargetView(t.tex[i], &rd, &t.rtv[i])))
            return false;
    return true;
}

// What the pixels of an eye's two pictures were. false: there are none (the filter works without).
static bool taWays(TaEye &t) {
    D3D11_TEXTURE2D_DESC n = {};
    if (t.way[0]) t.way[0]->GetDesc(&n);
    if (n.Width == t.w && n.Height == t.h) return t.wayRtv[1] != nullptr;
    for (int i = 0; i < 2; ++i) {
        if (t.wayRtv[i]) t.wayRtv[i]->Release();
        if (t.waySrv[i]) t.waySrv[i]->Release();
        if (t.way[i]) t.way[i]->Release();
        t.wayRtv[i] = nullptr, t.waySrv[i] = nullptr, t.way[i] = nullptr;
    }
    n = {t.w, t.h, 1, 1, DXGI_FORMAT_R10G10B10A2_UNORM, {1, 0}, D3D11_USAGE_DEFAULT,
         D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0};
    for (int i = 0; i < 2; ++i)
        if (FAILED(g_dev->CreateTexture2D(&n, nullptr, &t.way[i])) || !t.way[i] ||
            FAILED(g_dev->CreateShaderResourceView(t.way[i], nullptr, &t.waySrv[i])) ||
            FAILED(g_dev->CreateRenderTargetView(t.way[i], nullptr, &t.wayRtv[i]))) {
            static bool told;
            if (!told) told = true, logf("aa: no pictures for what the pixels were (%u x %u) - what moves may leave a trail", t.w, t.h);
            return false;
        }
    return true;
}

// cockpitDepth: the game's own cockpit is what is nearer than this depth (0: none of it in the picture)
void aaTemporal(const MW4FrameInfo *info, int eye, float cockpitDepth) {
    if (g_taGfx < 0 || eye < 0 || eye > 3 || !info || !g_dev) return;
    const float calm = insetCalmShare(eye); // (a coarse rim is made calm whatever temporal_aa says, and not sharpened)
    if (!g_taOn && calm <= 0) return;
    const float share = calm > 0 ? calm : g_taShare, firm = calm > 0 ? 0 : g_taSharp;
    ID3D11DeviceContext *c = info->context;
    // a cutscene (a mission's first and last pictures) is the world as well, drawn for both eyes with its ways
    const bool cutscene = info->screen == MW4_CUTSCENE;
    if (!c || !info->colour || !info->motion || (info->screen != MW4_BATTLE && !cutscene)) return;
    if (!g_taGfx) {
        g_taGfx = taGfxCreate() ? 1 : -1;
        if (g_taGfx < 0) {
            logf("aa: the temporal filter could not be set up - each eye's picture is its frame alone");
            return;
        }
    }
    TaEye &t = g_ta[eye];
    D3D11_TEXTURE2D_DESC d;
    info->colour->GetDesc(&d);
    ID3D11ShaderResourceView *colour = taViewOf(info->colour, t.colour, t.colourSrv);
    ID3D11ShaderResourceView *motion = taViewOf(info->motion, t.motion, t.motionSrv);
    const bool whole = info->arraySlice == 0 && info->width == d.Width && info->height == d.Height;
    const bool pictures = colour && motion && whole && taPictures(t, d), ways = pictures && info->depthSrv && taWays(t);
    const bool ok = pictures &&
                    taNumbers(share, info->reversedDepth != 0, info->depthSrv != nullptr, firm,
                              cockpitDepth, ways);
    if (g_taTold < 2 && (!ok || g_taTold == eye)) {
        g_taTold = ok ? g_taTold + 1 : 2;
        logf("aa: eye %d's picture before the renderer's own work on it: %ux%u of %ux%u, format %d, slice %u%s", eye,
             info->width, info->height, d.Width, d.Height, (int)d.Format, info->arraySlice,
             ok ? " - mixed with its frames before" : " - cannot be mixed with its frames before, left as it is");
    }
    if (!ok) {
        // (not asked again every frame; a cutscene's pictures say nothing of a battle's)
        if (g_taTold >= 2 && !cutscene && !(colour && motion && whole)) g_taGfx = -1;
        return;
    }
    static bool toldCutscene;
    if (cutscene && !toldCutscene) {
        toldCutscene = true;
        logf("aa: a cutscene's pictures are mixed with their frames before as well");
    }
    // no frame before to mix with (the first of a battle, or one was left out): this one is the beginning
    if (t.frame + 1 != g_frame) {
        c->CopySubresourceRegion(t.tex[t.at], 0, 0, 0, 0, info->colour, 0, nullptr);
        const float none[4] = {0.5f, 0.5f, 0, 0}; // (not known: as far as can be)
        if (ways) c->ClearRenderTargetView(t.wayRtv[t.at], none);
        t.frame = g_frame;
        return;
    }
    const int to = 1 - t.at;
    AaState st;
    st.begin(c, g_aaVS, g_taPS);
    const D3D11_VIEWPORT vp = {0, 0, (float)d.Width, (float)d.Height, 0, 1};
    ID3D11ShaderResourceView *in[5] = {colour, t.srv[t.at], motion, info->depthSrv, ways ? t.waySrv[t.at] : nullptr};
    ID3D11RenderTargetView *out[2] = {t.rtv[to], ways ? t.wayRtv[to] : nullptr};
    c->PSSetSamplers(0, 1, &g_aaSampler);
    c->PSSetConstantBuffers(0, 1, &g_taCb);
    ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 2, out, nullptr);
    ORIG(AaPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, 1, &vp);
    c->PSSetShaderResources(0, 5, in);
    aaDraw(c, 3);
    // back into the renderer's picture: sharpened, or as it is
    const bool sharp = firm > 0 && info->colourRtv;
    if (sharp) {
        ID3D11ShaderResourceView *none[5] = {};
        ID3D11RenderTargetView *rtv = info->colourRtv;
        c->PSSetShaderResources(0, 5, none); // (a picture bound to be read cannot be drawn into)
        ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 1, &rtv, nullptr);
        c->PSSetShaderResources(0, 1, &t.srv[to]);
        ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_taSharpPS, nullptr, 0);
        aaDraw(c, 3);
    }
    st.end(c);
    if (!sharp) c->CopySubresourceRegion(info->colour, 0, 0, 0, 0, t.tex[to], 0, nullptr);
    t.at = to, t.frame = g_frame;
}

// Our cockpit in a coarse picture ([vr] inset_calm=2): the renderer's motion knows nothing of it, so its pixels are
// found again by the cockpit's own place in the eye's view, in this frame and the last.
static TaEye g_taSeat[2];
void aaSeat(const MW4FrameInfo *info, int eye) {
    const float share = insetCalmShare(eye);
    if (share <= 0 || g_taGfx <= 0 || !info || !info->context || !info->colour || !info->depthSrv) return;
    if (!info->reversedDepth || info->screen != MW4_BATTLE) return;
    static ID3D11PixelShader *shader;
    static int state; // 0: not made yet, 1: ready, -1: failed
    if (!state) {
        ID3DBlob *code = nullptr, *err = nullptr;
        const HRESULT hr = g_compile(g_aaHlsl, sizeof(g_aaHlsl) - 1, "aa", nullptr, nullptr, "ps_seat", "ps_5_0", 1 << 15,
                                     0, &code, &err);
        state = SUCCEEDED(hr) && code &&
                        SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                            g_dev, code->GetBufferPointer(), code->GetBufferSize(), nullptr, (void **)&shader))
                    ? 1
                    : -1;
        logf("aa: the cockpit in the coarse pictures is mixed with its frames before%s", state > 0 ? "" : " NOT: no shader");
        if (code) code->Release();
        if (err) err->Release();
    }
    if (state < 0) return;
    ID3D11DeviceContext *c = info->context;
    TaEye &t = g_taSeat[eye];
    D3D11_TEXTURE2D_DESC d;
    info->colour->GetDesc(&d);
    ID3D11ShaderResourceView *colour = taViewOf(info->colour, t.colour, t.colourSrv);
    if (!colour || info->arraySlice != 0 || info->width != d.Width || info->height != d.Height || !taPictures(t, d))
        return;
    float v[28] = {}, front = 0, nearD = 0;
    const float *a = g_apiTan[eye]; // left, right, up, down
    const bool known = mw5SeatStep(eye, v + 8, &front, &nearD) && front > 0 && front < 1 && a[1] > a[0] && a[2] > a[3];
    if (!known || t.frame + 1 != g_frame) { // (nothing to mix with: this frame is the beginning)
        c->CopySubresourceRegion(t.tex[t.at], 0, 0, 0, 0, info->colour, 0, nullptr);
        t.frame = g_frame;
        return;
    }
    v[20] = 2 / (a[1] - a[0]), v[22] = -(a[1] + a[0]) / (a[1] - a[0]);
    v[21] = 2 / (a[2] - a[3]), v[23] = -(a[2] + a[3]) / (a[2] - a[3]);
    v[24] = front, v[25] = (1 - front) * nearD, v[26] = share;
    static ID3D11Buffer *cb;
    if (!cb) {
        D3D11_BUFFER_DESC bd = {};
        bd.ByteWidth = sizeof v, bd.Usage = D3D11_USAGE_DEFAULT, bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(g_dev->CreateBuffer(&bd, nullptr, &cb)) || !cb) return;
    }
    c->UpdateSubresource(cb, 0, nullptr, v, 0, 0);
    const int to = 1 - t.at;
    AaState st;
    st.begin(c, g_aaVS, shader);
    const D3D11_VIEWPORT vp = {0, 0, (float)d.Width, (float)d.Height, 0, 1};
    ID3D11ShaderResourceView *in[4] = {colour, t.srv[t.at], nullptr, info->depthSrv};
    c->PSSetSamplers(0, 1, &g_aaSampler);
    c->PSSetConstantBuffers(0, 1, &cb);
    ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 1, &t.rtv[to], nullptr);
    ORIG(AaPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, 1, &vp);
    c->PSSetShaderResources(0, 4, in);
    aaDraw(c, 3);
    st.end(c);
    c->CopySubresourceRegion(info->colour, 0, 0, 0, 0, t.tex[to], 0, nullptr);
    t.at = to, t.frame = g_frame;
}
