// ---------------------------------------------------------------------------------------------
// A picture between two of the game's ([vr] turn_between=1; 0 as the mod comes).
//
// Where the game makes 36 pictures a second and the headset shows 72, every picture stands twice, and while the mech turns the
// eye, which follows the world, sees each edge of it doubled. [vr] world_turn cures that on a PC with a thread and a device
// of its own, one picture every period of the headset. A headset on its own has no room for that. Here the game's thread
// itself hands over one picture more, about half way between two frames: the last one once more, its world turned half
// of what the mech has turned since - which is known by then, the next frame's camera is there already -, the cockpit
// and the HUD where they were. Nothing turned, nothing drawn.
//
// What stays where it is is told by the alpha of the eyes' pictures: the cockpit by its depth (a mask of each of the
// renderer's views, taken here, put together with the pictures by inset.cpp), the HUD by its own (rec.cpp blends it in).
// Needs the inset ([vr] inset) and the HUD in the eyes' pictures ([vr] layers_in_eyes). The frame's side of it: vr.cpp,
// vrApiBetween.

#include "mod.h"

static const char g_btHlsl[] = R"HLSL(
Texture2D<float4> t : register(t0);
SamplerState s : register(s0);
cbuffer P : register(b0) {
    float4 m0, m1, m2; // the turn back: where a ray of the picture shown lay in the picture as it was drawn
    float4 tn;         // the view: left, right, up, down
    float4 k;          // xy: the part of the image that is used; mask: x the cockpit's nearest depth, y: nearer is larger,
                       // z: how many pixels wider than the cockpit
};
struct V {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};
V vs(uint id : SV_VertexID) {
    V o;
    o.uv = float2(float(id & 1) * 2, float(id >> 1) * 2);
    o.pos = float4(o.uv.x * 2 - 1, 1 - o.uv.y * 2, 0, 1);
    return o;
}
float ps_mask(V i) : SV_Target {
    // (The cockpit's edge is smoothed and, outside the middle, made larger by a soft curve: some of it lies beside the
    // places its depth tells. Left to the world it went along with the turn, a thin line beside every edge.)
    uint w, h;
    t.GetDimensions(w, h);
    const int2 last = int2(w, h) - 1;
    const int n = (int)k.z;
    for (int y = -n; y <= n; ++y)
        for (int x = -n; x <= n; ++x) {
            const float d = t.Load(int3(clamp(int2(i.pos.xy) + int2(x, y), 0, last), 0)).r;
            if (k.y > 0.5 ? d > k.x : d < k.x) return 1.0;
        }
    return 0.0;
}
float4 ps(V i) : SV_Target {
    const float4 here = t.SampleLevel(s, i.uv * k.xy, 0);
    const float stay = saturate(here.a * 4);
    [branch] if (stay > 0.99) return here;
    const float3 d = float3(lerp(tn.x, tn.y, i.uv.x), lerp(tn.z, tn.w, i.uv.y), -1);
    const float3 r = float3(dot(m0.xyz, d), dot(m1.xyz, d), dot(m2.xyz, d));
    const float2 uv = float2((r.x / -r.z - tn.x) / (tn.y - tn.x), (r.y / -r.z - tn.z) / (tn.w - tn.z));
    const float4 from = t.SampleLevel(s, saturate(uv) * k.xy, 0);
    // (behind the cockpit and the HUD nothing is known of the world: where the turn would bring that up, the picture
    // stays as it was. A letter's soft rim counts whole: a quarter of it in the world's place stood there as its shadow)
    return float4(lerp(lerp(from.rgb, here.rgb, saturate(from.a * 4)), here.rgb, stay), 1);
}
)HLSL";

static ID3D11VertexShader *g_btVS;
static ID3D11PixelShader *g_btPS, *g_btMaskPS;
static ID3D11SamplerState *g_btSampler;
static ID3D11RasterizerState *g_btRaster;
static ID3D11DepthStencilState *g_btDepth;
static ID3D11Buffer *g_btCb;
static int g_btState; // 0: not made yet, 1: ready, -1: failed

struct BtMask {
    ID3D11Texture2D *tex = nullptr;
    ID3D11RenderTargetView *rtv = nullptr;
    ID3D11ShaderResourceView *srv = nullptr;
    UINT w = 0, h = 0;
    unsigned frame = ~0u;
};
static BtMask g_btMask[4];

