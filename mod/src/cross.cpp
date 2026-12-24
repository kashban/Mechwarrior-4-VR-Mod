// ---------------------------------------------------------------------------------------------
// The cross-hair's part of the HUD picture, split by colour (vr.cpp, vrCrossImage). The cross-hair with its
// pitch scale and weapon groups is green, its range yellow; a target's mark is red or blue. The smaller cross-hair
// is a layer of its own - with the whole part in it a target's mark became smaller too and left its target. So:
// what is green goes into the cross-hair's image (with the range's yellow text and the dark inside of the green
// boxes), what is red or blue stays in the HUD's image, where it was.
// Two passes of one triangle over the part; the device context's state is put back. The calls that the mod hooks
// go to the runtime's own functions, so the mod's book-keeping of the game's state stays as it is.

#include "mod.h"
#include "mark_hlsl.h"

typedef void(STDMETHODCALLTYPE *CrPFN_Viewports)(ID3D11DeviceContext *, UINT, const D3D11_VIEWPORT *);
typedef void(STDMETHODCALLTYPE *CrPFN_Draw)(ID3D11DeviceContext *, UINT, UINT);

static const char g_crHlsl[] = R"HLSL(
Texture2D t : register(t0);
struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; float lin : TEXCOORD1; };
// vertices 3..5 are the same triangle with lin = 1: the target's view is sRGB and will encode what is written,
// so the picture's values (already encoded) are decoded first and arrive as they were
V vs(uint id : SV_VertexID) {
    V o;
    o.lin = id >= 3 ? 1.0 : 0.0;
    id = id % 3;
    o.uv = float2((id << 1) & 2, id & 2);
    o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float4 at(float2 uv) {
    uint w, h;
    t.GetDimensions(w, h);
    return t.Load(int3(uv * float2(w, h), 0));
}
// A target's mark is a red (or blue) box, half transparent, and may lie over the green cross-hair. A pixel that is
// clearly of one side goes there whole: a mark's edge has a little green in it, and that green, given to the
// cross-hair, showed there as a pale green mark that wandered over it. Only a true mix (neither colour twice the
// other) is split: its green to the cross-hair, its red and blue stay, each as bright as it was (a layer shows
// colour times alpha). Whole pixels go to the cross-hair too where they are yellow in the part's upper band (the
// range's text; a mix of red and green is yellow too, but lower down) or dark and opaque inside a green box (the
// digits of the weapon groups).
// a mark's pixel: red or blue, clearly; the cross-hair's: green, clearly
bool ofMark(float4 c) { return max(c.r, c.b) > 0.03 && max(c.r, c.b) > 2 * c.g; }
bool ofCross(float4 c) { return c.g > 0.03 && c.g > 2 * max(c.r, c.b); }
// A weapon group's box is red at times (seen without a shot fired or a target locked): solid and opaque (a mark
// is half transparent), right
// of the cross-hair's middle. It is the cross-hair's, as its green was - taken for a mark it stayed in the HUD's
// image, four times as large beside the small cross-hair. Its edge's pixels, paler, go with it.
bool solidRed(float4 c) { return c.a > 0.85 && c.r > 0.6 && max(c.g, c.b) < 0.25 * c.r; }
bool ofGroup(float4 c, int2 p) {
    uint w, h;
    t.GetDimensions(w, h);
    if (2 * p.x < (int)w || abs(4 * p.y - 2 * (int)h) > (int)h || !ofMark(c)) return false;
    if (solidRed(c)) return true;
    for (int k = 1; k <= 2; ++k)
        if (solidRed(t.Load(int3(p.x - k, p.y, 0))) || solidRed(t.Load(int3(p.x + k, p.y, 0))) ||
            solidRed(t.Load(int3(p.x, p.y - k, 0))) || solidRed(t.Load(int3(p.x, p.y + k, 0))))
            return true;
    return false;
}
// Small red boxes at the cross-hair's very middle (seen where it lies on a building's edge, a tree: one for each
// thing under it, half transparent, some 24 x 30 pixels, a few pixels off the middle). They are the cross-hair's
// as well: left in the HUD's image they kept their size and stood in the small cross-hair as large as a third
// of it. A mark's pixel near the middle whose run of mark pixels ends within 40 pixels to all four sides.
bool ofAim(float4 c, int2 p) {
    uint w, h;
    t.GetDimensions(w, h);
    if (!ofMark(c) || 4 * abs(2 * p.x - (int)w) > (int)w || 3 * abs(2 * p.y - (int)h) > (int)h) return false;
    static const int2 dir[4] = {int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1)};
    for (int d = 0; d < 4; ++d) {
        bool ends = false;
        for (int k = 2; k <= 40 && !ends; k += 2) ends = !ofMark(t.Load(int3(p + k * dir[d], 0)));
        if (!ends) return false;
    }
    return true;
}
// (what is red and yet the cross-hair's)
bool own(float4 c, int2 p) { return ofGroup(c, p) || ofAim(c, p); }
bool own(float4 c, float2 uv) {
    uint w, h;
    t.GetDimensions(w, h);
    return own(c, int2(uv * float2(w, h)));
}
// in a green box (or a group's red one): its colour to the left and to the right, at most 48 pixels away. (The dark inside of a mark is dark
// and opaque too: taken for a digit, it showed in the cross-hair's image as a dark ring that went with the mark.)
bool inGreen(float2 uv) {
    uint w, h;
    t.GetDimensions(w, h);
    int2 p = int2(uv * float2(w, h));
    bool l = false, r = false;
    for (int k = 2; k <= 48; k += 2) {
        float4 a = t.Load(int3(p.x - k, p.y, 0)), b = t.Load(int3(p.x + k, p.y, 0));
        l = l || ofCross(a) || ofGroup(a, int2(p.x - k, p.y));
        r = r || ofCross(b) || ofGroup(b, int2(p.x + k, p.y));
    }
    return l && r;
}
bool whole(float4 c, float2 uv) {
    bool yellow = uv.y < 0.28 && c.r > 0.35 && c.g > 0.35 && c.b < 0.5 * min(c.r, c.g);
    bool dark = max(c.r, max(c.g, c.b)) < 0.12 && c.a > 0.5;
    return yellow || own(c, uv) || (dark && inGreen(uv));
}
// white and grey (a menu of the game's over the middle, its texts): neither the cross-hair nor a mark - it stays
// where it is, whole. Split, it fell apart into green and purple.
bool grey(float4 c) {
    float m = max(c.r, max(c.g, c.b));
    return m > 0.2 && min(c.r, min(c.g, c.b)) > 0.55 * m;
}
float4 out4(float4 c, float lin) {
    float3 d = lerp(pow(abs((c.rgb + 0.055) / 1.055), 2.4), c.rgb / 12.92, step(c.rgb, 0.04045));
    return float4(lin > 0.5 ? d : c.rgb, c.a);
}
float4 ps_cross(V i) : SV_Target {
    float4 c = at(i.uv);
    if (grey(c)) return float4(0, 0, 0, 0);
    if (whole(c, i.uv)) return out4(c, i.lin);
    if (ofMark(c)) return float4(0, 0, 0, 0);
    float m = max(c.r, max(c.g, c.b));
    return m > 0.001 ? out4(float4(0, m, 0, c.a * c.g / m), i.lin) : float4(0, 0, 0, 0);
}
// Where the cross-hair lies over a mark the picture has the cross-hair's green and nothing of the mark: taken
// out, it left the mark with gaps of the cross-hair's shape. Such a pixel gets the mark's colour from both sides
// of it - the nearest pair of mark pixels left and right, or above and below, at most 24 pixels away.
float4 across(float2 uv) {
    uint w, h;
    t.GetDimensions(w, h);
    int2 p = int2(uv * float2(w, h));
    static const int2 dir[2] = {int2(1, 0), int2(0, 1)};
    for (int k = 1; k <= 24; ++k) {
        for (int d = 0; d < 2; ++d) {
            float4 a = t.Load(int3(p + k * dir[d], 0)), b = t.Load(int3(p - k * dir[d], 0));
            if (ofMark(a) && ofMark(b) && !own(a, p + k * dir[d]) && !own(b, p - k * dir[d])) return 0.5 * (a + b);
        }
    }
    return float4(0, 0, 0, 0);
}
float4 ps_rest(V i) : SV_Target {
    float4 c = at(i.uv);
    if (grey(c)) return out4(c, i.lin);
    if (ofMark(c) && !own(c, i.uv)) return out4(c, i.lin);
    if (whole(c, i.uv) || ofCross(c)) {
        float4 f = across(i.uv);
        return f.a > 0.001 ? out4(f, i.lin) : float4(0, 0, 0, 0);
    }
    float m = max(c.r, max(c.g, c.b)), rb = max(c.r, c.b);
    return rb > 0.001 ? out4(float4(c.r * m / rb, 0, c.b * m / rb, c.a * rb / m), i.lin) : float4(0, 0, 0, 0);
}
// A paused battle's menu (mw4hook's own interface): the HUD's picture has the menu over the HUD as it stood when the
// battle was paused, and between the two a sheet that darkens the HUD (premultiplied: picture = HUD (1 - a) +
// sheet). kept is that HUD, the last picture before the pause. The sheet is read where the HUD has nothing; a pixel that is the HUD under the sheet, and nothing more, is not the menu's and goes.
Texture2D kept : register(t1);
float4 ps_menu(V i) : SV_Target {
    uint w, h;
    t.GetDimensions(w, h);
    int3 p = int3(i.uv * float2(w, h), 0);
    // (the sheet alone: the first of some places where the HUD kept is empty - a corner may hold a part of the HUD)
    static const float2 place[8] = {float2(0.002, 0.002), float2(0.998, 0.998), float2(0.5, 0.25), float2(0.25, 0.5),
                                    float2(0.75, 0.5),    float2(0.5, 0.7),     float2(0.3, 0.3),  float2(0.7, 0.3)};
    float4 sheet = float4(0, 0, 0, 0);
    for (int k = 7; k >= 0; --k) {
        int3 q = int3(place[k] * float2(w - 1, h - 1), 0);
        if (kept.Load(q).a < 0.004) sheet = t.Load(q);
    }
    float4 c = t.Load(p), under = kept.Load(p) * (1 - sheet.a) + sheet, d = abs(c - under);
    float far_ = max(max(d.r, d.g), max(d.b, d.a));
    if (far_ < 0.06) return float4(0, 0, 0, 0);
    // The menu over the HUD (its glow over the cross-hair): picture = under (1 - m) + menu, m the menu's own alpha.
    // Where the HUD under it is not opaque the picture's alpha tells m; where it is, the more the pixel differs the
    // more of it is the menu's. What is left of the HUD in the pixel is taken off.
    float m = under.a < 0.9 ? saturate((c.a - under.a) / (1 - under.a)) : saturate(2 * far_);
    return out4(saturate(c - under * (1 - m)), i.lin);
}
// the picture as it is: a part of the HUD's that stays in it ([vr] enabled=2, on the monitor)
float4 ps_plain(V i) : SV_Target { return out4(at(i.uv), i.lin); }
// A part of the HUD's on the cockpit's glass ([vr] enabled=2): a rectangle in the cockpit, seen through the game's
// camera. qp: its corners in the picture (top left, top right, bottom left, bottom right; clip space), quv: the
// part's left, top, right, bottom in the HUD's picture. Smaller or larger than drawn: between four pixels.
cbuffer Quad : register(b0) { float4 qp[4]; float4 quv; };
V vs_quad(uint id : SV_VertexID) {
    static const uint corner[6] = {0, 1, 2, 2, 1, 3};
    uint k = corner[id % 6];
    V o;
    o.lin = 0;
    o.uv = float2((k & 1) ? quv.z : quv.x, (k & 2) ? quv.w : quv.y);
    o.p = qp[k];
    return o;
}
float4 ps_quad(V i) : SV_Target {
    uint w, h;
    t.GetDimensions(w, h);
    float2 f = i.uv * float2(w, h) - 0.5;
    int2 p = int2(floor(f)), hi = int2(w - 1, h - 1);
    f -= floor(f);
    float4 a = t.Load(int3(clamp(p, int2(0, 0), hi), 0)), b = t.Load(int3(clamp(p + int2(1, 0), int2(0, 0), hi), 0)),
           c = t.Load(int3(clamp(p + int2(0, 1), int2(0, 0), hi), 0)),
           d = t.Load(int3(clamp(p + int2(1, 1), int2(0, 0), hi), 0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}
)HLSL";

static ID3D11VertexShader *g_crVS, *g_crVSQuad;
static ID3D11PixelShader *g_crPS[5];
static ID3D11BlendState *g_crBlend, *g_crOver; // (g_crOver: over what is there - the HUD's colours are times alpha)
static ID3D11Buffer *g_crQuadCb;               // a rectangle's corners and its part of the picture (vs_quad)
static ID3D11DepthStencilState *g_crDepth;
static ID3D11RasterizerState *g_crRaster, *g_crCut; // (g_crCut: within the scissor's rectangle alone)
static int g_crState; // 0: not made yet, 1: ready, -1: failed (the whole part goes into the cross-hair's image)

static bool crCreate() {
    if (!g_compile || !g_dev) return false;
    ID3DBlob *code[7] = {}, *err[7] = {};
    // (each call written out: tests/test_shaders.py finds them and compiles the same text with fxc)
    HRESULT hr[7];
    hr[0] = g_compile(g_crHlsl, sizeof(g_crHlsl) - 1, "cross", nullptr, nullptr, "vs", "vs_5_0", 1 << 15, 0, &code[0],
                      &err[0]);
    hr[1] = g_compile(g_crHlsl, sizeof(g_crHlsl) - 1, "cross", nullptr, nullptr, "ps_cross", "ps_5_0", 1 << 15, 0,
                      &code[1], &err[1]);
    hr[2] = g_compile(g_crHlsl, sizeof(g_crHlsl) - 1, "cross", nullptr, nullptr, "ps_rest", "ps_5_0", 1 << 15, 0,
                      &code[2], &err[2]);
    hr[3] = g_compile(g_crHlsl, sizeof(g_crHlsl) - 1, "cross", nullptr, nullptr, "ps_menu", "ps_5_0", 1 << 15, 0,
                      &code[3], &err[3]);
    hr[4] = g_compile(g_crHlsl, sizeof(g_crHlsl) - 1, "cross", nullptr, nullptr, "ps_plain", "ps_5_0", 1 << 15, 0,
                      &code[4], &err[4]);
    hr[5] = g_compile(g_crHlsl, sizeof(g_crHlsl) - 1, "cross", nullptr, nullptr, "vs_quad", "vs_5_0", 1 << 15, 0,
                      &code[5], &err[5]);
    hr[6] = g_compile(g_crHlsl, sizeof(g_crHlsl) - 1, "cross", nullptr, nullptr, "ps_quad", "ps_5_0", 1 << 15, 0,
                      &code[6], &err[6]);
    bool ok = true;
    for (int i = 0; i < 7; ++i) {
        if (FAILED(hr[i]) || !code[i]) {
            logf("hud: the cross-hair's shader %d failed to compile (0x%08lx): %s", i, hr[i],
                 err[i] ? (const char *)err[i]->GetBufferPointer() : "");
            ok = false;
        }
        if (err[i]) err[i]->Release();
    }
    if (ok)
        ok = SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreateVertexShader)(
                 g_dev, code[0]->GetBufferPointer(), code[0]->GetBufferSize(), nullptr, (void **)&g_crVS)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, (void **)&g_crPS[0])) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[2]->GetBufferPointer(), code[2]->GetBufferSize(), nullptr, (void **)&g_crPS[1])) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[3]->GetBufferPointer(), code[3]->GetBufferSize(), nullptr, (void **)&g_crPS[2])) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[4]->GetBufferPointer(), code[4]->GetBufferSize(), nullptr, (void **)&g_crPS[3])) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreateVertexShader)(
                 g_dev, code[5]->GetBufferPointer(), code[5]->GetBufferSize(), nullptr, (void **)&g_crVSQuad)) &&
             SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
                 g_dev, code[6]->GetBufferPointer(), code[6]->GetBufferSize(), nullptr, (void **)&g_crPS[4]));
    for (ID3DBlob *b : code)
        if (b) b->Release();
    if (!ok) return false;
    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL; // no blending: the pixels as they are
    D3D11_DEPTH_STENCIL_DESC dd = {};
    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID, rd.CullMode = D3D11_CULL_NONE, rd.DepthClipEnable = FALSE;
    D3D11_RASTERIZER_DESC cut = rd;
    cut.ScissorEnable = TRUE;
    D3D11_BLEND_DESC over = bd;
    over.RenderTarget[0].BlendEnable = TRUE;
    over.RenderTarget[0].SrcBlend = over.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    over.RenderTarget[0].DestBlend = over.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    over.RenderTarget[0].BlendOp = over.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    D3D11_BUFFER_DESC qd = {};
    qd.ByteWidth = 20 * sizeof(float), qd.Usage = D3D11_USAGE_DYNAMIC;
    qd.BindFlags = D3D11_BIND_CONSTANT_BUFFER, qd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    return SUCCEEDED(g_dev->CreateBlendState(&over, &g_crOver)) &&
           SUCCEEDED(g_dev->CreateBuffer(&qd, nullptr, &g_crQuadCb)) &&
           SUCCEEDED(g_dev->CreateBlendState(&bd, &g_crBlend)) &&
           SUCCEEDED(g_dev->CreateDepthStencilState(&dd, &g_crDepth)) &&
           SUCCEEDED(g_dev->CreateRasterizerState(&rd, &g_crRaster)) &&
           SUCCEEDED(g_dev->CreateRasterizerState(&cut, &g_crCut));
}

