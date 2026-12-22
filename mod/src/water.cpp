// ---------------------------------------------------------------------------------------------
// A plain water ([vr] water_plain=1; 0 as the mod comes: nothing here is done, not even a hook placed).
//
// mw4hook draws the water with a pixel shader of some 3100 instructions and 73 texture reads (PSWater in the build of
// 2026-12-18). A headset on its own spends a third of a frame on it as soon as water is in view, and what the
// renderer's settings take from its look does not take the work away. So the shader is told by the names of what it
// reads as the renderer makes it, and one of the mod's own is made in its place, with the same inputs and outputs:
//   kept:     the water's colour by its depth and its way to the eye, the light scattered in it, the sky mirrored,
//             the waves' slopes, the sun's glint, the fog
//   left out: shadows on the water, lamps and flashes, the scene mirrored, foam, the light's lines on the ground,
//             wakes; the waves read once each instead of twice across each other
// Read at the start. Where anything does not fit, the renderer keeps its own shader.

#include "mod.h"

// (the buffers as the renderer lays them out; only what is read here has a name that says what it is)
static const char g_waHlsl[] = R"HLSL(
cbuffer Water : register(b2) {
    float4 level, cam, screen, skyFog, ripples, sky, sun, sunColour, ambient, medium;
    row_major float4x4 clipToWorld;
    float4 ocean, oceanK, oceanLod, ground, sim, sim2, look, look2, pattern, lamps, mirror, glint;
};
cbuffer Mlr : register(b4) {
    row_major float4x4 mlrToClip;
    float4 mlrColour;
};
cbuffer Fog : register(b13) {
    float4 fog[5], fogColour, fogSun, fogSunColour, fogLook, fogHeight, fogSky;
    row_major float4x4 fogClipToWorld;
    float4 fogTarget, fogAir;
};
SamplerState smp : register(s13);
SamplerState skySmp : register(s15);
TextureCube fogCube : register(t46);
Texture2D base : register(t114);
Texture2DArray<float2> rippleTex : register(t115);
TextureCube skyTex : register(t116);
Texture2DArray<float2> slopeTex : register(t118);
Texture2D<float> behindTex : register(t124);

struct In {
    float4 pos : SV_Position;
    float3 at : TEXCOORD0;    // the surface, world
    float fogOld : TEXCOORD1; // the game's own fog, where the renderer has none
    float3 lattice : TEXCOORD2; // the waves' place, and how high they go here
    float w : TEXCOORD4;
    nointerpolation uint id : TEXCOORD3;
};
struct Out {
    float4 add : SV_Target0;  // put on the picture
    float4 keep : SV_Target1; // ... of which this share stays
};

// the slopes of two of the waves' pictures, one after the other; wide: the pixel taken so many times larger
float2 waves(Texture2DArray<float2> t, float2 uv, float frame, float count, float wide) {
    const float a = floor(frame), b = a + 1 >= count ? 0 : a + 1;
    const float2 dx = ddx(uv) * wide, dy = ddy(uv) * wide;
    return lerp(t.SampleGrad(smp, float3(uv, a), dx, dy), t.SampleGrad(smp, float3(uv, b), dx, dy), frame - a) * 2 - 1;
}
float3 linearOf(float3 c) { return c <= 0.04045 ? c / 12.92 : pow(abs((c + 0.055) / 1.055), 2.4); }

// the fog's layer over the ground: the mean of exp(-h) along the way from h0 to h1, both below 0 counted as 1
float layerTail(float a, float b) { // ... both above 0
    const float d = abs(b - a);
    return exp(-min(a, b)) * (d > 0.001 ? (1 - exp(-d)) / max(d, 0.001) : 1 - 0.5 * d);
}
float layerMean(float a, float b) {
    const float lo = min(a, b), hi = max(a, b);
    if (hi <= 0) return 1;
    if (lo >= 0) return layerTail(a, b);
    const float under = -lo / (hi - lo);
    return under + (1 - under) * layerTail(0, hi);
}