bool betweenOn() {
    static int on = -1;
    if (on < 0) on = GetPrivateProfileIntW(L"vr", L"turn_between", 0, (g_dir + L"mw4vr.ini").c_str()) != 0;
    return on && g_btState >= 0 && insetOn();
}

static bool btCreate() {
    if (!g_compile || !g_dev) return false;
    ID3DBlob *code[3] = {}, *err[3] = {};
    // (each call written out: tests/test_shaders.py finds them and compiles the same text with fxc)
    HRESULT hr[3];
    hr[0] = g_compile(g_btHlsl, sizeof(g_btHlsl) - 1, "between", nullptr, nullptr, "vs", "vs_5_0", 1 << 15, 0, &code[0],
                      &err[0]);
    hr[1] = g_compile(g_btHlsl, sizeof(g_btHlsl) - 1, "between", nullptr, nullptr, "ps", "ps_5_0", 1 << 15, 0, &code[1],
                      &err[1]);
    hr[2] = g_compile(g_btHlsl, sizeof(g_btHlsl) - 1, "between", nullptr, nullptr, "ps_mask", "ps_5_0", 1 << 15, 0, &code[2],
                      &err[2]);
    bool ok = true;
    for (int i = 0; i < 3; ++i) {
        if (FAILED(hr[i]) || !code[i]) {
            logf("between: shader %d failed to compile (0x%08lx): %s", i, hr[i],
                 err[i] ? (const char *)err[i]->GetBufferPointer() : "");
            ok = false;
        }
        if (err[i]) err[i]->Release();
    }
    // (the device's own functions: these are not the game's shaders)
    if (ok)
        ok = SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreateVertexShader)(
                 g_dev, code[0]->GetBufferPointer(), code[0]->GetBufferSize(), nullptr, (void **)&g_btVS)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, (void **)&g_btPS)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[2]->GetBufferPointer(), code[2]->GetBufferSize(), nullptr, (void **)&g_btMaskPS));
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
    D3D11_BUFFER_DESC bd = {};
    bd.ByteWidth = 20 * sizeof(float), bd.Usage = D3D11_USAGE_DEFAULT, bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    return SUCCEEDED(g_dev->CreateSamplerState(&sd, &g_btSampler)) && SUCCEEDED(g_dev->CreateRasterizerState(&rd, &g_btRaster)) &&
           SUCCEEDED(g_dev->CreateDepthStencilState(&dd, &g_btDepth)) && SUCCEEDED(g_dev->CreateBuffer(&bd, nullptr, &g_btCb));
}
static bool btReady() {
    if (g_btState) return g_btState > 0;
    g_btState = btCreate() ? 1 : -1;
    logf("between: [vr] turn_between - a picture between two of the game's while the mech turns%s",
         g_btState > 0 ? "" : " NOT: the shaders could not be made");
    return g_btState > 0;
}

// one triangle over all of rt (a callback of the renderer's begins with nothing bound, and the renderer puts its own state
// back after it)
static void btDraw(ID3D11DeviceContext *c, ID3D11PixelShader *ps, ID3D11RenderTargetView *rt, ID3D11ShaderResourceView *srv,
                   UINT w, UINT h, const float *cb) {
    c->UpdateSubresource(g_btCb, 0, nullptr, cb, 0, 0);
    c->ClearState();
    const D3D11_VIEWPORT vp = {0, 0, (float)w, (float)h, 0, 1};
    c->OMSetRenderTargets(1, &rt, nullptr);
    c->OMSetDepthStencilState(g_btDepth, 0);
    c->RSSetState(g_btRaster);
    c->RSSetViewports(1, &vp);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, g_btVS, nullptr, 0);
    ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, ps, nullptr, 0);
    c->PSSetConstantBuffers(0, 1, &g_btCb);
    c->PSSetSamplers(0, 1, &g_btSampler);
    c->PSSetShaderResources(0, 1, &srv);
    aaDraw(c, 3);
    c->ClearState();
}