// A view to draw into a layer's image. The layers' swap chains are sRGB, the HUD picture copied into them is not
// (its values go in as they are). A typeless texture gets a view without sRGB, so the shader's values go in as
// they are too; a texture that is sRGB itself can only have an sRGB view, which encodes what is written - then
// *lin says that the shader has to decode first. (Without this the cross-hair's part came out brighter than the
// rest of the HUD.)
static ID3D11RenderTargetView *crView(ID3D11Texture2D *tex, bool *lin) {
    struct Kept {
        ID3D11Texture2D *tex;
        ID3D11RenderTargetView *view;
        bool lin;
    };
    static Kept kept[16];
    static int n;
    for (int i = 0; i < n; ++i)
        if (kept[i].tex == tex) {
            *lin = kept[i].lin;
            return kept[i].view;
        }
    D3D11_TEXTURE2D_DESC td;
    tex->GetDesc(&td);
    DXGI_FORMAT f = td.Format;
    bool l = false;
    switch (td.Format) {
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        f = DXGI_FORMAT_B8G8R8A8_UNORM;
        break;
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        f = DXGI_FORMAT_R8G8B8A8_UNORM;
        break;
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        l = true;
        break;
    default:
        break;
    }
    D3D11_RENDER_TARGET_VIEW_DESC d = {};
    d.Format = f, d.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    ID3D11RenderTargetView *v = nullptr;
    if (FAILED(g_dev->CreateRenderTargetView(tex, &d, &v))) v = nullptr;
    static int told;
    if (told++ < 2)
        logf("hud: a layer's image is format %d - drawn into as format %d%s%s", (int)td.Format, (int)f,
             l ? ", decoded first" : "", v ? "" : " (no view)");
    if (n < 16)
        kept[n++] = {tex, v, l}; // (a layer has a few images, for the whole session; a failure is remembered too)
    *lin = l;
    return v;
}

