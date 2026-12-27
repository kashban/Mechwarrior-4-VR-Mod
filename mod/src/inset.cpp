// ---------------------------------------------------------------------------------------------
// The eyes' middle drawn finer than their rim ([vr] inset=1; off as the mod comes).
//
// A headset's lens is sharp in its middle, and the pilot looks there most of the time. mw4hook's interface (the
// build of 2026-12-18 on) takes four views in a frame: here each eye's whole view as a coarse picture, and its
// middle once more as a finer one. The two are put together in the image the headset gets, which is as fine as the
// middle's picture all over: the middle lies in it pixel on pixel, the rim is the coarse picture made larger, and
// between the two lies a soft edge. What it is for is a headset on its own (the game in Wine on a Quest 3), where
// the graphics chip has no pixels to give away.
//   inset_height: the middle's picture, lines (its width goes with it)
//   inset_share:  how much of the view it spans on each axis, 0.2 to 0.8 (by the tangents)
//   render_height: the coarse picture's lines, as without the inset
// The three may be changed while the game runs (inset_height=0: no middle, the coarse picture alone); the headset's
// image keeps the size it was made with. inset_wide: the coarse picture's lines in place of render_height's.
//   inset_out:    the headset's image, lines (0: as fine as the middle all over): above what the headset shows, every
//                 pixel is only work. Made at the start; a smaller value then uses a part of it, at once
//   inset_auto:   pictures a second (0: not). Where the graphics chip cannot keep to them the middle's picture is
//                 made smaller, in steps down to half its lines, and larger again when there is room (core.h)
//   inset_auto_min: ... and no smaller than so many per cent of its lines (50; the steps are 100, 80, 64, 50)
//   inset_calm:   the rim made calm - what flickers is seen best beside where one looks. 0: not; 1: it is not
//                 sharpened, and made larger by a smooth curve in place of straight lines; 2 (as it comes): mixed
//                 with its frames before as well, the world and the cockpit each by its own way (aa.cpp)
//   inset_calm_share: how much of a new frame is mixed in, 0.02 to 1 (0.1): the less, the calmer and the softer
// Not with world_turn (its thread carries pictures of one kind on), nor on the fixed screen (tracking=0).

#include "mod.h"

static const char g_inHlsl[] = R"HLSL(
Texture2D wide : register(t0);
Texture2D fine : register(t1);
Texture2D<float> wideCk : register(t2); // ([vr] turn_between: what of the pictures is the cockpit's)
Texture2D<float> fineCk : register(t3);
SamplerState s : register(s0);
cbuffer P : register(b0) {
    float4 rect; // the middle's place in the whole: left, top, its width and height, parts of it
    float4 more; // x: the whole is made larger by a smooth curve; y: the cockpit's share goes into the alpha
    float4 q;    // xy: one over the whole's pixels; z: the soft edge, a part of the middle's side; w: the middle is there
};
float4 vs(uint id : SV_VertexID) : SV_Position {
    return float4(float(id & 1) * 4 - 1, 1 - float(id >> 1) * 4, 0, 1);
}
// The coarse picture between its pixels by the cubic B-spline (no corner shows at a pixel's rim, and what stands in
// one pixel alone is spread over its neighbours): 16 pixels read as 4 means.
float3 smoothed(float2 uv) {
    float w, h;
    wide.GetDimensions(w, h);
    const float2 size = float2(w, h), at = uv * size - 0.5, f = frac(at), b = floor(at) + 0.5;
    const float2 g = 1 - f;
    const float2 w0 = g * g * g / 6, w1 = (4 - 3 * f * f * (2 - f)) / 6, w3 = f * f * f / 6, w2 = 1 - w0 - w1 - w3;
    const float2 s0 = w0 + w1, s1 = w2 + w3;
    const float2 p0 = (b - 1 + w1 / s0) / size, p1 = (b + 1 + w3 / s1) / size;
    return (wide.SampleLevel(s, p0, 0).rgb * s0.x + wide.SampleLevel(s, float2(p1.x, p0.y), 0).rgb * s1.x) * s0.y +
           (wide.SampleLevel(s, float2(p0.x, p1.y), 0).rgb * s0.x + wide.SampleLevel(s, p1, 0).rgb * s1.x) * s1.y;
}
float4 ps(float4 pos : SV_Position) : SV_Target {
    const float2 uv = pos.xy * q.xy;
    const float2 at = (uv - rect.xy) / rect.zw;
    const float2 rim = min(at, 1 - at); // how far inside the middle; below 0: outside
    const float k = q.w * smoothstep(0, q.z, min(rim.x, rim.y));
    // (each picture is read only where it shows)
    float3 c = 0;
    [branch] if (k < 1) {
        [branch] if (more.x > 0.5) c = smoothed(uv);
        else c = wide.SampleLevel(s, uv, 0).rgb;
    }
    [branch] if (k > 0) c = lerp(c, fine.SampleLevel(s, at, 0).rgb, k);
    float a = 1;
    [branch] if (more.y > 0.5) {
        a = wideCk.SampleLevel(s, uv, 0);
        [branch] if (k > 0) a = lerp(a, fineCk.SampleLevel(s, at, 0), k);
    }
    return float4(c, a);
}
)HLSL";