void betweenMask(ID3D11DeviceContext *c, int view, ID3D11ShaderResourceView *depth, bool reversed, float nearD, bool seated) {
    if (view < 0 || view > 3 || !betweenOn() || !seated || !c || !depth || !btReady()) return;
    ID3D11Resource *res = nullptr;
    ID3D11Texture2D *z = nullptr;
    depth->GetResource(&res);
    if (res) res->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&z), res->Release();
    if (!z) return;
    D3D11_TEXTURE2D_DESC d;
    z->GetDesc(&d);
    z->Release();
    static bool told;
    if (!told) logf("between: the depth of view %d is %u x %u, format %d, %u samples", view, d.Width, d.Height, (int)d.Format, d.SampleDesc.Count);
    told = true;
    if (d.SampleDesc.Count != 1) return;
    BtMask &m = g_btMask[view];
    if (m.w != d.Width || m.h != d.Height) {
        if (m.srv) m.srv->Release();
        if (m.rtv) m.rtv->Release();
        if (m.tex) m.tex->Release();
        m = BtMask{};
        D3D11_TEXTURE2D_DESC t = {};
        t.Width = d.Width, t.Height = d.Height, t.MipLevels = 1, t.ArraySize = 1, t.Format = DXGI_FORMAT_R8_UNORM;
        t.SampleDesc.Count = 1, t.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(g_dev->CreateTexture2D(&t, nullptr, &m.tex)) || FAILED(g_dev->CreateRenderTargetView(m.tex, nullptr, &m.rtv)) ||
            FAILED(g_dev->CreateShaderResourceView(m.tex, nullptr, &m.srv))) {
            logf("between: no mask of %u x %u - left out", d.Width, d.Height);
            g_btState = -1;
            return;
        }
        m.w = d.Width, m.h = d.Height;
    }
    // (our own cockpit lies at 0.92 of the depth range and nearer, the game's own by its distance: as mask.cpp has it)
    const float edge = mw5Active() ? 0.8f : nearD / maskRange();
    const float cb[20] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, reversed ? edge : 1 - edge, reversed ? 1.0f : 0.0f, view < 2 ? 2.0f : 1.0f, 0};
    btDraw(c, g_btMaskPS, m.rtv, depth, m.w, m.h, cb);
    m.frame = g_frame;
}

bool betweenMasks(int eye, bool fine, ID3D11ShaderResourceView **two) {
    if (eye < 0 || eye > 1 || !betweenOn() || g_btMask[eye].frame != g_frame || (fine && g_btMask[eye + 2].frame != g_frame))
        return false;
    two[0] = g_btMask[eye].srv, two[1] = fine ? g_btMask[eye + 2].srv : nullptr;
    return true;
}

bool betweenDraw(ID3D11DeviceContext *c, ID3D11Texture2D *from, ID3D11Texture2D *to, const float *rows, const float *tn,
                 UINT w, UINT h) {
    if (!c || !from || !to || !btReady()) return false;
    // (the runtime's images, a handful for the session: their views are kept)
    static std::unordered_map<ID3D11Texture2D *, ID3D11ShaderResourceView *> srvs;
    static std::unordered_map<ID3D11Texture2D *, ID3D11RenderTargetView *> rtvs;
    D3D11_TEXTURE2D_DESC d;
    ID3D11ShaderResourceView *&srv = srvs[from];
    if (!srv) {
        from->GetDesc(&d);
        D3D11_SHADER_RESOURCE_VIEW_DESC v = {};
        v.Format = insetPlain(d.Format), v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, v.Texture2D.MipLevels = 1;
        g_dev->CreateShaderResourceView(from, &v, &srv);
    }
    ID3D11RenderTargetView *&rtv = rtvs[to];
    if (!rtv) {
        to->GetDesc(&d);
        D3D11_RENDER_TARGET_VIEW_DESC v = {};
        v.Format = insetPlain(d.Format), v.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        g_dev->CreateRenderTargetView(to, &v, &rtv);
    }
    if (!srv || !rtv) {
        logf("between: the headset's images cannot be %s - left out", srv ? "drawn into" : "read");
        g_btState = -1;
        return false;
    }
    from->GetDesc(&d);
    float cb[20];
    memcpy(cb, rows, 12 * sizeof(float));
    memcpy(cb + 12, tn, 4 * sizeof(float));
    cb[16] = (float)w / (float)d.Width, cb[17] = (float)h / (float)d.Height, cb[18] = cb[19] = 0;
    btDraw(c, g_btPS, rtv, srv, w, h, cb);
    return true;
}