// The runtime's own Draw: the mod's hook sits in its code, and looks at the game's shaders the mod remembers.
void crDrawN(ID3D11DeviceContext *c, UINT count, UINT first) {
    void *fn = (*(void ***)c)[13]; // ID3D11DeviceContext::Draw
    for (int v = 0; v < HP_VARS; ++v)
        if (g_hpAddr[SL_DRAW][v] == fn && g_tr[SL_DRAW][v]) {
            ((CrPFN_Draw)g_tr[SL_DRAW][v])(c, count, first);
            return;
        }
    ((CrPFN_Draw)fn)(c, count, first); // not one the mod hooked
}
void crDraw3(ID3D11DeviceContext *c, UINT first) { crDrawN(c, 3, first); }

// what is bound when a pass of ours begins, put back after it; between the two: one triangle, no blending
struct CrBound {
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
    ID3D11ShaderResourceView *oSRV[2] = {};
    D3D11_PRIMITIVE_TOPOLOGY oTopo;
    D3D11_VIEWPORT oVP[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT oVPN = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE, oMask = 0, oRef = 0;
    float oFactor[4];
    explicit CrBound(ID3D11DeviceContext *c) {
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
        c->PSGetShaderResources(0, 2, oSRV);

        const float one[4] = {1, 1, 1, 1};
        c->IASetInputLayout(nullptr);
        c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, g_crVS, nullptr, 0);
        c->GSSetShader(nullptr, nullptr, 0);
        c->HSSetShader(nullptr, nullptr, 0);
        c->DSSetShader(nullptr, nullptr, 0);
        c->OMSetBlendState(g_crBlend, one, 0xffffffff);
        c->OMSetDepthStencilState(g_crDepth, 0);
        c->RSSetState(g_crRaster);
    }
    void back(ID3D11DeviceContext *c) {
        ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 8, oRT, oDSV);
        if (oVPN) ORIG(CrPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, oVPN, oVP);
        c->PSSetShaderResources(0, 2, oSRV);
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
        IUnknown *rel[] = {oDSV, oBlend, oDS, oRS, oIL, oVS, oPS, oGS, oHS, oDom, oSRV[0], oSRV[1]};
        for (IUnknown *u : rel)
            if (u) u->Release();
    }
};