[earlydepthstencil] Out ps(In i) {
    const float3 away = cam.xyz - i.at;
    const float dist = sqrt(max(dot(away, away), 1e-6));
    const float3 eye = away / dist; // from the surface to the eye
    const bool below = eye.y < 0;

    // what lies behind the surface
    const float2 ndc = (i.pos.xy + screen.zw) * screen.xy * float2(1, -1) + float2(-1, 1);
    float4 p = mul(clipToWorld, float4(ndc, behindTex.Load(int3(i.pos.xy, 0)), 1));
    p.xyz /= p.w;
    const float way = below ? dist : max(dot(i.at - p.xyz, eye), 0); // through the water
    const float deep = below ? 0 : max(level.x - p.y, 0);

    // what a metre of it takes: pure water's, the murk, the colours the map's water lacks, what it scatters
    uint bw, bh, mips;
    base.GetDimensions(0, bw, bh, mips);
    const float3 c = base.SampleLevel(smp, float2(0.5, 0.5), mips - 1).rgb * mlrColour.rgb;
    const float3 take = medium.x + float3(0.4, 0.065, 0.02) + medium.w * (1 - c / max(max(c.r, c.g), max(c.b, 0.001))) + ambient.w;

    // the sun in the water
    const bool sunny = sun.w > 0 && sun.y > 0.01;
    float into = 1 - sun.y;
    into = sunny ? 0.98 - 0.98 * into * into * into * into * into : 0;
    const float3 bent = -0.750188 * sun.xyz - float3(0, sqrt(max(1 - 0.562781 * (1 - sun.y * sun.y), 0)) - 0.750188 * sun.y, 0);
    const float steep = sunny ? max(-bent.y, 0.05) : 1;

    // the waves; what the distance blurs of them makes the surface rougher: the slopes' variance that a pixel of so
    // many texels leaves out (fitted to what the renderer measures of its pictures and tells in its log). Each is read
    // once where the renderer lays two across each other: as much higher here.
    float2 slope = 0;
    float rough = glint.y * glint.y;
    const float wide = exp2(0.5 * sky.y * (1 - abs(eye.y))); // (seen at a flat angle they would shimmer)
    const float foot = wide * sqrt(length(ddx(i.lattice.xy)) * length(ddy(i.lattice.xy)));
    if (oceanK.w > 0 && oceanK.y > 0) {
        const float k = 1.12 * oceanK.y * i.lattice.z;
        slope += waves(slopeTex, i.lattice.xy * ocean.x, ocean.y, ocean.w, wide) * k;
        rough += 0.154 * k * k * (1 - pow(max(foot * ocean.x * oceanLod.z, 1), -0.66));
    }
    if (ripples.w > 0) {
        const float k = 1.17 * ripples.w;
        slope += waves(rippleTex, i.lattice.xy * ripples.x, ripples.y, ripples.z, wide) * k;
        rough += 0.158 * k * k * (1 - pow(max(foot * ripples.x * sky.x, 1), -0.6));
    }
    rough = min(rough, 1);
    const float3 n = normalize(float3(slope.x, 1, slope.y));
    const float blur = sqrt(sqrt(rough));

    // the sky in it
    const float ne = dot(n, eye);
    float3 r = 2 * ne * n - eye;
    r.y = abs(r.y);
    float3 mirrored;
    if (sky.z > 0) {
        uint sw, sh, sm;
        skyTex.GetDimensions(0, sw, sh, sm);
        mirrored = skyTex.SampleLevel(smp, r, blur * (sm - 1)).rgb * sky.z;
    } else mirrored = linearOf(saturate(skyFog.rgb));
    float f = 1 - min(abs(ne), 1);
    f = 0.02 + (max(1 - blur, 0.02) - 0.02) * f * f * f * f * f;

    // the ground through it: lit by the sun and the sky through the water above it, then dimmed on its way up
    const float3 direct = sunny ? sun.y * sunColour.rgb : 0;
    const float3 lit = (direct * into * exp(-deep * take / steep) + ambient.rgb * exp(-1.2 * deep * take)) /
                       max(direct + ambient.rgb, 0.0001);
    const float3 keep = saturate(lit * (1 - f) * exp(-way * take));

    // the light the water itself gives off
    const float up = abs(eye.y);
    const float3 sunWay = take * (up / steep + 1), skyWay = take * (1 + 1.2 * up);
    const float phase = 0.36 / (12.566371 * pow(max(1.64 - 1.6 * dot(bent, eye), 0.0001), 1.5));
    const float3 given = (phase * 3.141593 * into * sunColour.rgb * (1 - exp(-way * sunWay)) / sunWay +
                          0.1014 * ambient.rgb * (1 - exp(-way * skyWay)) / skyWay) * ambient.w;
    float3 add = given * (1 - f) + (below ? given : mirrored) * f;

    // the sun's glint
    if (sunny && !below && look.x > 0) {
        const float3 m = normalize(float3(n.x * glint.x, n.y, n.z * glint.x));
        const float ml = dot(m, sun.xyz), me = dot(m, eye);
        if (ml > 0 && me > 0) {
            const float3 h = normalize(eye + sun.xyz);
            const float a = max(rough * glint.x * glint.x + glint.y * glint.y, 0.0004), c2 = max(dot(m, h), 0.0001) * max(dot(m, h), 0.0001);
            const float d = exp((1 - 1 / c2) / a) / (3.141593 * a * c2 * c2);
            float g = 1 - saturate(dot(eye, h));
            g = 0.02 + 0.98 * g * g * g * g * g;
            add += sunColour.rgb * (look.x * 3.141593 * d * g * saturate(4 * ml) / (4 * max(me, 0.05)));
        }
    }

    // the fog, as the renderer lays it over the world
    float clear;
    float3 haze, air = 0;
    const float whole = max(1 - keep.r, 0.0001);
    if (fogColour.w > 0) {
        const float3 to = i.at - fog[2].xyz;
        const float len = max(length(to), 0.0001), t = (len - fog[0].x) * fog[0].z;
        const float3 dir = to / len;
        clear = fogHeight.w <= 0 ? saturate(1 - t) : t <= 0 ? 1 : exp(-3 * t * t);
        if (fog[0].w < 255)
            clear = min(clear, clamp((dot(i.at - fog[3].xyz, fog[4].xyz) - fog[1].x) * fog[1].z + fog[0].w, fog[0].w, 255) / 255);
        if (fogHeight.x > 0 && fogHeight.y > 0)
            clear *= exp(-len * fogHeight.y * 0.693147 / max(fog[0].y, 1) *
                         layerMean((fog[2].y - fogHeight.z) * fogHeight.x, (i.at.y - fogHeight.z) * fogHeight.x));
        haze = fogColour.rgb;
        if (fogSky.x > 0 && fogSky.z > 0) {
            const float3 q = normalize(float3(dir.x, max(dir.y, 0.02 * length(dir.xz)), dir.z) + float3(0, 0, 1e-6));
            haze = lerp(haze, fogCube.SampleLevel(skySmp, q, fogSky.y).rgb * fogSky.w, fogSky.x);
        }
        if (fogSun.w > 0) {
            const float e = fogLook.y, one = 1 - e;
            const float glow = pow(max(one * one / max(1 + e * e - 2 * e * dot(dir, fogSun.xyz), 0.0001), 0), 1.5);
            const float3 luma = float3(0.2126, 0.7152, 0.0722);
            float3 hue = fogSunColour.rgb / max(dot(fogSunColour.rgb, luma), 0.0001);
            hue += hue * fogLook.z * float3(0.25, -0.1, -0.4);
            if (fogLook.x > 0) haze += hue * (glow * fogLook.x * dot(haze, luma));
            if (fogAir.x > 0) air = hue * (glow * min(len / max(fog[0].y, 1), 1) * fogAir.x * dot(fogColour.rgb, luma));
        }
    } else {
        haze = linearOf(saturate(skyFog.rgb)) * skyFog.w;
        clear = i.fogOld;
    }
    haze = pow(max(haze, 0), 1 / 2.2);
    add = min(whole * pow(max(lerp(haze, pow(max(add / whole + air, 0), 1 / 2.2), clear), 0), 2.2), 60000);

    Out o;
    if (cam.w > 0) o.add = float4(add, 1 - dot(keep, 1.0 / 3));
    else { // (no light beyond white in this picture: its values as a display takes them)
        const float3 s = saturate(add / max(1 - keep, 0.0001));
        o.add = float4((1 - keep) * (s <= 0.0031308 ? 12.92 * s : 1.055 * pow(s, 1 / 2.4) - 0.055), 0);
    }
    o.keep = float4(keep, 1);
    return o;
}
)HLSL";

