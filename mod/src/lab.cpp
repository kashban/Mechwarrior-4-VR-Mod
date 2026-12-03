// ---------------------------------------------------------------------------------------------
// The MechLab's mech in depth (a trial): [vr] menu_3d=1, on the mod's own way ([vr] api=0).
//
// A menu is one flat picture, the same for both eyes. The MechLab's turning mech is no picture, though: the
// renderer draws it as models, in a "3D" part of the frame with a camera and a depth buffer of its own (some 25
// DrawIndexed calls, each with its matrix into clip space, g_mlrToClip), between the flat backdrop and the flat
// buttons. Here each of those draws is made twice - once for each eye, the camera a little to the side - into
// two images of the mod's own, and not into the frame. When the frame goes to the headset, each eye's copy of
// it gets its own image of the mech laid over: the mech stands in the screen's plane as a small model, with
// depth, before the flat hangar.
// menu_3d=2: as 1, and the left eye's picture (the window's too) has both eyes' mechs, one over the other.
//
// The camera's step to the side is a shear in clip space: x' = x -/+ k (w - w0). w0 is the distance of the mech's
// middle (the mean of its parts' own, a frame late), which stays where the flat picture had it; what is nearer
// comes out of the screen. k = ipd / the screen's width is what a model on a screen that wide shows to eyes that
// far apart; [vr] menu_3d_depth scales it (below 0: the other way round, to see what it does).
#include "mod.h"

int g_labOn;
static float g_labDepth = 1.0f;

struct LabEye {
    ID3D11Texture2D *col, *z, *out;
    ID3D11RenderTargetView *rtv, *outRtv;
    ID3D11DepthStencilView *dsv;
    ID3D11ShaderResourceView *colSrv, *zSrv;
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
static ID3D11Buffer *g_labBuf, *g_labPsBuf;
static UINT g_labBufSz;
static std::unordered_map<void *, std::vector<uint8_t>> g_labCb; // a constant buffer -> what the game wrote last
static ID3D11VertexShader *g_labVS;
static ID3D11PixelShader *g_labPS;
static ID3D11BlendState *g_labBlend;
static ID3D11DepthStencilState *g_labNoDepth;
static ID3D11RasterizerState *g_labRaster;
static int g_labState; // 0: not made yet, 1: ready, -1: failed

void labReadIni() {
    const std::wstring ini = g_dir + L"mw4vr.ini";
    g_labOn = GetPrivateProfileIntW(L"vr", L"menu_3d", 0, ini.c_str());
    wchar_t b[64];
    GetPrivateProfileStringW(L"vr", L"menu_3d_depth", L"1.0", b, 64, ini.c_str());
    g_labDepth = (float)_wtof(b);
    if (g_labOn) logf("lab: [vr] menu_3d - the MechLab's mech is drawn for each eye (depth %.2f)", g_labDepth);
}

// hooks.cpp: the game wrote a constant buffer anew (all of it)
void labCbData(ID3D11Resource *r, const void *p, UINT sz) {
    if (!g_labOn || !g_menuMode || g_rpOwn || !p || !sz || sz > 4096) return;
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

// draws.cpp, before a DrawIndexed of the game's: true - it was a part of the MechLab's mech and is drawn, into
// the eyes' images; the game's own draw is left out
bool labDraw(ID3D11DeviceContext *c, LabDrawFn fn, UINT a, UINT b, INT d) {
    if (!g_labOn || !g_menuMode || !g_in3D || (void *)c != (void *)g_imm || !g_dev) return false;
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
            if (g_labLogged < 3) {
                ++g_labLogged;
                logf("lab: frame %u: the mech's parts are drawn for each eye (%u in the frame before; its middle %.2f "
                     "away, the depth %s at nothing)",
                     g_frame, g_labDraws, g_labW0, g_labFar > 0.5f ? "1" : "0");
            }
            g_labWSum = 0, g_labWN = 0, g_labDraws = 0;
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
    const float k = g_labDepth * g_vr.ipd / (g_vr.width > 0.1f ? g_vr.width : 4.0f);
    std::vector<uint8_t> v;
    for (int e = 0; e < 2; ++e) {
        v = data->second;
        float m[16];
        memcpy(m, v.data() + off, 64);
        const float sgn = e ? k : -k; // (the right eye sees what is near further left)
        m[0] += sgn * m[12], m[1] += sgn * m[13], m[2] += sgn * m[14], m[3] += sgn * (m[15] - w0);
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
    g_labWSum += ((const float *)(data->second.data() + off))[15], ++g_labWN, ++g_labDraws;
    if (ps) ps->Release();
    rt->Release();
    ds->Release();
    game->Release();
    return true;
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
)HLSL";

static bool labCreate() {
    if (!g_compile || !g_dev) return false;
    ID3DBlob *code[2] = {}, *err[2] = {};
    HRESULT hr[2];
    hr[0] = g_compile(g_labHlsl, sizeof(g_labHlsl) - 1, "lab", nullptr, nullptr, "vs", "vs_5_0", 1 << 15, 0, &code[0],
                      &err[0]);
    hr[1] = g_compile(g_labHlsl, sizeof(g_labHlsl) - 1, "lab", nullptr, nullptr, "ps", "ps_5_0", 1 << 15, 0, &code[1],
                      &err[1]);
    bool ok = true;
    for (int i = 0; i < 2; ++i) {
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
                 g_dev, code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, (void **)&g_labPS));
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
    return SUCCEEDED(g_dev->CreateBlendState(&bd, &g_labBlend)) &&
           SUCCEEDED(g_dev->CreateDepthStencilState(&dd, &g_labNoDepth)) &&
           SUCCEEDED(g_dev->CreateRasterizerState(&rd, &g_labRaster)) &&
           SUCCEEDED(ORIG(PFN_CreateBuffer, g_dev, VT_Dev_CreateBuffer)(g_dev, &cd, nullptr, &g_labPsBuf));
}

// an eye's own copy of the frame, to be written into as plain values whatever the frame's format says of them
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
            logf("lab: no copy of the frame (%u x %u, format %d) to lay the mech over", bd.Width, bd.Height,
                 (int)bd.Format);
            return false;
        }
    g_labOutW = bd.Width, g_labOutH = bd.Height, g_labOutFmt = bd.Format;
    return true;
}