// part: the cross-hair's part of the HUD picture (w x h), readable by a shader. crossTex: the cross-hair's image
// (w x h). hudTex: the HUD layer's image; the part lies at x0, y0 in it. fmt: both images' format.
bool crossSplit(ID3D11DeviceContext *c, ID3D11ShaderResourceView *part, ID3D11Texture2D *crossTex,
                ID3D11Texture2D *hudTex, UINT x0, UINT y0, UINT w, UINT h, DXGI_FORMAT fmt) {
    if (g_crState == 0) {
        g_crState = crCreate() ? 1 : -1;
        logf(g_crState == 1
                 ? "hud: the cross-hair is told from a target's mark by its colour (green and yellow: the cross-hair)"
                 : "hud: no shaders to tell the cross-hair from a target's mark - a mark in its part becomes smaller "
                   "with it");
    }
    if (g_crState != 1) return false;
    bool lin[2] = {};
    ID3D11RenderTargetView *vCross = crView(crossTex, &lin[0]), *vHud = crView(hudTex, &lin[1]);
    if (!vCross || !vHud) {
        static bool told;
        if (!told)
            logf("hud: no view to draw into the layers' images (format %d) - a mark in the cross-hair's part becomes "
                 "smaller with it",
                 (int)fmt);
        told = true;
        return false;
    }
    CrBound bound(c);
    c->PSSetShaderResources(0, 1, &part);
    for (int pass = 0; pass < 2; ++pass) {
        ID3D11RenderTargetView *rt = pass ? vHud : vCross;
        D3D11_VIEWPORT vp = {pass ? (float)x0 : 0.0f, pass ? (float)y0 : 0.0f, (float)w, (float)h, 0, 1};
        ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 1, &rt, nullptr);
        ORIG(CrPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, 1, &vp);
        ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_crPS[pass], nullptr, 0);
        crDraw3(c, lin[pass] ? 3 : 0);
    }

    bound.back(c);
    return true;
}

