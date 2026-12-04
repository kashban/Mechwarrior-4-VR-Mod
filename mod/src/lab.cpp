// ---------------------------------------------------------------------------------------------
// The MechLab's mech in depth (a trial): [vr] menu_3d=1, on the mod's own way ([vr] api=0).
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
static ID3D11Buffer *g_labBuf, *g_labPsBuf;
static UINT g_labBufSz;
static std::unordered_map<void *, std::vector<uint8_t>> g_labCb; // a constant buffer -> what the game wrote last
static ID3D11VertexShader *g_labVS;
static ID3D11PixelShader *g_labPS;
static ID3D11BlendState *g_labBlend;
static ID3D11DepthStencilState *g_labNoDepth;
static ID3D11RasterizerState *g_labRaster;
static int g_labState; // 0: not made yet, 1: ready, -1: failed
// the menu's flat draws, each drawn once more for each eye (see "The menu in layers" below)
static float g_labLayers = 1.0f;
static UINT g_layW, g_layH, g_layWantW, g_layWantH;
static DXGI_FORMAT g_layFmt, g_layView;
static unsigned g_layFrame = ~0u;  // the frame the eyes' pictures are being drawn in
static unsigned g_layN, g_layNPrev; // the flat draws so far; the frame before had so many
static unsigned g_layMech = ~0u;   // the frame the mech's images went into the eyes' pictures in
static unsigned g_labOutFrame = ~0u; // the frame the eyes' finished pictures (out) are of
static bool g_labInOut;            // inside the renderer's "output" label
static ID3D11BlendState *g_labHalf;