// vr.cpp, as a menu's frame goes into an eye's image: the picture to take - the frame itself (bb), or a copy of
// it with this eye's mech over it
ID3D11Texture2D *labEye(ID3D11DeviceContext *c, int eye, ID3D11Texture2D *bb) {
    if (!g_labOn || g_labFrame != g_frame || !g_lab[0].col || eye < 0 || eye > 1 || !bb || !c) return bb;
    RpOwn own;
    if (!g_labState) g_labState = labCreate() ? 1 : -1;
    if (g_labState < 0) return bb;
    D3D11_TEXTURE2D_DESC bd;
    bb->GetDesc(&bd);
    if (bd.SampleDesc.Count != 1 || !labOut(bd)) return bb;
    LabEye &e = g_lab[eye];
    c->CopyResource(e.out, bb);
    // the game's picture in the frame: as wide as it, its own shape, in the middle
    D3D11_VIEWPORT vp = {};
    vp.Width = (float)bd.Width, vp.Height = (float)bd.Width * (float)g_labH / (float)g_labW;
    if (vp.Height > (float)bd.Height) {
        vp.Height = (float)bd.Height, vp.Width = (float)bd.Height * (float)g_labW / (float)g_labH;
        vp.TopLeftX = floorf(((float)bd.Width - vp.Width) * 0.5f);
    }
    vp.TopLeftY = floorf(((float)bd.Height - vp.Height) * 0.5f);
    vp.MaxDepth = 1.0f;
    D3D11_MAPPED_SUBRESOURCE mp;
    if (FAILED(c->Map(g_labPsBuf, 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) return bb;
    const float cb[4] = {g_labFar, (float)g_labW / vp.Width, (float)g_labH / vp.Height, 0};
    memcpy(mp.pData, cb, sizeof cb);
    c->Unmap(g_labPsBuf, 0);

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
    ID3D11ShaderResourceView *oSRV[2] = {};
    ID3D11Buffer *oCb = nullptr;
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
    c->PSGetConstantBuffers(0, 1, &oCb);

    const FLOAT one[4] = {1, 1, 1, 1};
    ID3D11ShaderResourceView *sv[2] = {e.colSrv, e.zSrv};
    c->OMSetRenderTargets(1, &e.outRtv, nullptr);
    c->RSSetViewports(1, &vp);
    c->IASetInputLayout(nullptr);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->VSSetShader(g_labVS, nullptr, 0);
    c->PSSetShader(g_labPS, nullptr, 0);
    c->GSSetShader(nullptr, nullptr, 0);
    c->HSSetShader(nullptr, nullptr, 0);
    c->DSSetShader(nullptr, nullptr, 0);
    c->OMSetBlendState(g_labBlend, one, 0xffffffff);
    c->OMSetDepthStencilState(g_labNoDepth, 0);
    c->RSSetState(g_labRaster);
    c->PSSetShaderResources(0, 2, sv);
    c->PSSetConstantBuffers(0, 1, &g_labPsBuf);
    c->Draw(3, 0);
    if (g_labOn == 2 && eye == 0) { // (to look into it: the right eye's mech over the left eye's, both in one picture)
        ID3D11ShaderResourceView *other[2] = {g_lab[1].colSrv, g_lab[1].zSrv};
        c->PSSetShaderResources(0, 2, other);
        c->Draw(3, 0);
    }

    c->PSSetShaderResources(0, 2, oSRV);
    c->PSSetConstantBuffers(0, 1, &oCb);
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
    return e.out;
}

// vr.cpp, after the eyes have their pictures: the window on the desktop shows the left eye's
void labWindow(ID3D11DeviceContext *c, ID3D11Texture2D *bb) {
    if (!g_labOn || g_labFrame != g_frame || !g_lab[0].out || !bb || !c) return;
    RpOwn own;
    c->CopyResource(bb, g_lab[0].out);
}
