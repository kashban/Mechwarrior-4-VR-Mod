// ---------------------------------------------------------------------------------------------
// Smoothed edges in the eyes' pictures ([vr] edge_aa, on as the mod comes).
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
    if (lMax - lMin < max(0.03, lMax * 0.10)) return m;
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
)HLSL";

static int g_aaOn = 1;
static int g_aaGfx; // 0: not made yet, 1: ready, -1: failed
static ID3D11VertexShader *g_aaVS;
static ID3D11PixelShader *g_aaPS[2]; // values for a display; linear light
static ID3D11BlendState *g_aaBlend;
static ID3D11DepthStencilState *g_aaDepth;
static ID3D11RasterizerState *g_aaRaster;
static ID3D11SamplerState *g_aaSampler;
static ID3D11Texture2D *g_aaCopy; // the picture before the filter
static ID3D11ShaderResourceView *g_aaCopySrv;
static D3D11_TEXTURE2D_DESC g_aaCopyD;
static bool g_aaTold;

void aaReadIni() {
    const std::wstring p = g_dir + L"mw4vr.ini";
    const int on = GetPrivateProfileIntW(L"vr", L"edge_aa", 1, p.c_str()) != 0;
    static int told = -1; // (the settings are read again while the game runs: said once, and when it changes)
    g_aaOn = on;
    if (told != on) logf("aa: edge_aa=%d (the eyes' pictures' edges are %s)", on, on ? "smoothed" : "left as rendered");
    told = on;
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
    hr[0] = g_compile(g_aaHlsl, sizeof(g_aaHlsl) - 1, "aa", nullptr, nullptr, "vs", "vs_5_0", 1 << 15, 0, &code[0],
                      &err[0]);
    hr[1] = g_compile(g_aaHlsl, sizeof(g_aaHlsl) - 1, "aa", nullptr, nullptr, "ps", "ps_5_0", 1 << 15, 0, &code[1],
                      &err[1]);
    hr[2] = g_compile(g_aaHlsl, sizeof(g_aaHlsl) - 1, "aa", nullptr, nullptr, "ps_lin", "ps_5_0", 1 << 15, 0,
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

// the texture the picture is copied to: as the picture's, readable by a shader
static bool aaCopyFor(const D3D11_TEXTURE2D_DESC &d, DXGI_FORMAT view) {
    if (g_aaCopy && g_aaCopyD.Width == d.Width && g_aaCopyD.Height == d.Height && g_aaCopyD.Format == d.Format)
        return g_aaCopySrv != nullptr;
    if (g_aaCopySrv) g_aaCopySrv->Release();
    if (g_aaCopy) g_aaCopy->Release();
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
static void aaDraw(ID3D11DeviceContext *c, UINT n) {
    void *fn = (*(void ***)c)[VT_Ctx_Draw];
    for (int v = 0; v < HP_VARS; ++v)
        if (g_hpAddr[SL_DRAW][v] == fn && g_tr[SL_DRAW][v]) {
            ((AaPFN_Draw)g_tr[SL_DRAW][v])(c, n, 0);
            return;
        }
    ((AaPFN_Draw)fn)(c, n, 0); // not one the mod hooked
}

void aaApply(ID3D11DeviceContext *c, ID3D11Texture2D *tex) {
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

    // what is set now comes back afterwards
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
    ID3D11SamplerState *oSamp = nullptr;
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
    c->PSGetSamplers(0, 1, &oSamp);

    const float one[4] = {1, 1, 1, 1};
    const D3D11_VIEWPORT vp = {0, 0, (float)d.Width, (float)d.Height, 0, 1};
    ID3D11ShaderResourceView *none = nullptr;
    c->IASetInputLayout(nullptr);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, g_aaVS, nullptr, 0);
    ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_aaPS[linear ? 1 : 0], nullptr, 0);
    c->GSSetShader(nullptr, nullptr, 0);
    c->HSSetShader(nullptr, nullptr, 0);
    c->DSSetShader(nullptr, nullptr, 0);
    c->OMSetBlendState(g_aaBlend, one, 0xffffffff);
    c->OMSetDepthStencilState(g_aaDepth, 0);
    c->RSSetState(g_aaRaster);
    c->PSSetSamplers(0, 1, &g_aaSampler);
    c->PSSetShaderResources(0, 1, &none); // (a picture bound to be read cannot be drawn into)
    ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 1, &rtv, nullptr);
    ORIG(AaPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, 1, &vp);
    c->PSSetShaderResources(0, 1, &g_aaCopySrv);
    aaDraw(c, 3);
    c->PSSetShaderResources(0, 1, &none);

    // back
    ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 8, oRT, oDSV);
    if (oVPN) ORIG(AaPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, oVPN, oVP);
    c->PSSetShaderResources(0, 1, &oSRV);
    c->PSSetSamplers(0, 1, &oSamp);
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
    IUnknown *rel[] = {oDSV, oBlend, oDS, oRS, oIL, oVS, oPS, oGS, oHS, oDom, oSRV, oSamp, rtv};
    for (IUnknown *u : rel)
        if (u) u->Release();
}