// A view of an eye's picture to blend into as the runtime blends a layer: in linear light. Its values are encoded
// (sRGB), whatever the texture's own format says. null: a format the marks are not drawn into.
static ID3D11RenderTargetView *crEyeView(ID3D11Texture2D *tex) {
    struct Kept {
        ID3D11Texture2D *tex; // (the view keeps it alive: its address is no other's)
        ID3D11RenderTargetView *view;
    };
    static Kept kept[16];
    static int next;
    for (const Kept &k : kept)
        if (k.tex == tex) return k.view;
    D3D11_TEXTURE2D_DESC td;
    tex->GetDesc(&td);
    D3D11_RENDER_TARGET_VIEW_DESC d = {};
    d.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    switch (td.Format) {
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        break;
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        break;
    default:
        return nullptr;
    }
    ID3D11RenderTargetView *v = nullptr;
    if (td.SampleDesc.Count != 1 || FAILED(g_dev->CreateRenderTargetView(tex, &d, &v)) || !v) return nullptr;
    Kept &k = kept[next++ % 16];
    if (k.view) k.view->Release();
    k = {tex, v};
    return v;
}

// ---- the box on a target ([vr] mark_move; vr.cpp, markDraw) ----
// A square of 0.049 of the HUD picture's height, red (a friend's: blue), dense at its rim and clear inside, its
// brightness pulsing. Colour does not tell it: over an enemy the cross-hair is red as well, with the range and the
// target's name, and so are the arc on the side a hit came from, the arrow to a target out of view, lines of text.
// Its shape does: two upright edges as far apart as they are long, and two level ones between them. Looked for in
// four steps on the graphics card - how much of an edge each column has, the best pair of columns, the same for the
// rows between them. (In 189 pictures of battles: 66 boxes, the worst with 0.39 of its edges found, most with above
// 0.8 - a red cross-hair before it, half pulsed away; no other picture had more than 0.12.)
// (The text of its shaders: mark_hlsl.h.)
struct MarkCb {
    float at0[4], atU[4], atV[4], part[4];
    int size[4], way[4];
};
static struct {
    int state = 0; // 0: not made yet, 1: ready, -1: failed (the box stays in the HUD)
    ID3D11ComputeShader *edges, *pair;
    ID3D11VertexShader *vs, *vsPatch;
    ID3D11PixelShader *mark, *out, *patch;
    ID3D11BlendState *goes; // what is there times 1 less the shader's alpha, colour and alpha
    ID3D11RasterizerState *raster; // (cut at the near plane: what lies behind the eye, and where there is no box)
    ID3D11Buffer *cb;
    ID3D11UnorderedAccessView *count, *best;
    ID3D11ShaderResourceView *found, *hud; // (hud: the picture looked through last)
    ID3D11Texture2D *hudOf;
    int size[4];
} g_mk;

static bool mkMake() {
    if (!g_compile || !g_dev) return false;
    ID3DBlob *code[7] = {}, *err[7] = {};
    HRESULT hr[7];
    hr[0] = g_compile(g_mkHlsl, sizeof(g_mkHlsl) - 1, "mark", nullptr, nullptr, "cs_edges", "cs_5_0", 1 << 15, 0,
                      &code[0], &err[0]);
    hr[1] = g_compile(g_mkHlsl, sizeof(g_mkHlsl) - 1, "mark", nullptr, nullptr, "cs_pair", "cs_5_0", 1 << 15, 0,
                      &code[1], &err[1]);
    hr[2] = g_compile(g_mkHlsl, sizeof(g_mkHlsl) - 1, "mark", nullptr, nullptr, "vs_mark", "vs_5_0", 1 << 15, 0,
                      &code[2], &err[2]);
    hr[3] = g_compile(g_mkHlsl, sizeof(g_mkHlsl) - 1, "mark", nullptr, nullptr, "ps_mark", "ps_5_0", 1 << 15, 0,
                      &code[3], &err[3]);
    hr[4] = g_compile(g_mkHlsl, sizeof(g_mkHlsl) - 1, "mark", nullptr, nullptr, "ps_out", "ps_5_0", 1 << 15, 0,
                      &code[4], &err[4]);
    hr[5] = g_compile(g_mkHlsl, sizeof(g_mkHlsl) - 1, "mark", nullptr, nullptr, "vs_patch", "vs_5_0", 1 << 15, 0,
                      &code[5], &err[5]);
    hr[6] = g_compile(g_mkHlsl, sizeof(g_mkHlsl) - 1, "mark", nullptr, nullptr, "ps_patch", "ps_5_0", 1 << 15, 0,
                      &code[6], &err[6]);
    bool ok = true;
    for (int i = 0; i < 7; ++i) {
        if (FAILED(hr[i]) || !code[i]) {
            logf("hud: the target box's shader %d failed to compile (0x%08lx): %s", i, hr[i],
                 err[i] ? (const char *)err[i]->GetBufferPointer() : "");
            ok = false;
        }
        if (err[i]) err[i]->Release();
    }
    ok = ok && SUCCEEDED(g_dev->CreateComputeShader(code[0]->GetBufferPointer(), code[0]->GetBufferSize(), nullptr, &g_mk.edges)) &&
         SUCCEEDED(g_dev->CreateComputeShader(code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, &g_mk.pair)) &&
         SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreateVertexShader)(
             g_dev, code[2]->GetBufferPointer(), code[2]->GetBufferSize(), nullptr, (void **)&g_mk.vs)) &&
         SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
             g_dev, code[3]->GetBufferPointer(), code[3]->GetBufferSize(), nullptr, (void **)&g_mk.mark)) &&
         SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
             g_dev, code[4]->GetBufferPointer(), code[4]->GetBufferSize(), nullptr, (void **)&g_mk.out)) &&
         SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreateVertexShader)(
             g_dev, code[5]->GetBufferPointer(), code[5]->GetBufferSize(), nullptr, (void **)&g_mk.vsPatch)) &&
         SUCCEEDED(ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
             g_dev, code[6]->GetBufferPointer(), code[6]->GetBufferSize(), nullptr, (void **)&g_mk.patch));
    for (ID3DBlob *b : code)
        if (b) b->Release();
    if (!ok) return false;
    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
    bd.RenderTarget[0].DestBlend = bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID, rd.CullMode = D3D11_CULL_NONE, rd.DepthClipEnable = TRUE;
    if (FAILED(g_dev->CreateRasterizerState(&rd, &g_mk.raster))) return false;
    D3D11_BUFFER_DESC d = {};
    d.ByteWidth = sizeof(MarkCb), d.Usage = D3D11_USAGE_DYNAMIC;
    d.BindFlags = D3D11_BIND_CONSTANT_BUFFER, d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(g_dev->CreateBlendState(&bd, &g_mk.goes)) || FAILED(g_dev->CreateBuffer(&d, nullptr, &g_mk.cb))) return false;
    for (int i = 0; i < 2; ++i) {
        D3D11_BUFFER_DESC s = {};
        s.ByteWidth = 4 * (i ? 2 : 8192), s.StructureByteStride = 4, s.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        s.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
        ID3D11Buffer *b = nullptr;
        if (FAILED(g_dev->CreateBuffer(&s, nullptr, &b)) || !b) return false;
        ok = ok && SUCCEEDED(g_dev->CreateUnorderedAccessView(b, nullptr, i ? &g_mk.best : &g_mk.count));
        if (i) ok = ok && SUCCEEDED(g_dev->CreateShaderResourceView(b, nullptr, &g_mk.found));
        b->Release(); // (its views keep it)
    }
    return ok;
}

