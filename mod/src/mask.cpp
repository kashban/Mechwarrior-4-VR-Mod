// ---------------------------------------------------------------------------------------------
// The cockpit's mask: which pixels of an eye's picture are the cockpit's. With [vr] world_turn (vr.cpp) the eyes'
// picture is turned on with the mech between the game's frames - and the cockpit, which turns with the mech and so
// stands still before the pilot, must not go with it. The same picture is shown twice: turned (the world) and,
// over it, not turned and only where this mask says so (the cockpit).
// The mask is told by depth. The mod's own cockpit (mw5.cpp) is pressed into the nearest part of the depth range,
// where nothing of the world is: it is told exactly. Without it, the game's cockpit and the mech's own parts beside
// it are what is nearer than the cockpit's range - and so is the ground beside the mech, which then stays with the
// cockpit. The mask is a texture of its own for each eye, 16 bits: 1 is the cockpit. Below 0.95 it is the world, and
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
)HLSL";

bool g_maskOn;
ID3D11Texture2D *g_maskZ[2];
unsigned g_maskFrame[2] = {~0u, ~0u};

static ID3D11VertexShader *g_mkVS;
static ID3D11PixelShader *g_mkPS;
static ID3D11BlendState *g_mkBlend;
static ID3D11DepthStencilState *g_mkDepth;
static ID3D11RasterizerState *g_mkRaster;
static ID3D11Buffer *g_mkCB;
static int g_mkState; // 0: not made yet, 1: ready, -1: failed (no mask: the cockpit turns with the world)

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
    // From outside the mech (a mission's intro, the views from outside) nothing is the cockpit.
    const bool seated = g_mechSeated && !g_mechSeat.outside;
    const float nd = !seated ? 2.0f : mw5Active() ? 0.8f : g_near / maskRange();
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
    ID3D11Buffer *oCB = nullptr;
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

    // back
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
    IUnknown *rel[] = {oDSV, oBlend, oDS, oRS, oIL, oVS, oPS, oGS, oHS, oDom, oSRV, oCB};
    for (IUnknown *u : rel)
        if (u) u->Release();
    g_maskFrame[e] = g_frame;
}