struct InPic {
    ID3D11Texture2D *tex = nullptr;
    ID3D11ShaderResourceView *srv = nullptr;
};
static InPic g_inPic[4]; // the left and right eye's whole view, then their middles
static bool g_inOn;      // sizes are found and pictures made: the frame's eyes are drawn this way
static UINT g_inW, g_inH; // the coarse picture
static UINT g_inFineW, g_inFineH;
static UINT g_inSpanW, g_inSpanH; // what the middle covers of the headset's image, pixels
static UINT g_inOutW, g_inOutH; // the headset's image
static UINT g_inUseW, g_inUseH; // ... the part of it that is drawn and handed over, from its upper left corner
static unsigned g_inDone;       // the views the renderer finished in this frame, a bit each
static float g_inRect[2][4];    // each eye's middle: left, top, width, height, parts of the whole
static ID3D11VertexShader *g_inVS;
static ID3D11PixelShader *g_inPS;
static ID3D11SamplerState *g_inSampler;
static ID3D11RasterizerState *g_inRaster;
static ID3D11DepthStencilState *g_inDepth;
static ID3D11Buffer *g_inCb[2];
static float g_inCbIs[2][12];
static int g_inCalm; // [vr] inset_calm
static float g_inCalmShare = 0.1f;

bool insetOn() { return g_inOn; }

// the format that holds the picture's encoded values as they are, whatever type it has
static DXGI_FORMAT inPlain(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    default:
        return DXGI_FORMAT_UNKNOWN;
    }
}

DXGI_FORMAT insetPlain(DXGI_FORMAT f) { return inPlain(f); }

static bool inGfxCreate() {
    if (!g_compile || !g_dev) return false;
    ID3DBlob *code[2] = {}, *err[2] = {};
    // (each call written out: tests/test_shaders.py finds them and compiles the same text with fxc)
    HRESULT hr[2];
    hr[0] = g_compile(g_inHlsl, sizeof(g_inHlsl) - 1, "inset", nullptr, nullptr, "vs", "vs_5_0", 1 << 15, 0, &code[0],
                      &err[0]);
    hr[1] = g_compile(g_inHlsl, sizeof(g_inHlsl) - 1, "inset", nullptr, nullptr, "ps", "ps_5_0", 1 << 15, 0, &code[1],
                      &err[1]);
    bool ok = true;
    for (int i = 0; i < 2; ++i) {
        if (FAILED(hr[i]) || !code[i]) {
            logf("inset: shader %d failed to compile (0x%08lx): %s", i, hr[i],
                 err[i] ? (const char *)err[i]->GetBufferPointer() : "");
            ok = false;
        }
        if (err[i]) err[i]->Release();
    }
    // (the device's own functions: these are not the game's shaders)
    if (ok)
        ok = SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreateVertexShader)(
                 g_dev, code[0]->GetBufferPointer(), code[0]->GetBufferSize(), nullptr, (void **)&g_inVS)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, (void **)&g_inPS));
    for (ID3DBlob *b : code)
        if (b) b->Release();
    if (!ok) return false;
    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID, rd.CullMode = D3D11_CULL_NONE, rd.DepthClipEnable = TRUE;
    D3D11_DEPTH_STENCIL_DESC dd = {};
    return SUCCEEDED(g_dev->CreateSamplerState(&sd, &g_inSampler)) &&
           SUCCEEDED(g_dev->CreateRasterizerState(&rd, &g_inRaster)) &&
           SUCCEEDED(g_dev->CreateDepthStencilState(&dd, &g_inDepth));
}