static bool mkTell(ID3D11DeviceContext *c, const MarkCb &v) {
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(c->Map(g_mk.cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
    memcpy(m.pData, &v, sizeof v);
    c->Unmap(g_mk.cb, 0);
    return true;
}

bool crossMarkFind(ID3D11DeviceContext *c, ID3D11Texture2D *hud) {
    if (g_crState == 0) g_crState = crCreate() ? 1 : -1; // (its states are used below)
    if (g_mk.state == 0) g_mk.state = g_crState == 1 && mkMake() ? 1 : -1;
    if (g_mk.state != 1) return false;
    D3D11_TEXTURE2D_DESC d;
    hud->GetDesc(&d);
    if (!(d.BindFlags & D3D11_BIND_SHADER_RESOURCE) || d.SampleDesc.Count != 1 || d.Width > 8192 || d.Height > 8192) return false;
    if (g_mk.hudOf != hud) { // (the view keeps the picture alive: its address is no other's)
        if (g_mk.hud) g_mk.hud->Release();
        g_mk.hud = nullptr, g_mk.hudOf = nullptr;
        if (FAILED(g_dev->CreateShaderResourceView(hud, nullptr, &g_mk.hud)) || !g_mk.hud) return false;
        g_mk.hudOf = hud;
    }
    MarkCb v = {};
    // (the game draws for a picture 1300 high: an edge of it is that much wider here)
    v.size[0] = (int)d.Width, v.size[1] = (int)d.Height;
    v.size[2] = max(1, (int)((float)d.Height / 1300 + 0.5f)), v.size[3] = (int)(0.049f * (float)d.Height);
    memcpy(g_mk.size, v.size, sizeof v.size);
    // the compute stage as it was, put back after
    ID3D11ComputeShader *csWas = nullptr;
    ID3D11ShaderResourceView *srvWas = nullptr;
    ID3D11UnorderedAccessView *uavWas[2] = {};
    ID3D11Buffer *cbWas = nullptr;
    c->CSGetShader(&csWas, nullptr, nullptr);
    c->CSGetShaderResources(0, 1, &srvWas);
    c->CSGetUnorderedAccessViews(0, 2, uavWas);
    c->CSGetConstantBuffers(0, 1, &cbWas);
    ID3D11UnorderedAccessView *uav[2] = {g_mk.count, g_mk.best};
    const UINT zero[4] = {}, keep[2] = {~0u, ~0u};
    c->ClearUnorderedAccessViewUint(g_mk.best, zero);
    c->CSSetUnorderedAccessViews(0, 2, uav, keep);
    c->CSSetShaderResources(0, 1, &g_mk.hud);
    c->CSSetConstantBuffers(0, 1, &g_mk.cb);
    bool ok = true;
    for (int w = 0; ok && w < 2; ++w) {
        v.way[0] = w;
        ok = mkTell(c, v);
        const UINT groups = ((w ? d.Height : d.Width) + 63) / 64;
        for (ID3D11ComputeShader *s : {g_mk.edges, g_mk.pair}) {
            if (!ok) break;
            c->CSSetShader(s, nullptr, 0);
            c->Dispatch(groups, 1, 1);
        }
    }
    c->CSSetUnorderedAccessViews(0, 2, uavWas, keep);
    c->CSSetShaderResources(0, 1, &srvWas);
    c->CSSetConstantBuffers(0, 1, &cbWas);
    c->CSSetShader(csWas, nullptr, 0);
    IUnknown *rel[] = {csWas, srvWas, uavWas[0], uavWas[1], cbWas};
    for (IUnknown *u : rel)
        if (u) u->Release();
    return ok;
}

enum MarkTo { MARK_EYE, MARK_OUT, MARK_PATCH };
// the box found last, into rt (w x h)
static bool mkDraw(ID3D11DeviceContext *c, ID3D11RenderTargetView *rt, UINT w, UINT h, const float (*at)[4],
                   const float *part, MarkTo to) {
    MarkCb v = {};
    for (int i = 0; at && i < 4; ++i) v.at0[i] = at[0][i], v.atU[i] = at[1][i] - at[0][i], v.atV[i] = at[2][i] - at[0][i];
    if (part) memcpy(v.part, part, sizeof v.part);
    memcpy(v.size, g_mk.size, sizeof v.size);
    if (!mkTell(c, v)) return false;
    CrBound bound(c);
    ID3D11Buffer *vsWas = nullptr, *psWas = nullptr;
    ID3D11ShaderResourceView *srvWas = nullptr;
    c->VSGetConstantBuffers(0, 1, &vsWas);
    c->PSGetConstantBuffers(0, 1, &psWas);
    c->VSGetShaderResources(1, 1, &srvWas);
    const D3D11_VIEWPORT vp = {0, 0, (float)w, (float)h, 0, 1};
    const float one[4] = {1, 1, 1, 1};
    ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 1, &rt, nullptr);
    ORIG(CrPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, 1, &vp);
    c->PSSetShaderResources(0, 1, &g_mk.hud);
    c->VSSetShaderResources(1, 1, &g_mk.found);
    ORIG(PFN_SetCB, c, VT_Ctx_VSSetConstantBuffers)(c, 0, 1, &g_mk.cb);
    c->PSSetConstantBuffers(0, 1, &g_mk.cb);
    ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, to == MARK_PATCH ? g_mk.vsPatch : g_mk.vs, nullptr, 0);
    ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(
        c, to == MARK_PATCH ? g_mk.patch : to == MARK_OUT ? g_mk.out : g_mk.mark, nullptr, 0);
    c->RSSetState(g_mk.raster);
    c->OMSetBlendState(to == MARK_PATCH ? g_crBlend : to == MARK_OUT ? g_mk.goes : g_crOver, one, 0xffffffff);
    crDrawN(c, to == MARK_PATCH ? 3 : 6, 0);
    ORIG(PFN_SetCB, c, VT_Ctx_VSSetConstantBuffers)(c, 0, 1, &vsWas);
    c->PSSetConstantBuffers(0, 1, &psWas);
    c->VSSetShaderResources(1, 1, &srvWas);
    IUnknown *rel[] = {vsWas, psWas, srvWas};
    for (IUnknown *u : rel)
        if (u) u->Release();
    bound.back(c);
    return true;
}
bool crossMarkDraw(ID3D11DeviceContext *c, ID3D11Texture2D *eye, const float (*at)[4]) {
    ID3D11RenderTargetView *rt = g_mk.state == 1 && eye ? crEyeView(eye) : nullptr;
    if (!rt) return false;
    D3D11_TEXTURE2D_DESC d;
    eye->GetDesc(&d);
    return mkDraw(c, rt, d.Width, d.Height, at, nullptr, MARK_EYE);
}
bool crossMarkOut(ID3D11DeviceContext *c, ID3D11Texture2D *image, const float *part) {
    bool lin;
    ID3D11RenderTargetView *rt = g_mk.state == 1 && image ? crView(image, &lin) : nullptr;
    if (!rt) return false;
    D3D11_TEXTURE2D_DESC d;
    image->GetDesc(&d);
    static const float whole[3][4] = {{-1, 1, 0.5f, 1}, {1, 1, 0.5f, 1}, {-1, -1, 0.5f, 1}};
    return mkDraw(c, rt, d.Width, d.Height, whole, part, MARK_OUT);
}
bool crossMarkPatch(ID3D11DeviceContext *c, ID3D11RenderTargetView *to) {
    // (the box, a rim about it - ps_patch - and the first row)
    if (g_mk.state != 1 || !to || g_mk.size[3] + 6 + 2 * g_mk.size[2] + 3 > CROSS_MARK_PX) return false;
    return mkDraw(c, to, CROSS_MARK_PX, CROSS_MARK_PX, nullptr, nullptr, MARK_PATCH);
}