static bool waHas(const void *code, SIZE_T n, const char *name) {
    const char *b = (const char *)code, *e = b + n;
    return std::search(b, e, name, name + strlen(name) + 1) != e;
}

static HRESULT STDMETHODCALLTYPE H_WaterPixelShader(ID3D11Device *d, const void *code, SIZE_T n, ID3D11ClassLinkage *l,
                                                    ID3D11PixelShader **out) {
    const PFN_CreateShader make = ORIG(PFN_CreateShader, d, VT_Dev_CreatePixelShader);
    // (the names of what it reads stand in the code; no other shader of the renderer reads all of these)
    if (!out || !code || n < 20000 || !waHas(code, n, "g_wCaustics") || !waHas(code, n, "g_wSlopes") ||
        !waHas(code, n, "g_wReflection") || !waHas(code, n, "g_fSky"))
        return make(d, code, n, l, (void **)out);
    if (!g_compile) {
        wchar_t sys[MAX_PATH];
        const UINT len = GetSystemDirectoryW(sys, MAX_PATH);
        if (len && len < MAX_PATH - 32) {
            wcscat_s(sys, L"\\d3dcompiler_47.dll");
            if (HMODULE m = LoadLibraryW(sys)) g_compile = (PFN_D3DCompile)GetProcAddress(m, "D3DCompile");
        }
    }
    ID3DBlob *b = nullptr, *err = nullptr;
    HRESULT hr = E_FAIL;
    if (g_compile)
        hr = g_compile(g_waHlsl, sizeof(g_waHlsl) - 1, "water", nullptr, nullptr, "ps", "ps_5_0", 1 << 15, 0, &b, &err);
    if (SUCCEEDED(hr) && b) hr = make(d, b->GetBufferPointer(), b->GetBufferSize(), nullptr, (void **)out);
    logf("water: [vr] water_plain - the renderer's water shader (%u bytes) %s%s", (unsigned)n,
         SUCCEEDED(hr) ? "is replaced by a plain one" : "stays: the plain one could not be made - ",
         SUCCEEDED(hr) || !err ? "" : (const char *)err->GetBufferPointer());
    if (b) b->Release();
    if (err) err->Release();
    return SUCCEEDED(hr) ? hr : make(d, code, n, l, (void **)out);
}

void waterHook(ID3D11Device *dev) {
    static int want = -1;
    if (want < 0) want = GetPrivateProfileIntW(L"vr", L"water_plain", 0, (g_dir + L"mw4vr.ini").c_str()) != 0;
    if (want && dev && patch(dev, VT_Dev_CreatePixelShader, (void *)H_WaterPixelShader))
        logf("water: [vr] water_plain - the device's pixel shaders are looked through");
}