static bool inPicture(InPic &p, UINT w, UINT h, DXGI_FORMAT plain) {
    D3D11_TEXTURE2D_DESC d = {};
    d.Width = w, d.Height = h, d.MipLevels = 1, d.ArraySize = 1;
    d.Format = plain == DXGI_FORMAT_B8G8R8A8_UNORM ? DXGI_FORMAT_B8G8R8A8_TYPELESS : DXGI_FORMAT_R8G8B8A8_TYPELESS;
    d.SampleDesc.Count = 1, d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(g_dev->CreateTexture2D(&d, nullptr, &p.tex)) || !p.tex) return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
    sd.Format = plain, sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MipLevels = 1;
    return SUCCEEDED(g_dev->CreateShaderResourceView(p.tex, &sd, &p.srv)) && p.srv;
}

static void inDrop(InPic &p) {
    if (p.srv) p.srv->Release();
    if (p.tex) p.tex->Release();
    p = InPic{};
}

static float inShare(const std::wstring &ini) {
    wchar_t b[32];
    GetPrivateProfileStringW(L"vr", L"inset_share", L"0.4", b, 32, ini.c_str());
    const float share = (float)_wtof(b);
    return share >= 0.2f && share <= 0.8f ? share : 0.4f;
}

static void inCalmRead(const std::wstring &ini) {
    const int calm = GetPrivateProfileIntW(L"vr", L"inset_calm", 2, ini.c_str());
    wchar_t b[32];
    GetPrivateProfileStringW(L"vr", L"inset_calm_share", L"0.1", b, 32, ini.c_str());
    const float s = (float)_wtof(b), share = s >= 0.02f && s <= 1 ? s : 0.1f;
    static bool told;
    if (!told || calm != g_inCalm || share != g_inCalmShare)
        logf("inset: frame %u: inset_calm=%d, a new frame's share %.2f", g_frame, calm, share);
    told = true, g_inCalm = calm, g_inCalmShare = share;
}
float insetCalmShare(int view) { return g_inOn && g_inCalm >= 2 && (view == 0 || view == 1) ? g_inCalmShare : 0; }