void labReadIni() {
    const std::wstring ini = g_dir + L"mw4vr.ini";
    g_labOn = GetPrivateProfileIntW(L"vr", L"menu_3d", 0, ini.c_str());
    wchar_t b[64];
    GetPrivateProfileStringW(L"vr", L"menu_3d_depth", L"1.0", b, 64, ini.c_str());
    g_labDepth = (float)_wtof(b);
    GetPrivateProfileStringW(L"vr", L"menu_3d_layers", L"1.0", b, 64, ini.c_str());
    g_labLayers = (float)_wtof(b);
    if (g_labOn)
        logf("lab: [vr] menu_3d - a menu's flat draws in layers (%.2f), the MechLab's mech drawn for each eye "
             "(depth %.2f)",
             g_labLayers, g_labDepth);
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
    if (!g_menuMode || g_in3D || (void *)c != (void *)g_imm || !g_dev) return;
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
// The menu in layers.
//
// A menu's frame is a row of flat draws into a target of the game's: the backdrop first, then panels, their
// texts, a list that has dropped open, the pointer - what is drawn later lies over what was drawn before. That
// order is the only depth a flat menu has, and it is taken as one here: each of those draws is made once more
// for each eye, into a picture of that eye's own, a little to the side. (The game's own draw into its own target
// is left as it is.) Where the frame has a mech (the MechLab), what is drawn before it is the backdrop and stands
// behind the screen, the mech - its images, see above - before that, and what is drawn after it begins in the
// screen's plane and comes towards the eyes draw by draw. A frame without one goes from behind the screen to
// before it in its draws' order.
// At the frame's end the renderer's output pass (gamma, into the frame) is made for each eye's picture as well,
// and those are what the headset's eyes get; the window on the desktop shows the left eye's.
// ---------------------------------------------------------------------------------------------
static const float LAB_BEHIND = 0.60f, LAB_BEFORE = 0.12f; // metres behind and before the screen, at layers 1.0
static bool g_layHadMech, g_layMechSeen; // the frame before had a mech; this one has had its mech by now
static unsigned g_layMechAt;             // ... as the so-manieth of its draws

static bool labLayers(UINT w, UINT h, DXGI_FORMAT fmt, DXGI_FORMAT view) {
    if (g_lab[0].lay && g_layW == w && g_layH == h && g_layFmt == fmt && g_layView == view) return true;
    for (LabEye &e : g_lab) {
        if (e.layRtv) e.layRtv->Release();
        if (e.laySrv) e.laySrv->Release();
        if (e.lay) e.lay->Release();
        e.layRtv = nullptr, e.laySrv = nullptr, e.lay = nullptr;
    }
    g_layW = g_layH = 0;
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = w, td.Height = h, td.MipLevels = 1, td.ArraySize = 1, td.Format = fmt, td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    D3D11_RENDER_TARGET_VIEW_DESC rv = {};
    rv.Format = view, rv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    D3D11_SHADER_RESOURCE_VIEW_DESC sv = {};
    sv.Format = view, sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, sv.Texture2D.MipLevels = 1;
    for (LabEye &e : g_lab)
        if (FAILED(g_dev->CreateTexture2D(&td, nullptr, &e.lay)) ||
            FAILED(g_dev->CreateRenderTargetView(e.lay, &rv, &e.layRtv)) ||
            FAILED(g_dev->CreateShaderResourceView(e.lay, &sv, &e.laySrv))) {
            logf("lab: no pictures of %u x %u (format %d, seen as %d) for the menu's layers", w, h, (int)fmt, (int)view);
            return false;
        }
    g_layW = w, g_layH = h, g_layFmt = fmt, g_layView = view;
    logf("lab: the menu's layers are drawn into two pictures of %u x %u, format %d", w, h, (int)fmt);
    return true;
}

// how far to the side (the pictures' pixels) an eye sees the n-th flat draw of the frame
static float labShift(int eye, unsigned n) {
    float z; // metres before the screen
    if (g_layMechSeen && n == g_layMechAt) { // the mech: between the backdrop and the screen
        z = -0.5f * LAB_BEHIND;
    } else if (g_layMechSeen) { // after the mech
        const float span = g_layNPrev > g_layMechAt + 2 ? (float)(g_layNPrev - g_layMechAt - 2) : 1.0f;
        z = LAB_BEFORE * min((float)(n - g_layMechAt - 1) / span, 1.0f);
    } else if (g_layHadMech) { // before it: the backdrop
        z = -LAB_BEHIND;
    } else {
        const float t = g_layNPrev > 1 ? min((float)n / (float)(g_layNPrev - 1), 1.0f) : 0.0f;
        z = -LAB_BEHIND + (LAB_BEHIND + LAB_BEFORE) * t;
    }
    z *= g_labLayers;
    const float dist = g_vr.distance > 0.2f ? g_vr.distance : 2.5f, width = g_vr.width > 0.1f ? g_vr.width : 4.0f;
    const float half = 0.5f * g_vr.ipd * z / max(dist - z, 0.2f) / width * (float)g_layW;
    return eye ? -half : half; // (the right eye sees what is near further left)
}

// the mech's images of this frame, each into its eye's picture: where it stands in the order of the draws
static void labMechOver(ID3D11DeviceContext *c) {
    if (g_labFrame != g_frame || g_layMech == g_frame || !g_lab[0].col || !g_lab[0].lay) return;
    g_layMech = g_frame;
    g_layMechSeen = true, g_layMechAt = g_layN;
    if (!g_labState) g_labState = labCreate() ? 1 : -1;
    D3D11_MAPPED_SUBRESOURCE mp;
    if (g_labState < 0 || FAILED(c->Map(g_labPsBuf, 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) {
        ++g_layN; // (its place in the order stays its own)
        return;
    }
    const float cb[4] = {g_labFar, (float)g_labW / (float)g_layW, (float)g_labH / (float)g_layH, 0};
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
    c->PSSetConstantBuffers(0, 1, &g_labPsBuf);
    for (int e = 0; e < 2; ++e) {
        D3D11_VIEWPORT vp = {};
        vp.TopLeftX = labShift(e, g_layN), vp.Width = (float)g_layW, vp.Height = (float)g_layH, vp.MaxDepth = 1.0f;
        ID3D11ShaderResourceView *sv[2] = {g_lab[e].colSrv, g_lab[e].zSrv};
        c->OMSetRenderTargets(1, &g_lab[e].layRtv, nullptr);
        c->RSSetViewports(1, &vp);
        c->PSSetShaderResources(0, 2, sv);
        c->Draw(3, 0);
    }
    ++g_layN;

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
}

// a flat draw into the game's target: the game's own, and once more for each eye, to the side
static bool labLayer(ID3D11DeviceContext *c, ID3D11RenderTargetView *rt, ID3D11Resource *res,
                     const std::function<void()> &fn) {
    D3D11_TEXTURE2D_DESC td = {};
    ID3D11Texture2D *tex = nullptr;
    if (SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&tex)) && tex) {
        tex->GetDesc(&td);
        tex->Release();
    }
    if (g_layFrame != g_frame) { // the frame's first: its target is the game's; the eyes' pictures, emptied
        D3D11_RENDER_TARGET_VIEW_DESC rd = {};
        rt->GetDesc(&rd);
        const DXGI_FORMAT view = rd.Format != DXGI_FORMAT_UNKNOWN ? rd.Format : td.Format;
        if (g_layWantW && (td.Width != g_layWantW || td.Height != g_layWantH)) return false; // (a target of another kind)
        if (!td.Width || td.SampleDesc.Count != 1 || !labLayers(td.Width, td.Height, td.Format, view)) return false;
        const float black[4] = {0, 0, 0, 1};
        for (LabEye &e : g_lab) c->ClearRenderTargetView(e.layRtv, black);
        g_layNPrev = g_layN, g_layN = 0;
        g_layHadMech = g_layMechSeen, g_layMechSeen = false;
        g_layFrame = g_frame;
    }
    // (the game's target is known by its size and kind: the renderer has more than one of them in a frame)
    if (td.Width != g_layW || td.Height != g_layH || td.Format != g_layFmt) return false;
    labMechOver(c);
    fn();
    ID3D11RenderTargetView *oRT[8] = {};
    ID3D11DepthStencilView *oDSV = nullptr;
    c->OMGetRenderTargets(8, oRT, &oDSV);
    UINT vn = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE, sn = vn;
    D3D11_VIEWPORT oVP[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE], vp[1];
    D3D11_RECT oSc[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE], sc[1];
    c->RSGetViewports(&vn, oVP);
    c->RSGetScissorRects(&sn, oSc);
    for (int e = 0; e < 2 && vn; ++e) {
        const float by = labShift(e, g_layN);
        vp[0] = oVP[0], vp[0].TopLeftX += by;
        c->OMSetRenderTargets(1, &g_lab[e].layRtv, nullptr);
        c->RSSetViewports(1, vp);
        if (sn) {
            const LONG px = (LONG)lroundf(by);
            sc[0] = oSc[0], sc[0].left += px, sc[0].right += px;
            c->RSSetScissorRects(1, sc);
        }
        fn();
    }
    c->RSSetViewports(vn, oVP);
    if (sn) c->RSSetScissorRects(sn, oSc);
    c->OMSetRenderTargets(8, oRT, oDSV);
    for (ID3D11RenderTargetView *v : oRT)
        if (v) v->Release();
    if (oDSV) oDSV->Release();
    ++g_layN;
    return true;
}

// the renderer's output pass, the game's target into the frame: made for each eye's picture, into that eye's
// finished one; and into the frame itself goes the left eye's
static bool labOutput(ID3D11DeviceContext *c, ID3D11Resource *res, const std::function<void()> &fn) {
    const bool have = g_layFrame == g_frame && g_lab[0].lay;
    if (have) labMechOver(c); // (a frame without a flat draw after its mech)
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
            logf("lab: frame %u: %u flat draws in layers (%u in the frame before), the output pass reads the game's "
                 "target in slot %d",
                 g_frame, g_layN, g_layNPrev, slot);
        }
    }
    for (ID3D11ShaderResourceView *v : in)
        if (v) v->Release();
    return ok;
}

// main.cpp: a top-level label of the renderer's begins (null: it ends)
void labLabel(const wchar_t *name) { g_labInOut = name && wcsncmp(name, L"output", 6) == 0; }

// draws.cpp, in place of a flat draw of the game's (fn makes it): true - it was made here, for the game and for
// each eye
bool labFlat(ID3D11DeviceContext *c, const std::function<void()> &fn) {
    if (!g_labOn || !g_menuMode || g_in3D || (void *)c != (void *)g_imm || !g_dev) return false;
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

// vr.cpp, as a menu's frame goes into an eye's image: the picture to take - the frame itself (bb), or this eye's
// own
ID3D11Texture2D *labEye(int eye, ID3D11Texture2D *bb) {
    if (!g_labOn || g_labOutFrame != g_frame || eye < 0 || eye > 1 || !g_lab[eye].out) return bb;
    return g_lab[eye].out;
}