// A paused battle's menu without the HUD under it: now, the HUD's picture with the menu, and kept, the last one
// before the pause (both readable by a shader, of one size), into the layer's image dst.
bool crossMenu(ID3D11DeviceContext *c, ID3D11ShaderResourceView *now, ID3D11ShaderResourceView *kept,
               ID3D11Texture2D *dst, UINT w, UINT h) {
    if (g_crState == 0) g_crState = crCreate() ? 1 : -1;
    if (g_crState != 1) return false;
    bool lin = false;
    ID3D11RenderTargetView *rt = crView(dst, &lin);
    if (!rt) return false;
    CrBound bound(c);
    ID3D11ShaderResourceView *sv[2] = {now, kept};
    c->PSSetShaderResources(0, 2, sv);
    D3D11_VIEWPORT vp = {0, 0, (float)w, (float)h, 0, 1};
    ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 1, &rt, nullptr);
    ORIG(CrPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, 1, &vp);
    ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_crPS[2], nullptr, 0);
    crDraw3(c, lin ? 3 : 0);
    bound.back(c);
    return true;
}

// [vr] enabled=2, on the monitor: the renderer lays its picture of the HUD over the game's. What the cockpit's
// monitors show goes out of it here: the picture is emptied and gets back, from a copy, the parts that stay.
// One triangle over the whole picture for each part, cut to the part's rectangle - a pixel stays where it was.
// After them the parts on the cockpit's glass, each a rectangle in the cockpit, over what is there.
bool crossSheet(ID3D11DeviceContext *c, ID3D11Texture2D *hud, float a) {
    if (!hud || !g_dev) return false;
    D3D11_TEXTURE2D_DESC d;
    hud->GetDesc(&d);
    if (!(d.BindFlags & D3D11_BIND_RENDER_TARGET) || d.SampleDesc.Count != 1) return false;
    ID3D11RenderTargetView *rt = nullptr; // (the picture is the renderer's, lent for the frame: no view is kept)
    if (FAILED(g_dev->CreateRenderTargetView(hud, nullptr, &rt)) || !rt) return false;
    const float sheet[4] = {0, 0, 0, a < 1 ? a : 1};
    c->ClearRenderTargetView(rt, sheet);
    rt->Release();
    return true;
}