static DXGI_FORMAT g_inFormat;
static McInsetAuto g_inAuto;
static float g_inWant; // [vr] inset_auto, ms a frame
static bool g_inAnew; // ... at the next frame's beginning
static bool g_inResized; // ... with the settings as they are: the middle has another size
void insetRead() { g_inAnew = g_inOn; }
static UINT g_inAskW, g_inAskF; // the lines asked for: the whole, the middle
static float g_inAskShare;
// [vr] inset_out read again: within the image made at the start, a smaller part of it is used from now on
static void inOutRead(const std::wstring &ini) {
    const UINT ask = GetPrivateProfileIntW(L"vr", L"inset_out", 0, ini.c_str());
    const UINT h = (ask >= 600 && ask < g_inOutH ? ask : g_inOutH) & ~1u;
    if (h == g_inUseH) return;
    g_inUseH = h, g_inUseW = (UINT)((float)g_inOutW * (float)h / (float)g_inOutH + 0.5f) & ~1u;
    logf("inset: frame %u: %u x %u of the headset's %u x %u are used", g_frame, g_inUseW, g_inUseH, g_inOutW, g_inOutH);
}
void insetUsed(UINT *w, UINT *h) {
    if (g_inOn && g_inUseW && g_inUseH) *w = g_inUseW, *h = g_inUseH;
}
static void inAutoRead(const std::wstring &ini) {
    const int fps = GetPrivateProfileIntW(L"vr", L"inset_auto", 0, ini.c_str());
    const float want = fps >= 20 && fps <= 144 ? 1000.0f / (float)fps : 0;
    const int last = mcInsetLast((int)GetPrivateProfileIntW(L"vr", L"inset_auto_min", 50, ini.c_str()));
    if (want == g_inWant && last == g_inAuto.last) return;
    g_inWant = want, g_inAuto = McInsetAuto{}, g_inAuto.last = last;
    logf("inset: frame %u: inset_auto=%d, no less than %.0f %% (the middle %s)", g_frame, fps, 100 * mcInsetScale(last),
         want > 0 ? "is made smaller where the graphics chip cannot keep to that" : "keeps its size");
}
static void inResize(bool read) {
    const std::wstring ini = g_dir + L"mw4vr.ini";
    static const float aspect = (float)g_inW / (float)g_inH;
    static const UINT wide0 = g_inH;
    if (read) inCalmRead(ini), inAutoRead(ini), inOutRead(ini);
    if (read) {
        g_inAskW = GetPrivateProfileIntW(L"vr", L"inset_wide", 0, ini.c_str());
        g_inAskF = GetPrivateProfileIntW(L"vr", L"inset_height", 1000, ini.c_str());
        g_inAskShare = inShare(ini);
    }
    UINT wide = g_inAskW;
    if (wide < 200 || wide > 3000) wide = wide0;
    UINT fine = g_inAskF;
    if (fine && (fine < 200 || fine > 3000)) fine = 1000;
    if (g_inWant > 0) fine = (UINT)((float)fine * mcInsetScale(g_inAuto.step));
    const float share = g_inAskShare;
    const UINT h = wide & ~1u, w = (UINT)((float)h * aspect + 0.5f) & ~1u, fh = fine & ~1u,
               fw = (UINT)((float)fh * aspect + 0.5f) & ~1u;
    g_inSpanW = (UINT)((float)g_inOutW * share + 0.5f) & ~1u, g_inSpanH = (UINT)((float)g_inOutH * share + 0.5f) & ~1u;
    const bool same = w == g_inW && h == g_inH, sameFine = fw == g_inFineW && fh == g_inFineH;
    for (int i = 0; i < 4; ++i) {
        if (i < 2 ? same : sameFine) continue;
        inDrop(g_inPic[i]);
        if (i >= 2 && !fh) continue;
        if (!inPicture(g_inPic[i], i < 2 ? w : fw, i < 2 ? h : fh, g_inFormat))
            logf("inset: picture %d could NOT be made anew", i);
    }
    g_inW = w, g_inH = h, g_inFineW = fw, g_inFineH = fh;
    static float shareWas;
    if (!same || !sameFine || share != shareWas)
        logf("inset: frame %u: the whole view is drawn %u x %u, its middle (%.0f %% of each side) %u x %u", g_frame, w, h,
             share * 100, fw, fh);
    shareWas = share;
}

void insetPace(float waitMs) {
    static LONGLONG was;
    static unsigned frame;
    const LONGLONG now = perfNow();
    const float ms = was && frame + 1 == g_frame ? (float)((double)(now - was) * 1000.0 / (double)perfFreq()) : 0;
    was = now, frame = g_frame;
    if (!g_inOn || g_inWant <= 0 || !g_inFineH || !ms) return;
    if (costRuns()) { // (a measuring run compares whole sizes)
        if (g_inAuto.step) g_inAuto.step = 0, g_inResized = true;
        return;
    }
    const int old = g_inAuto.step;
    if (!mcInsetPace(g_inAuto, ms, waitMs, g_inWant)) return;
    static unsigned told;
    if (told++ < 200)
        logf("inset: frame %u: the graphics chip has %s - the middle at %.0f %% of its lines", g_frame,
             g_inAuto.step > old ? "too much to do" : "room", 100 * mcInsetScale(g_inAuto.step));
    g_inResized = true;
}

void insetSize(UINT *w, UINT *h, DXGI_FORMAT format) {
    static bool done;
    if (done) return;
    done = true;
    const std::wstring ini = g_dir + L"mw4vr.ini";
    if (!GetPrivateProfileIntW(L"vr", L"inset", 0, ini.c_str())) return;
    if (!apiFourViews()) {
        logf("inset: this build of the renderer takes two views and no more - the eyes are drawn as without it");
        return;
    }
    const UINT fine = GetPrivateProfileIntW(L"vr", L"inset_height", 1000, ini.c_str());
    const float share = inShare(ini);
    const DXGI_FORMAT plain = inPlain(format);
    if (fine < 256 || fine > 3000 || !*w || !*h || plain == DXGI_FORMAT_UNKNOWN) {
        logf("inset: %u lines for the middle, pictures of %u x %u, format %d - that cannot be drawn, left out", fine, *w,
             *h, (int)format);
        return;
    }
    unsigned fh = fine & ~1u, fw = ((unsigned)((float)fh * (float)*w / (float)*h + 0.5f)) & ~1u;
    unsigned oh = mcInsetWhole(&fh, share), ow = mcInsetWhole(&fw, share);
    const UINT out = GetPrivateProfileIntW(L"vr", L"inset_out", 0, ini.c_str());
    if (out >= 800 && out <= 4096) ow = (unsigned)((float)ow * (float)out / (float)oh + 0.5f) & ~1u, oh = out & ~1u;
    if (!inGfxCreate()) {
        logf("inset: the pictures cannot be put together - the eyes are drawn as without it");
        return;
    }
    for (int i = 0; i < 4; ++i)
        if (!inPicture(g_inPic[i], i < 2 ? *w : fw, i < 2 ? *h : fh, plain)) {
            logf("inset: picture %d could NOT be made - the eyes are drawn as without it", i);
            return;
        }
    g_inW = *w, g_inH = *h, g_inFineW = fw, g_inFineH = fh, g_inOutW = g_inUseW = ow, g_inOutH = g_inUseH = oh;
    g_inSpanW = (UINT)((float)ow * share + 0.5f) & ~1u, g_inSpanH = (UINT)((float)oh * share + 0.5f) & ~1u;
    g_inFormat = plain;
    *w = ow, *h = oh;
    inCalmRead(ini);
    g_inOn = g_inAnew = true; // (the other settings: at the next frame's beginning)
    logf("inset: an eye's whole view is drawn %u x %u, its middle (%.0f %% of each side) %u x %u - put together "
         "%u x %u; %.2f million pixels an eye drawn in place of %.2f",
         g_inW, g_inH, share * 100, fw, fh, ow, oh, ((double)g_inW * g_inH + (double)fw * fh) / 1e6,
         (double)ow * oh / 1e6);
}

int insetViews(MW4Eye *eyes) {
    g_inDone = 0;
    if (!g_inOn) return 2;
    if (g_inAnew || g_inResized) {
        const bool read = g_inAnew;
        g_inAnew = g_inResized = false;
        inResize(read);
    }
    const bool fine = g_inPic[2].srv && g_inPic[3].srv;
    for (int e = 0; e < 2; ++e) {
        const float *t = g_apiTan[e]; // left, right, up, down
        float *n = g_apiTan[e + 2];
        const unsigned x = mcInsetAt(t[0], t[1], g_inSpanW, g_inOutW), y = mcInsetAt(-t[2], -t[3], g_inSpanH, g_inOutH);
        float *r = g_inRect[e];
        r[0] = (float)x / (float)g_inOutW, r[1] = (float)y / (float)g_inOutH;
        r[2] = (float)g_inSpanW / (float)g_inOutW, r[3] = (float)g_inSpanH / (float)g_inOutH;
        n[0] = t[0] + (t[1] - t[0]) * r[0], n[1] = t[0] + (t[1] - t[0]) * (r[0] + r[2]);
        n[2] = t[2] + (t[3] - t[2]) * r[1], n[3] = t[2] + (t[3] - t[2]) * (r[1] + r[3]);
        eyes[e].colour = g_inPic[e].tex, eyes[e].arraySlice = 0;
        MW4Eye &f = eyes[e + 2];
        f = eyes[e];
        f.colour = g_inPic[e + 2].tex;
        f.tanLeft = n[0], f.tanRight = n[1], f.tanUp = n[2], f.tanDown = n[3];
    }
    return fine ? 4 : 2;
}