bool crossDark(ID3D11DeviceContext *c, ID3D11RenderTargetView *rt, UINT w, UINT h, float a) {
    if (!rt || !w || !h) return false;
    if (a >= 1) {
        const float black[4] = {0, 0, 0, 1};
        c->ClearRenderTargetView(rt, black);
        return true;
    }
    if (g_crState == 0) g_crState = crCreate() ? 1 : -1;
    if (g_crState != 1) return false;
    // (what is there times the blend's factor: whatever the shader gives is not looked at)
    static ID3D11BlendState *times;
    if (!times) {
        D3D11_BLEND_DESC bd = {};
        D3D11_RENDER_TARGET_BLEND_DESC &t = bd.RenderTarget[0];
        t.BlendEnable = TRUE;
        t.SrcBlend = t.SrcBlendAlpha = D3D11_BLEND_ZERO;
        t.DestBlend = D3D11_BLEND_BLEND_FACTOR, t.DestBlendAlpha = D3D11_BLEND_ONE;
        t.BlendOp = t.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        t.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(g_dev->CreateBlendState(&bd, &times))) times = nullptr;
    }
    if (!times) return false;
    CrBound bound(c);
    const D3D11_VIEWPORT vp = {0, 0, (float)w, (float)h, 0, 1};
    const float k[4] = {1 - a, 1 - a, 1 - a, 1};
    ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 1, &rt, nullptr);
    ORIG(CrPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, 1, &vp);
    ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_crPS[4], nullptr, 0);
    c->OMSetBlendState(times, k, 0xffffffff);
    crDraw3(c, 0);
    bound.back(c);
    return true;
}

bool crossFlat(ID3D11DeviceContext *c, ID3D11Texture2D *dst, ID3D11ShaderResourceView *hud, const CrossPart *part,
               int n, const CrossQuad *quad, int nq) {
    if (g_crState == 0) g_crState = crCreate() ? 1 : -1;
    if (g_crState != 1 || !dst || !hud) return false;
    D3D11_TEXTURE2D_DESC d;
    dst->GetDesc(&d);
    if (!(d.BindFlags & D3D11_BIND_RENDER_TARGET) || d.SampleDesc.Count != 1) return false;
    if (d.Format != DXGI_FORMAT_B8G8R8A8_UNORM && d.Format != DXGI_FORMAT_R8G8B8A8_UNORM) return false;
    // (a view of its own, kept while the picture is the same one: it is the renderer's, and may be made anew)
    static ID3D11Texture2D *viewOf;
    static ID3D11RenderTargetView *rt;
    if (viewOf != dst) {
        if (rt) rt->Release();
        rt = nullptr, viewOf = dst;
        if (FAILED(g_dev->CreateRenderTargetView(dst, nullptr, &rt))) rt = nullptr;
    }
    if (!rt) return false;
    D3D11_RECT was[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT nWas = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    c->RSGetScissorRects(&nWas, was);
    CrBound bound(c);
    const float W = (float)d.Width, H = (float)d.Height;
    const float none[4] = {};
    c->ClearRenderTargetView(rt, none);
    c->PSSetShaderResources(0, 1, &hud);
    c->RSSetState(g_crCut);
    ORIG(PFN_OMSet, c, VT_Ctx_OMSetRenderTargets)(c, 1, &rt, nullptr);
    ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_crPS[3], nullptr, 0);
    for (int i = 0; i < n; ++i) {
        const CrossPart &p = part[i];
        const D3D11_VIEWPORT vp = {0, p.dv * H, W, H, 0, 1};
        const D3D11_RECT cut = {(LONG)(p.u0 * W + 0.5f), (LONG)((p.v0 + p.dv) * H + 0.5f), (LONG)(p.u1 * W + 0.5f),
                                (LONG)((p.v1 + p.dv) * H + 0.5f)};
        ORIG(CrPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, 1, &vp);
        c->RSSetScissorRects(1, &cut);
        crDraw3(c, 0);
    }
    if (nq > 0) {
        ID3D11Buffer *cbWas = nullptr;
        c->VSGetConstantBuffers(0, 1, &cbWas);
        const D3D11_VIEWPORT vp = {0, 0, W, H, 0, 1};
        const float one[4] = {1, 1, 1, 1};
        ORIG(CrPFN_Viewports, c, VT_Ctx_RSSetViewports)(c, 1, &vp);
        c->RSSetState(g_crRaster);
        ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, g_crVSQuad, nullptr, 0);
        ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_crPS[4], nullptr, 0);
        ORIG(PFN_SetCB, c, VT_Ctx_VSSetConstantBuffers)(c, 0, 1, &g_crQuadCb);
        for (int i = 0; i < nq; ++i) {
            D3D11_MAPPED_SUBRESOURCE m;
            if (FAILED(c->Map(g_crQuadCb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) continue;
            memcpy(m.pData, quad[i].p, 16 * sizeof(float));
            memcpy((float *)m.pData + 16, quad[i].uv, 4 * sizeof(float));
            c->Unmap(g_crQuadCb, 0);
            c->OMSetBlendState(quad[i].solid ? g_crBlend : g_crOver, one, 0xffffffff);
            crDrawN(c, 6, 0);
        }
        ORIG(PFN_SetCB, c, VT_Ctx_VSSetConstantBuffers)(c, 0, 1, &cbWas);
        if (cbWas) cbWas->Release();
    }
    bound.back(c);
    c->RSSetScissorRects(nWas, nWas ? was : nullptr);
    return true;
}