void insetDone(int eye) {
    if (eye >= 0 && eye < 4) g_inDone |= 1u << eye;
}

void insetCompose(ID3D11DeviceContext *c, ID3D11Texture2D *left, ID3D11Texture2D *right) {
    if (!g_inOn || !c || !left || !right) return;
    if ((g_inDone & 3) != 3) return; // (no eyes drawn: the frame is a flat one)
    const bool fine = g_inDone == 15;
    static unsigned told;
    if (!fine && g_inPic[2].srv && told++ < 4) logf("inset: frame %u: the renderer drew no middles (views done: %x)", g_frame, g_inDone);
    // the edges are smoothed in each picture as it was drawn: put together, the coarse one's steps are wider than
    // the filter looks
    for (int i = 0; i < (fine ? 4 : 2); ++i) aaApply(c, g_inPic[i].tex, i >= 2 || g_inCalm < 1);
    gpuMark(c, "edges smoothed");
    ID3D11Texture2D *out[2] = {left, right};
    for (int e = 0; e < 2; ++e) {
        ID3D11ShaderResourceView *ck[2] = {};
        const bool masks = betweenMasks(e, fine, ck);
        const float *r = g_inRect[e];
        const float v[12] = {r[0], r[1], r[2], r[3], g_inCalm >= 1 ? 1.0f : 0.0f, masks ? 1.0f : 0.0f, 0, 0, 1.0f / (float)g_inUseW, 1.0f / (float)g_inUseH, 0.12f,
                            fine ? 1.0f : 0.0f};
        if (!g_inCb[e] || memcmp(v, g_inCbIs[e], sizeof v) != 0) {
            if (g_inCb[e]) g_inCb[e]->Release();
            g_inCb[e] = nullptr;
            D3D11_BUFFER_DESC bd = {};
            bd.ByteWidth = sizeof v, bd.Usage = D3D11_USAGE_IMMUTABLE, bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            const D3D11_SUBRESOURCE_DATA init = {v, 0, 0};
            if (FAILED(g_dev->CreateBuffer(&bd, &init, &g_inCb[e])) || !g_inCb[e]) return;
            memcpy(g_inCbIs[e], v, sizeof v);
        }
        D3D11_TEXTURE2D_DESC d;
        out[e]->GetDesc(&d);
        D3D11_RENDER_TARGET_VIEW_DESC rd = {};
        rd.Format = inPlain(d.Format), rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        ID3D11RenderTargetView *rtv = nullptr;
        if (FAILED(g_dev->CreateRenderTargetView(out[e], &rd, &rtv)) || !rtv) {
            static bool toldRtv;
            if (!toldRtv) logf("inset: the headset's image (format %d) cannot be drawn into", (int)d.Format);
            toldRtv = true;
            return;
        }
        // (a callback of the renderer's begins with nothing bound, and the renderer puts its own state back after it)
        c->ClearState();
        const D3D11_VIEWPORT vp = {0, 0, (float)g_inUseW, (float)g_inUseH, 0, 1};
        ID3D11ShaderResourceView *srv[4] = {g_inPic[e].srv, g_inPic[e + 2].srv, ck[0], ck[1]};
        c->OMSetRenderTargets(1, &rtv, nullptr);
        c->OMSetDepthStencilState(g_inDepth, 0);
        c->RSSetState(g_inRaster);
        c->RSSetViewports(1, &vp);
        c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, g_inVS, nullptr, 0);
        ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_inPS, nullptr, 0);
        c->PSSetConstantBuffers(0, 1, &g_inCb[e]);
        c->PSSetSamplers(0, 1, &g_inSampler);
        c->PSSetShaderResources(0, 4, srv);
        aaDraw(c, 3);
        c->ClearState();
        rtv->Release();
    }
    static bool toldOk;
    if (!toldOk && fine) {
        toldOk = true;
        logf("inset: frame %u: the eyes' pictures are put together from four views", g_frame);
    }
}
