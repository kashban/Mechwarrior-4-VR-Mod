// ---------------------------------------------------------------------------------------------
// A cockpit of our own: a mesh (tools/cockpit_convert.py -> mw4vr_cockpits\<name>.mwc) drawn in
// place of the game's cockpit. The game's cockpit is its CPU-path geometry nearer than the cockpit
// range; our replacement shader for that path throws those vertices away while this is on, and at
// the first such draw of each eye's pass of the main camera the mesh is drawn into the same
// targets: fixed in the game camera's own space (the head pose undone, like the game's cockpit),
// with the game's projection, depth and TAA jitter. Lighting: the world's own light as the eye's picture shows it
// (mw5Light: brighter from the sky's side, darker from the ground's, dark at night), a fixed lamp in the cockpit,
// the emissive map. Off until Ctrl+F11 ([vr] mw5_cockpit names the file; mw5_on=1 starts with it on).
// Ctrl+Alt+arrows: the eye forward / back / up / down in the mesh (2 cm); Ctrl+Alt+PgUp / PgDn: its size.
// A cockpit's own settings - the eye, the size, what its monitors show - are in mw4vr_cockpits\<name>.ini
// ([cockpit], written by the converter); without that file the [vr] mw5_* values of mw4vr.ini hold.
// Ctrl+Alt+F11 takes the next cockpit file (with Shift the one before) and remembers it for the mech one sits
// in (mw4vr_mechs.ini: mw5_cockpit in the mech's section), or as [vr] mw5_cockpit while no mech is known.

#include "mod.h"
#include <system_error>
#include <thread>

struct Mw5Group {
    ID3D11Buffer *vb, *ib;
    UINT nIdx;
    ID3D11ShaderResourceView *clr, *ems;
    int screen;      // 0: the mesh; n + 1: monitor n, shown with a part of the game's HUD
    float aspect;    // a monitor's width / height
    float centre[3]; // its middle in the mesh
    bool paint;      // painted metal: drawn with the patches, the wear and the gloss of MW5's own
};
static volatile int g_m5Looked; // the monitor the pilot looks at (n + 1; 0: none), for Ctrl+Alt+1..5
// The parts of the HUD image (u0 v0 u1 v1): radar, target, damage, lance list, weapons; and the top strip between
// the last two (compass, mission texts; its lower edge is [vr] hud_top). What no monitor shows of them is shown on
// the cockpit's glass: [cockpit] glass_<name> = degrees right, degrees up, width in degrees (width 0: not shown).
// The radar's part is a strip: heat and coolant left of the radar, the speed right of it. In a wide picture (a
// screen's; core.h, mcRadarAlone) those stand far from the radar, and a monitor showed it at a third of its width:
// there a monitor given the strip shows the radar alone, and what is left of the strip on either side are two
// parts more (heat, speed: on the glass, or on monitors of their own) - while a monitor shows the radar.
#define M5_PARTS 8
enum { M5_TOP = 5, M5_HEAT = 6, M5_SPEED = 7 };
// a key of this unit's: the keyboard's, or one the hand controllers' HUD mode holds (pad.cpp; none without it)
static SHORT m5Key(int vk) { return (SHORT)(GetAsyncKeyState(vk) | padHudKey(vk)); }
static const wchar_t *const g_m5PartKey[M5_PARTS] = {L"radar", L"target", L"damage", L"lance",
                                                     L"weapons", L"top",  L"heat",   L"speed"};
static const wchar_t *const g_m5PartName[M5_PARTS] = {L"radar",   L"target",    L"damage",           L"lance list",
                                                      L"weapons", L"top strip", L"heat and coolant", L"speed"};
// (heat, speed: as in a picture of 16:9 - what they are now: mw5PartNow)
static const float g_m5Part[M5_PARTS][4] = {{0.320f, 0.770f, 0.690f, 0.990f}, {0.000f, 0.772f, 0.180f, 1.000f},
                                            {0.820f, 0.772f, 1.005f, 1.000f}, {0.000f, 0.000f, 0.243f, 0.108f},
                                            {0.716f, 0.000f, 1.000f, 0.124f}, {0.243f, 0.000f, 0.716f, 0.120f},
                                            {0.320f, 0.770f, 0.438f, 0.990f}, {0.562f, 0.770f, 0.690f, 0.990f}};
static const float g_m5LanceMenu = 0.435f; // the lance list with its open orders menu reaches this far down
// ... or further: under a list of seven mechs the menu begins lower, and its last orders hung below the part - they
// stood far ahead in the view, cut off from the rest. How far down the menu reaches now, as found in the HUD image
// (vr.cpp, wideProbe); 0: not below g_m5LanceMenu.
static float g_m5LanceDown;
// That answer comes a picture or more late: a menu just opened stood far ahead for so long, before it was the
// part's. So the far HUD leaves the rows a menu can reach (under seven mechs: down to here) to the part - unless
// something else was found in them, a message of the game's: that is shown far, as before.
static const float g_m5LanceHold = 0.60f;
static bool g_m5LanceOther;
void mw5LanceColumn(float *u, float *v) { *u = 0.5f * (g_m5Part[3][0] + g_m5Part[3][2]), *v = g_m5LanceMenu; }
void mw5LanceDown(float v, bool other) { g_m5LanceDown = v, g_m5LanceOther = other; }
float mw5LanceHoldTo() { return g_m5LanceHold; }
static float mw5LanceBottom() { return max(g_m5LanceMenu, g_m5LanceDown); }
static const float g_m5WeaponsLeft =
    0.700f; // where the weapon list's frame begins (its part for a monitor begins inside it)
// The weapon list on a monitor: as long as the mech has weapons. The column of the HUD image that tells how far
// down the list drawn reaches (through its bars), and that end as found there (vr.cpp, wideProbe; 0: none yet).
// The monitor's part ends there - unless it was changed by hand (core.h, mcListBottom).
static const float g_m5WeaponsColumn = 0.800f;
static float g_m5WeaponsDown;
float mw5WeaponsColumn() { return g_m5WeaponsColumn; }
void mw5WeaponsDown(float v) {
    static float cand;
    static int count;
    const float was = g_m5WeaponsDown;
    g_m5WeaponsDown = mcListSettle(was, v, &cand, &count, 30);
    if (g_m5WeaponsDown != was)
        logf("mw5: the weapon list drawn reaches down to %.3f - a monitor that shows it as it comes shows that much",
             g_m5WeaponsDown);
}
static const float g_m5GlassDef[M5_PARTS][3] = {{0, -17, 11}, {-26, -14, 8}, {26, -14, 8}, {-32, 20, 9},
                                                {32, 20, 11}, {0, 22, 15},   {-15, -2.5f, 5}, {15, -2.5f, 5}};
static float g_m5Glass[M5_PARTS][4];  // degrees right, up, width; metres away
static bool g_m5GlassSaved[M5_PARTS]; // set by hand (in the cockpit's file); the others are placed automatically
static float g_m5GlassDistDef = 1.2f; // [cockpit] glass_distance_m: a part's distance where nothing else says
static std::vector<float> g_m5Pos;    // the mesh's vertices (x y z each) and triangles, for finding its windows
static std::vector<uint32_t> g_m5Tri;
static void mw5GlassFit();
static bool g_m5GlassOn = true; // [vr] mw5_glass
static bool g_m5All; // Ctrl+Alt+Shift+8: the keys change all parts together (the row without a cockpit of ours)
static int g_m5GlassLast =
    -1; // the part chosen (Ctrl+Alt+Shift+1..6) or placed last: what the Ctrl+Alt+Shift keys change
static ULONGLONG g_m5HiUntil; // until then that part is framed in the HUD picture, to show which one the keys change
static void mw5HiTouch() { g_m5HiUntil = GetTickCount64() + 6000; }
#define MW5_GROUPS 40
static Mw5Group g_m5[MW5_GROUPS];
static int g_m5N;
int g_mw5State; // 0: not loaded yet, 1: ready, -1: failed (stays off)
volatile bool g_mw5On;
static bool g_mw5IniRead;
wchar_t g_mw5Name[64];
static float g_mw5Scale = 1, g_mw5Eye[3], g_mw5Ems = 1.5f, g_mw5Amb = 0.45f;
static int g_mw5LinearOut, g_mw5Reversed = 1;
#define M5_CB_FLOATS 128 // the shader's constants (C), in floats
// [vr] mw5_shade: the shade in corners and gaps (0: none .. 1); mw5_sun: light of the brightest place in the picture
// from its side (0: none .. 1); mw5_glow: the monitors' and lamps' light on what is about them; mw5_gloss: gloss on
// every part; mw5_reflect: the sky on faces seen at a flat angle
static float g_m5Shade = 1, g_m5Sun = 1, g_m5Glow = 0.5f, g_m5Gloss = 0.1f, g_m5Reflect = 0.5f;
// the world's light on the cockpit: [vr] mw5_light (0: the fixed lamp alone .. 1), mw5_light_floor (the least light)
static float g_m5LightOn = 1, g_m5LightFloor = 0.3f, g_m5LightIn = 0.55f;
// painted metal (the parts the converter marks; mw4vr_cockpits\mw4vr_paint.mwd, made by it, holds the picture for it)
static ID3D11ShaderResourceView *g_m5Detail;
static bool g_m5DetailTried;
static float g_m5Paint = 1, g_m5PaintWear = 0.5f; // [vr] mw5_paint (0: plain colours), mw5_paint_wear
static float g_mw5DepthFront = 0.92f;
static ID3D11VertexShader *g_m5VS;
static ID3D11PixelShader *g_m5PS;
static ID3D11InputLayout *g_m5IL;
static ID3D11Buffer *g_m5CB;
static ID3D11SamplerState *g_m5Samp;
static ID3D11BlendState *g_m5Blend;
static ID3D11RasterizerState *g_m5RS;
static ID3D11DepthStencilState *g_m5DS[2]; // [1]: reversed depth
// the monitors: the game's HUD image of the last frame (a copy, made at Present), and the part of it each shows
#define MW5_SCREENS 8
static ID3D11Texture2D *g_m5Hud;
static ID3D11ShaderResourceView *g_m5HudSrv;
static UINT g_m5HudW, g_m5HudH;
static int g_m5Screens;
static float g_m5Rect[MW5_SCREENS][4]; // u0 v0 u1 v1 of the HUD image; u1 <= u0: dark
static float g_m5Alt[MW5_SCREENS][6];  // a second part (u0 v0 u1 v1) and its probe point (u v); u1 <= u0: none
// ... as shown now: the lance list's is as long as its open orders menu (under seven mechs the menu's end hung
// below the part: cut off on the monitor, and shown far ahead). The monitor shows the longer part whole, smaller.
// The zoom window in the monitors' HUD image (u0 v0 u1 v1, with a rim for the game's frame of it; u1 <= u0: none).
// It opens over the middle and reaches into the parts beside it: its corner stood on the lance list's monitor. A
// monitor leaves it out, unless the window's middle lies in its part.
static float g_m5Hole[4];
// the HUD picture's width / height (0: none yet)
static float mw5HudAspect() {
    const float pw = g_hudW ? (float)g_hudW : (float)g_m5HudW;
    return g_m5HudH ? pw / (float)g_m5HudH : 0;
}
// Heat (with the coolant beside it) and speed as the renderer itself names them, where its interface does (the
// build of 2026-12-18 on; [vr] hud_parts=0: not asked): the rectangle all their vertices lie in, as the HUD is
// scaled and placed now - no number of ours measured in one picture. A bar's rectangle may change with what it
// shows: the largest seen counts, so a part does not change its size on the glass; anew when the HUD's picture
// has another shape.
static bool g_m5HostOn = true;
static float g_m5Host[2][4], g_m5HostAspect;
static bool g_m5HostHas[2];
static unsigned g_m5HostAt;
void mw5HostPartsBegin() {
    const float a = mw5HudAspect();
    if (!(fabsf(a - g_m5HostAspect) < 0.01f)) g_m5HostHas[0] = g_m5HostHas[1] = false, g_m5HostAspect = a;
}
void mw5HostPart(const char *name, const float *rc) {
    if (!g_m5HostOn || !name || !rc) return;
    const int k = !strcmp(name, "HUDHeat") || !strcmp(name, "HUDCoolant") ? 0 : !strcmp(name, "HUDSpeed") ? 1 : -1;
    // (a rectangle of the picture, and no larger than a bar can be)
    if (k < 0 || !(rc[0] >= 0 && rc[1] >= 0 && rc[2] <= 1 && rc[3] <= 1 && rc[2] > rc[0] && rc[3] > rc[1] &&
                   rc[2] - rc[0] < 0.3f && rc[3] - rc[1] < 0.4f))
        return;
    float *h = g_m5Host[k];
    if (!g_m5HostHas[k]) {
        memcpy(h, rc, 4 * sizeof(float));
        logf("mw5: the renderer names the HUD's %s: %.3f, %.3f - %.3f, %.3f of the picture - that is the part",
             k ? "speed" : "heat", rc[0], rc[1], rc[2], rc[3]);
    } else {
        h[0] = min(h[0], rc[0]), h[1] = min(h[1], rc[1]), h[2] = max(h[2], rc[2]), h[3] = max(h[3], rc[3]);
    }
    g_m5HostHas[k] = true, g_m5HostAt = g_frame;
}
// that rectangle with a rim of four thousandths (a glow at its edge), or null: not told lately
static bool mw5HostRect(int k, float *r) {
    if (!g_m5HostHas[k] || g_frame - g_m5HostAt > 120) return false;
    const float rim = 0.004f;
    r[0] = max(0.0f, g_m5Host[k][0] - rim), r[1] = max(0.0f, g_m5Host[k][1] - rim);
    r[2] = min(1.0f, g_m5Host[k][2] + rim), r[3] = min(1.0f, g_m5Host[k][3] + rim);
    return true;
}
// a part's piece of the HUD image now: heat and speed are what the radar alone leaves of its strip (empty: nothing,
// the strip is one thing) - or what the renderer names
static void mw5PartNow(int p, float *r) {
    memcpy(r, g_m5Part[p], sizeof g_m5Part[p]);
    if (p < M5_HEAT) return;
    float u0, u1, heatTo, speedFrom, cut;
    const bool alone = mcRadarAlone(g_m5Part[0], mw5HudAspect(), &u0, &u1);
    if (alone && mw5HostRect(p == M5_HEAT ? 0 : 1, r)) return;
    mcRadarBars(u0, u1, mw5HudAspect(), &heatTo, &speedFrom, &cut);
    if (p == M5_HEAT) r[2] = alone ? heatTo : r[0];
    if (p == M5_SPEED) r[0] = alone ? speedFrom : r[2];
    r[1] += cut * (r[3] - r[1]);
}
// a monitor's part as shown now: the weapon list's is as long as the list drawn, the radar's strip (as it comes:
// nobody changed it by hand) is the radar alone in a wide picture
static void mw5RectNow(int s, float *r) {
    memcpy(r, g_m5Rect[s], sizeof g_m5Rect[s]);
    float u0, u1;
    if (mcRectIs(r, g_m5Part[0]) && mcRadarAlone(g_m5Part[0], mw5HudAspect(), &u0, &u1)) r[0] = u0, r[2] = u1;
    r[3] = mcListBottom(r, g_m5Part[4], g_m5WeaponsDown, g_m5LanceMenu);
}
static void mw5AltNow(int s, float *a) {
    float u, v;
    mw5LanceColumn(&u, &v);
    memcpy(a, g_m5Alt[s], sizeof g_m5Alt[s]);
    a[3] = mcAltBottom(a, u, 0.5f * (g_m5Part[3][1] + g_m5Part[3][3]), g_m5LanceDown);
}
static float g_m5Turn[MW5_SCREENS]; // degrees the monitor's picture is turned clockwise within the monitor
static float g_m5ScreenGain = 1, g_m5RedBoost = 6;
static int g_mw5ScreensWanted = 1;
static bool g_mw5Own;      // this cockpit has a settings file of its own
static int g_mw5Mech = -2; // the mech profile the cockpit was chosen for (-1: none known)

static std::wstring mw5OwnIni() { return g_dir + L"mw4vr_cockpits\\" + g_mw5Name + L".ini"; }

static const char g_m5Hlsl[] = R"HLSL(
cbuffer Frame : register(b0) {
    float4 g_screen;   // z > 0: TAA jitter on
    float4 g_rtJitter; // zw: jitter in clip units
    float4 g_rtOrigin;
};
cbuffer C : register(b13) {
    row_major float4x4 M; // mesh -> this eye's view space (x right, y up, z forward)
    float4 proj;          // P00, P11, n, reversed depth
    float4 lamp;          // xyz: towards the lamp (mesh space); w: the share of the depth range kept for the mesh alone
    float4 par;           // emissive, ambient, linear output, > 0: a monitor
    float4 scr;           // a monitor: the part of the HUD image, u0 v0 u1 v1
    float4 scr2;          // z: gain; w: dark red times this at most; xy: see alt2
    float4 alt;           // a second part, shown while the HUD image is not empty at the probe point (z <= x: none)
    float4 alt2;          // zw: the probe point; scr2.xy .. alt2.xy: left out of the part (the zoom window; x <= x: none)
    float4 rot;           // the monitor's uv (about its middle) -> the part's (about its middle): xy the row for u, zw for v
    float4 rot2;          // as rot, for the second part
    float4 eye;           // xyz: the eye in the mesh; w > 0: painted metal, as strongly
    float4 pnt;           // x: how much of the paint is worn off; yz: the view's middle off the eye's axis (clip x, y for z = 1)
                          // w: a monitor's part moved down by this much of its height (a list hangs at the top)
    float4 env[6];        // the world's light from the mesh's right, left, above, below, ahead, behind (rgb, as the
                          // picture has it); [0].w: how much of it is used (0: none), [1].w: the least light
    float4 key;           // xyz: towards the brightest place of the picture (mesh space); w: how much it stands out
    float4 keyc;          // rgb: its colour (1: a day's picture); w: how much of the corners' shade is used
    float4 glow[8];       // the monitors: xyz the middle, w how brightly it lights what is about it (0: not)
    float4 misc;          // x: gloss on every part; y: the sky on faces seen flat; z: the lamps' halo
};
struct VSIn { float3 pos : POSITION; float3 nrm : NORMAL; float2 uv : TEXCOORD0; };
struct VSOut { float4 pos : SV_Position; float3 nrm : NORMAL; float2 uv : TEXCOORD0; float3 mp : TEXCOORD1; };
VSOut vs(VSIn v) {
    VSOut o;
    float3 p = mul(M, float4(v.pos, 1)).xyz;
    // depth: the mesh is drawn larger than life (the cockpit's scale), so the ground would cut through its floor;
    // its depth is pressed into the nearest part of the range, in front of everything of the world
    float k = lamp.w;
    o.pos = float4(proj.x * p.x + pnt.y * p.z, proj.y * p.y + pnt.z * p.z, proj.w > 0 ? k * p.z + (1 - k) * proj.z : (1 - k) * (p.z - proj.z), p.z);
    if (g_screen.z > 0) o.pos.xy += g_rtJitter.zw * p.z;
    o.nrm = v.nrm;
    o.uv = v.uv;
    o.mp = v.pos;
    return o;
}
Texture2D tc : register(t0);
Texture2D te : register(t1);
Texture2D th : register(t2);
Texture2D td : register(t3); // painted metal: rg the fine grain's slope, b the patches' lightness
SamplerState sm : register(s0);
// the picture laid flat on the mesh from its three sides (w: the normal's squares), s times a metre
float4 flatOn(float3 p, float3 w, float s) {
    return td.Sample(sm, p.zy * s) * w.x + td.Sample(sm, p.xz * s) * w.y + td.Sample(sm, p.xy * s) * w.z;
}
// the world's light from the side d looks to
float3 envOf(float3 d) {
    float3 w = d * d;
    return (w.x * (d.x > 0 ? env[0].rgb : env[1].rgb) + w.y * (d.y > 0 ? env[2].rgb : env[3].rgb) +
            w.z * (d.z > 0 ? env[4].rgb : env[5].rgb)) / 0.55;
}
float4 ps(VSOut i) : SV_Target {
    if (par.w > 0) { // a monitor: its part of the HUD image, whole, on black
        float4 r = scr;
        float4 f = rot;
        float down = pnt.w;
        if (alt.z > alt.x) {
            float4 t = th.SampleLevel(sm, alt2.zw, 0);
            if (max(max(t.r, t.g), max(t.b, t.a)) > 0.02) {
                r = alt;
                f = rot2;
                down = 0;
            }
        }
        float2 q = float2(dot(i.uv - 0.5, f.xy), dot(i.uv - 0.5, f.zw) + down);
        float3 h = 0;
        float2 uv = lerp(r.xy, r.zw, q + 0.5);
        bool hole = alt2.x > scr2.x && uv.x > scr2.x && uv.x < alt2.x && uv.y > scr2.y && uv.y < alt2.y;
        if (r.z > r.x && abs(q.x) < 0.5 && abs(q.y) < 0.5 && !hole) h = th.SampleLevel(sm, uv, 0).rgb * scr2.z;
        // dark red (an enemy's weapon list: black letters on a translucent red bar, dim without the scene behind it): brighter
        // (a weapon's state is its bar's colour - green, yellow, red: the red stays clearly red, less of its green)
        if (scr2.w > 1 && h.r > 0.06 && h.r > 1.6 * h.g && h.r > 1.6 * h.b) {
            float k = min(scr2.w, max(1.0, 0.9 / h.r));
            h *= float3(k, 1 + (k - 1) * 0.4, k);
        }
        h += 0.012;
        if (par.z > 0) h = pow(saturate(h), 2.2);
        return float4(h, 1);
    }
    // (the normal's length is the corner's shade, written at loading: 1 open, less in corners and gaps)
    float nl = length(i.nrm);
    float3 n = nl > 0.001 ? i.nrm / nl : float3(0, 1, 0);
    float ao = lerp(1, pow(saturate(nl > 0.001 ? nl : 1), 0.75), keyc.w);
    float3 a = tc.Sample(sm, i.uv).rgb;
    float3 v = normalize(eye.xyz - i.mp);
    // the lamp: the cockpit's own, or the brightest place of the picture where one stands out
    float3 ld = normalize(lerp(lamp.xyz, key.xyz, key.w));
    float gloss = 0;
    if (eye.w > 0) {
        // MW5's painted metal has no picture: a colour, large patches of lighter and darker over it, the paint worn
        // off to the metal in places, a fine grain, and gloss
        float3 w = n * n;
        float patch = flatOn(i.mp, w, 1.3).b;
        // (dark paint shows little of it: black parts are no painted steel)
        float worn = pnt.x * smoothstep(0.50, 0.38, flatOn(i.mp + 0.37, w, 3.7).b) * saturate(0.1 + 4 * dot(a, 0.333));
        float2 g = (flatOn(i.mp, w, 9).rg * 2 - 1) * 1.5 * eye.w;
        a *= lerp(1, saturate(0.55 + 0.6 * patch), eye.w);
        a = lerp(a, float3(0.42, 0.42, 0.44), worn * eye.w);
        n = normalize(n + float3(0, g.y, g.x) * w.x + float3(g.x, 0, g.y) * w.y + float3(g.x, g.y, 0) * w.z);
        float3 h = normalize(v + ld);
        gloss = pow(saturate(dot(n, h)), 28) * lerp(0.18, 0.50, worn) * eye.w;
    } else {
        gloss = pow(saturate(dot(n, normalize(v + ld))), 40) * misc.x; // (every part: a little)
    }
    float lam = saturate(dot(n, ld) * 0.5 + 0.5);
    float3 l = par.y + (1 - par.y) * lam;
    float3 sky = 0;
    if (env[0].w > 0) {
        // What the world sends from the side a face looks to (0.55: a day's picture - there the cockpit is as bright
        // as under the lamp alone). Its colour only in part: a cockpit all green over grass is no cockpit.
        float3 k = envOf(n);
        k = lerp(dot(k, 0.3333), k, 0.5);
        k = clamp(k, env[1].w, 1.7) * (0.72 + 0.28 * lam);
        // the brightest place - the sun, a fire, a shot: its light falls straight on the faces turned to it
        k += keyc.rgb * (key.w * 0.6 * saturate(dot(n, key.xyz)));
        l = lerp(l, k, env[0].w);
        gloss *= lerp(1, saturate(dot(k, 0.3333)), env[0].w);
        // seen at a flat angle a face mirrors what lies beyond it
        float f = 1 - saturate(dot(n, v));
        f *= f;
        sky = envOf(reflect(-v, n)) * (0.03 + 0.5 * f * f) * misc.y * env[0].w;
    }
    // the monitors light what lies before them (they look at the pilot)
    float3 gl = 0;
    for (int j = 0; j < 8; ++j) {
        if (glow[j].w <= 0) continue;
        float3 d = glow[j].xyz - i.mp;
        float dd = dot(d, d);
        float3 dn = d * rsqrt(dd + 1e-6);
        float before = saturate(dot(-dn, normalize(eye.xyz - glow[j].xyz)) + 0.2);
        gl += glow[j].w * saturate(dot(n, dn)) * before / (1 + dd * 60); // (half at 13 cm)
    }
    float3 em = te.Sample(sm, i.uv).rgb * par.x;
    // (a lamp's light on the picture about it: the lit picture's small copy, where the texture has one)
    em += te.SampleLevel(sm, i.uv, 5).rgb * (par.x * misc.z);
    float3 c = (a * (l + gl * float3(0.45, 1.0, 0.6)) + gloss + sky) * ao + em;
    if (par.z > 0) c = pow(saturate(c), 2.2);
    return float4(c, 1);
}
)HLSL";

// Without a cockpit of our own ([vr] hud_parts=1): the same parts of the HUD as panes before the pilot, in a row
// below the view ahead ([vr] hud_part_<name> = degrees right, up, width, metres away), moved with the same keys.
// The top strip (the compass) not: it is above the view, in the picture's upper quarter, as the game has it.
static bool g_m5PlainOn = true;
// (heat, speed: never parts of their own in the row - the radar's strip is one thing there)
static const float g_m5PlainDef[M5_PARTS][4] = {{0, -24, 11, 1.2f},  {-15, -24, 8, 1.2f}, {15, -24, 8, 1.2f},
                                                {-27, -24, 9, 1.2f}, {28, -24, 11, 1.2f}, {0, 28, 15, 1.2f},
                                                {-8, -24, 4, 1.2f},  {8, -24, 4, 1.2f}};
static float g_m5Plain[M5_PARTS][4];
// Seen from outside (the third-person view, a mission's intro) the row has places of its own, the same for every
// mech ([vr] hud_out_<name>): what was set for a cockpit - its console, its windows - means nothing out there, and
// what is set out there leaves the cockpits alone.
static float g_m5Out[M5_PARTS][4];
static inline bool mw5Plain() { return !mw5Active() && g_m5PlainOn && g_m5GlassOn; }
static inline bool mw5Outside() { return !mw5Active() && mw5Waiting(); }
// a part's place in use: the cockpit's glass, or the row without a cockpit (the outside view's, the mech's)
static inline float *mw5G(int p) { return mw5Active() ? g_m5Glass[p] : mw5Outside() ? g_m5Out[p] : g_m5Plain[p]; }
static inline float mw5DefW(int p) { return mw5Active() ? g_m5GlassDef[p][2] : g_m5PlainDef[p][2]; }
static inline const wchar_t *mw5Who() { return mw5Active() ? g_mw5Name : mw5Outside() ? L"Outside view" : L"HUD"; }
// Where the row's places are kept: for each mech in its section of mw4vr_mechs.ini (true), or in [vr] of mw4vr.ini
// while no mech is known - those are also the places of a mech that has none of its own.
static bool mw5PlainWhere(std::wstring *file, wchar_t *sec) {
    if (g_mechOn && g_mechCur >= 0 && g_mechCur < g_mechN) {
        *file = mechIni();
        swprintf(sec, 32, L"mech_%d", g_mechCur + 1);
        return true;
    }
    *file = g_dir + L"mw4vr.ini";
    wcscpy_s(sec, 32, L"vr");
    return false;
}

// a cockpit's value: from its own file ([cockpit] <key>) or, without one, from mw4vr.ini ([vr] mw5_<key>)
static void mw5CockpitStr(const wchar_t *key, wchar_t *b, DWORD n) {
    if (g_mw5Own) {
        GetPrivateProfileStringW(L"cockpit", key, L"", b, n, mw5OwnIni().c_str());
    } else {
        wchar_t k[48];
        swprintf(k, 48, L"mw5_%ls", key);
        GetPrivateProfileStringW(L"vr", k, L"", b, n, (g_dir + L"mw4vr.ini").c_str());
    }
}
static float mw5CockpitF(const wchar_t *key, float def) {
    wchar_t b[64];
    mw5CockpitStr(key, b, 64);
    return b[0] ? (float)_wtof(b) : def;
}
static void mw5CockpitPutF(const wchar_t *key, float v) {
    wchar_t b[32], k[48];
    swprintf(b, 32, L"%.3f", v);
    swprintf(k, 48, L"mw5_%ls", key);
    if (g_mw5Own)
        WritePrivateProfileStringW(L"cockpit", key, b, mw5OwnIni().c_str());
    else
        WritePrivateProfileStringW(L"vr", k, b, (g_dir + L"mw4vr.ini").c_str());
}

static float mw5GetF(const wchar_t *key, float def) {
    wchar_t b[64], d[32];
    swprintf(d, 32, L"%g", def);
    GetPrivateProfileStringW(L"vr", key, d, b, 64, (g_dir + L"mw4vr.ini").c_str());
    return (float)_wtof(b);
}
static void mw5ReadIni() {
    std::wstring ini = g_dir + L"mw4vr.ini";
    if (!g_mw5IniRead) {
        GetPrivateProfileStringW(L"vr", L"mw5_cockpit", L"", g_mw5Name, 64, ini.c_str());
        if (g_mw5Name[0] && !mcNameOk(g_mw5Name)) { // (it goes into paths)
            logf("mw5: [vr] mw5_cockpit '%ls' is not a cockpit's name (a file's name alone, no path) - no cockpit",
                 g_mw5Name);
            g_mw5Name[0] = 0;
        }
    }
    g_mw5Own = g_mw5Name[0] && GetFileAttributesW(mw5OwnIni().c_str()) != INVALID_FILE_ATTRIBUTES;
    g_mw5Scale = mw5CockpitF(L"scale", 1);
    if (!(g_mw5Scale > 0.05f)) g_mw5Scale = 1;
    g_mw5Eye[0] = mw5CockpitF(L"eye_right_m", 0);
    g_mw5Eye[1] = mw5CockpitF(L"eye_up_m", 0);
    g_mw5Eye[2] = mw5CockpitF(L"eye_forward_m", 0);
    g_mw5Ems = mw5GetF(L"mw5_emissive", 1.5f);
    g_mw5Amb = mw5GetF(L"mw5_ambient", 0.45f);
    g_m5LightOn = mw5GetF(L"mw5_light", 1);
    if (!(g_m5LightOn >= 0 && g_m5LightOn <= 1)) g_m5LightOn = 1;
    g_m5LightFloor = mw5GetF(L"mw5_light_floor", 0.3f);
    if (!(g_m5LightFloor >= 0 && g_m5LightFloor <= 1)) g_m5LightFloor = 0.3f;
    struct {
        const wchar_t *key;
        float *v, def, most;
    } more[] = {{L"mw5_shade", &g_m5Shade, 1, 1},
                {L"mw5_sun", &g_m5Sun, 1, 1},
                {L"mw5_glow", &g_m5Glow, 0.5f, 4},
                {L"mw5_gloss", &g_m5Gloss, 0.1f, 1},
                {L"mw5_reflect", &g_m5Reflect, 0.5f, 2}};
    for (auto &m : more) {
        *m.v = mw5GetF(m.key, m.def);
        if (!(*m.v >= 0 && *m.v <= m.most)) *m.v = m.def;
    }
    g_m5LightIn = mw5GetF(L"mw5_light_inside", 0.55f);
    if (!(g_m5LightIn >= 0 && g_m5LightIn <= 1)) g_m5LightIn = 0.55f;
    g_m5Paint = mw5GetF(L"mw5_paint", 1);
    if (!(g_m5Paint >= 0 && g_m5Paint <= 1)) g_m5Paint = 1;
    g_m5PaintWear = mw5GetF(L"mw5_paint_wear", 0.5f);
    if (!(g_m5PaintWear >= 0 && g_m5PaintWear <= 1)) g_m5PaintWear = 0.5f;
    // What of the world is nearer than the game's near plane / this share still shows in front of the mesh: at 0.5
    // the mech's own hull beside a narrow cockpit did (the Archer's launchers, within 2 m). At least 0.9.
    g_mw5DepthFront = mw5GetF(L"mw5_depth_front", 0.92f);
    if (!(g_mw5DepthFront >= 0.9f && g_mw5DepthFront <= 0.98f)) g_mw5DepthFront = 0.92f;
    g_mw5LinearOut = GetPrivateProfileIntW(L"vr", L"mw5_linear_output", 1, ini.c_str());
    g_mw5Reversed = GetPrivateProfileIntW(L"vr", L"mw5_reversed_depth", 1, ini.c_str());
    g_mw5ScreensWanted =
        GetPrivateProfileIntW(L"vr", L"mw5_screens", 1, ini.c_str()) && mw5CockpitF(L"screens", 1) != 0;
    g_m5ScreenGain = mw5GetF(L"mw5_screen_gain", 1);
    g_m5RedBoost = mw5GetF(L"mw5_screen_red_boost", 6);
    for (int i = 0; i < MW5_SCREENS; ++i) { // mw5_screen_<n> = u0 v0 u1 v1 (of the HUD image, 0..1)
        wchar_t k[32], b[96];
        swprintf(k, 32, L"screen_%d", i);
        mw5CockpitStr(k, b, 96);
        float *r = g_m5Rect[i];
        if (swscanf_s(b, L"%f %f %f %f", r, r + 1, r + 2, r + 3) != 4) r[0] = r[1] = r[2] = r[3] = 0;
        // mw5_screen_<n>_alt = u0 v0 u1 v1 pu pv: this part instead, while something is drawn at pu pv (an open menu)
        swprintf(k, 32, L"screen_%d_alt", i);
        mw5CockpitStr(k, b, 96);
        float *a = g_m5Alt[i];
        if (swscanf_s(b, L"%f %f %f %f %f %f", a, a + 1, a + 2, a + 3, a + 4, a + 5) != 6)
            a[0] = a[1] = a[2] = a[3] = a[4] = a[5] = 0;
        // screen_<n>_turn = degrees: the picture turned clockwise within the monitor (a monitor that hangs askew)
        swprintf(k, 32, L"screen_%d_turn", i);
        mw5CockpitStr(k, b, 96);
        g_m5Turn[i] = mcTurnNorm((float)_wtof(b));
    }
    g_m5GlassOn = GetPrivateProfileIntW(L"vr", L"mw5_glass", 1, ini.c_str()) != 0;
    g_m5HostOn = GetPrivateProfileIntW(L"vr", L"hud_parts", 1, ini.c_str()) != 0;
    g_m5GlassDistDef = mw5CockpitF(L"glass_distance_m", 1.2f);
    if (!(g_m5GlassDistDef >= 0.3f && g_m5GlassDistDef <= 20)) g_m5GlassDistDef = 1.2f;
    for (int i = 0; i < M5_PARTS;
         ++i) { // glass_<part> = degrees right, up, width [metres away]; none: placed automatically
        wchar_t k[32], b[96];
        swprintf(k, 32, L"glass_%ls", g_m5PartKey[i]);
        mw5CockpitStr(k, b, 96);
        float *g = g_m5Glass[i];
        g[3] = g_m5GlassDistDef;
        g_m5GlassSaved[i] = swscanf_s(b, L"%f %f %f %f", g, g + 1, g + 2, g + 3) >= 3;
        if (!g_m5GlassSaved[i]) memcpy(g, g_m5GlassDef[i], sizeof g_m5GlassDef[i]), g[3] = g_m5GlassDistDef;
        if (!(g[2] <= 120)) g[2] = g_m5GlassDef[i][2];
        if (!(g[3] >= 0.3f && g[3] <= 20)) g[3] = g_m5GlassDistDef;
    }
    g_m5PlainOn = GetPrivateProfileIntW(L"vr", L"hud_parts", 1, ini.c_str()) != 0;
    for (int i = 0; i < M5_PARTS; ++i) {
        wchar_t k[32], b[96];
        swprintf(k, 32, L"hud_part_%ls", g_m5PartKey[i]);
        std::wstring file;
        wchar_t sec[32];
        b[0] = 0;
        if (mw5PlainWhere(&file, sec))
            GetPrivateProfileStringW(sec, k, L"", b, 96, file.c_str());         // this mech's own place
        if (!b[0]) GetPrivateProfileStringW(L"vr", k, L"", b, 96, ini.c_str()); // else the one for all
        float *g = g_m5Plain[i];
        memcpy(g, g_m5PlainDef[i], sizeof g_m5PlainDef[i]);
        float v[4];
        int n = swscanf_s(b, L"%f %f %f %f", v, v + 1, v + 2, v + 3);
        if (n >= 3) g[0] = v[0], g[1] = v[1], g[2] = v[2];
        if (n >= 4) g[3] = v[3];
        if (!(g[2] <= 120)) g[2] = g_m5PlainDef[i][2];
        if (!(g[3] >= 0.3f && g[3] <= 20)) g[3] = g_m5PlainDef[i][3];
        // the outside view's: [vr] hud_out_<name>, else the row as it comes
        swprintf(k, 32, L"hud_out_%ls", g_m5PartKey[i]);
        GetPrivateProfileStringW(L"vr", k, L"", b, 96, ini.c_str());
        float *o = g_m5Out[i];
        memcpy(o, g_m5PlainDef[i], sizeof g_m5PlainDef[i]);
        n = swscanf_s(b, L"%f %f %f %f", v, v + 1, v + 2, v + 3);
        if (n >= 3) o[0] = v[0], o[1] = v[1], o[2] = v[2];
        if (n >= 4) o[3] = v[3];
        if (!(o[2] <= 120)) o[2] = g_m5PlainDef[i][2];
        if (!(o[3] >= 0.3f && o[3] <= 20)) o[3] = g_m5PlainDef[i][3];
    }
    mw5GlassFit();
    if (!g_mw5IniRead) {
        g_mw5IniRead = true;
        // wanted from the start; without a cockpit file it has no effect (the game's cockpit, the HUD's parts in a row)
        g_mw5On = GetPrivateProfileIntW(L"vr", L"mw5_on", 1, ini.c_str()) != 0;
    }
    static wchar_t told[64];
    if (wcscmp(told, g_mw5Name) != 0) {
        wcscpy_s(told, g_mw5Name);
        logf("mw5: cockpit '%ls' (%s), settings from %s, size %.2f, eye %.2f m right %.2f m up %.2f m forward",
             g_mw5Name, g_mw5On ? "on" : "off - Ctrl+F11", g_mw5Own ? "its own file" : "mw4vr.ini", g_mw5Scale,
             g_mw5Eye[0], g_mw5Eye[1], g_mw5Eye[2]);
    }
}

static ID3D11ShaderResourceView *mw5Texture(FILE *f, UINT size) {
    std::vector<uint8_t> px;
    std::vector<D3D11_SUBRESOURCE_DATA> sub;
    size_t total = 0;
    UINT levels = 0;
    for (UINT s = size; s; s >>= 1) total += (size_t)s * s * 4, ++levels;
    px.resize(total);
    if (fread(px.data(), 1, total, f) != total) return nullptr;
    size_t off = 0;
    for (UINT s = size; s; s >>= 1) {
        sub.push_back({px.data() + off, s * 4, 0});
        off += (size_t)s * s * 4;
    }
    D3D11_TEXTURE2D_DESC td = {
        size, size, levels, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE,
        0,    0};
    ID3D11Texture2D *t = nullptr;
    if (FAILED(g_dev->CreateTexture2D(&td, sub.data(), &t)) || !t) return nullptr;
    ID3D11ShaderResourceView *v = nullptr;
    g_dev->CreateShaderResourceView(t, nullptr, &v);
    t->Release();
    return v;
}

// the picture painted metal is drawn with (once; without it such parts stay plainly coloured)
static void mw5LoadDetail() {
    if (g_m5DetailTried) return;
    g_m5DetailTried = true;
    std::wstring path = g_dir + L"mw4vr_cockpits\\mw4vr_paint.mwd";
    FILE *f = fileOpen(path.c_str(), L"rb");
    char magic[4];
    uint32_t size = 0;
    if (f && fread(magic, 1, 4, f) == 4 && !memcmp(magic, "MWD1", 4) && fread(&size, 4, 1, f) == 1 && size >= 4 &&
        size <= 4096 && !(size & (size - 1)))
        g_m5Detail = mw5Texture(f, size);
    if (f) fclose(f);
    logf(g_m5Detail ? "mw5: painted metal from mw4vr_paint.mwd (%u)"
                    : "mw5: no mw4vr_paint.mwd - painted metal stays plainly coloured",
         size);
}

// what is loaded goes
static void mw5Free() {
    for (int i = 0; i < MW5_GROUPS; ++i) {
        IUnknown *rel[] = {g_m5[i].vb, g_m5[i].ib, g_m5[i].clr, g_m5[i].ems};
        for (IUnknown *u : rel)
            if (u) u->Release();
        g_m5[i] = {};
    }
    g_m5N = g_m5Screens = 0;
    g_m5Pos.clear(), g_m5Tri.clear();
}

// The shade in corners and gaps. A face deep in a corner - the foot well, the gap between two consoles, the
// underside of a ledge - gets less light than one that lies open, whatever the light: without that the cockpit is a
// drawing. For every vertex some rays go out into the half of space before it; each that meets the mesh within reach
// shades it, the nearer the more. Reckoned once at loading (on several threads), written into the normal's length -
// the shader takes it from there, and a file without it (length 1) is lit as before.
#define M5S_RAYS 16
static const float M5S_REACH = 0.35f; // metres of the mesh
struct M5Grid {
    float lo[3], cell;
    int n[3];
    std::vector<uint32_t> start, list; // a cell's triangles: list[start[c] .. start[c + 1])
};
static inline int m5Cell(const M5Grid &g, const float *p, int *c) {
    for (int a = 0; a < 3; ++a) {
        const float f = (p[a] - g.lo[a]) / g.cell;
        if (!(f >= 0) || f >= (float)g.n[a]) return -1;
        c[a] = (int)f;
    }
    return (c[2] * g.n[1] + c[1]) * g.n[0] + c[0];
}
static bool m5GridBuild(M5Grid &g) {
    const size_t nv = g_m5Pos.size() / 3, nt = g_m5Tri.size() / 3;
    if (!nv || !nt) return false;
    float hi[3];
    for (int a = 0; a < 3; ++a) g.lo[a] = hi[a] = g_m5Pos[a];
    for (size_t i = 0; i < nv; ++i)
        for (int a = 0; a < 3; ++a) {
            const float v = g_m5Pos[i * 3 + a];
            if (!(v > -1e4f && v < 1e4f)) return false; // (no number, or no cockpit's size)
            if (v < g.lo[a]) g.lo[a] = v;
            if (v > hi[a]) hi[a] = v;
        }
    g.cell = 0.06f;
    for (int a = 0; a < 3; ++a) {
        g.lo[a] -= 0.01f;
        const float ext = hi[a] - g.lo[a] + 0.01f;
        if (ext / 64 > g.cell) g.cell = ext / 64;
    }
    for (int a = 0; a < 3; ++a) g.n[a] = (int)((hi[a] - g.lo[a] + 0.01f) / g.cell) + 1;
    const size_t cells = (size_t)g.n[0] * g.n[1] * g.n[2];
    g.start.assign(cells + 1, 0);
    // twice over the triangles: counted, then filed
    for (int pass = 0; pass < 2; ++pass) {
        size_t all = 0;
        for (size_t t = 0; t < nt; ++t) {
            int c0[3], c1[3];
            float lo[3], up[3];
            bool ok = true;
            for (int k = 0; k < 3 && ok; ++k) {
                const size_t i = g_m5Tri[t * 3 + k];
                if (i >= nv) {
                    ok = false;
                    break;
                }
                for (int a = 0; a < 3; ++a) {
                    const float v = g_m5Pos[i * 3 + a];
                    if (!k || v < lo[a]) lo[a] = v;
                    if (!k || v > up[a]) up[a] = v;
                }
            }
            if (!ok || m5Cell(g, lo, c0) < 0 || m5Cell(g, up, c1) < 0) continue;
            for (int z = c0[2]; z <= c1[2]; ++z)
                for (int y = c0[1]; y <= c1[1]; ++y)
                    for (int x = c0[0]; x <= c1[0]; ++x) {
                        const size_t c = ((size_t)z * g.n[1] + y) * g.n[0] + x;
                        if (pass == 0)
                            ++g.start[c + 1];
                        else
                            g.list[g.start[c]++] = (uint32_t)t;
                        ++all;
                    }
        }
        if (pass == 0) {
            if (all > 24u << 20) return false; // (96 MB of list: not in this process)
            for (size_t c = 0; c < cells; ++c) g.start[c + 1] += g.start[c];
            g.list.resize(all);
        } else { // (filing moved every cell's start to its end: back)
            for (size_t c = cells; c > 0; --c) g.start[c] = g.start[c - 1];
            g.start[0] = 0;
        }
    }
    return true;
}
// how far along the ray (o + t d, d of length 1) the mesh is met, at most reach; reach: not met
static float m5Ray(const M5Grid &g, const float *o, const float *d, float reach) {
    float best = reach;
    int last = -1;
    const float step = g.cell * 0.5f;
    const int steps = (int)(reach / step) + 2;
    for (int st = 0; st < steps; ++st) {
        const float s = step * ((float)st + 0.5f);
        if (best < s - step) break; // (met before this place)
        const float p[3] = {o[0] + d[0] * s, o[1] + d[1] * s, o[2] + d[2] * s};
        int ci[3];
        const int c = m5Cell(g, p, ci);
        if (c < 0 || c == last) continue;
        last = c;
        for (uint32_t k = g.start[c]; k < g.start[c + 1]; ++k) {
            const uint32_t *tr = &g_m5Tri[(size_t)g.list[k] * 3];
            const float *A = &g_m5Pos[(size_t)tr[0] * 3], *B = &g_m5Pos[(size_t)tr[1] * 3],
                        *C = &g_m5Pos[(size_t)tr[2] * 3];
            const float e1[3] = {B[0] - A[0], B[1] - A[1], B[2] - A[2]},
                        e2[3] = {C[0] - A[0], C[1] - A[1], C[2] - A[2]};
            const float h[3] = {d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]};
            const float det = e1[0] * h[0] + e1[1] * h[1] + e1[2] * h[2];
            if (det > -1e-12f && det < 1e-12f) continue;
            const float inv = 1 / det, sv[3] = {o[0] - A[0], o[1] - A[1], o[2] - A[2]};
            const float u = inv * (sv[0] * h[0] + sv[1] * h[1] + sv[2] * h[2]);
            if (u < 0 || u > 1) continue;
            const float q[3] = {sv[1] * e1[2] - sv[2] * e1[1], sv[2] * e1[0] - sv[0] * e1[2],
                                sv[0] * e1[1] - sv[1] * e1[0]};
            const float w = inv * (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]);
            if (w < 0 || u + w > 1) continue;
            const float tt = inv * (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]);
            if (tt > 1e-4f && tt < best) best = tt;
        }
    }
    return best;
}
// The shade reckoned is kept ([vr] cache, fast.h): ten seconds for a large cockpit on a headset's own processor, black
// ones, as a mission begins.
static const float M5S_NONE = -1; // a vertex without a usable normal: left as it is
static uint64_t m5ShadeSum(const std::vector<float *> &at) {
    CacheSum sum;
    sum.word((uint32_t)M5S_RAYS), sum.word((uint32_t)(M5S_REACH * 10000)), sum.word((uint32_t)at.size());
    for (const float *v : at) sum.add(v, 24);
    sum.add(g_m5Tri.data(), g_m5Tri.size() * sizeof g_m5Tri[0]);
    return sum.h;
}
static bool m5ShadeRead(uint64_t sum, std::vector<float> &open) {
    std::vector<uint8_t> kept;
    if (!cacheRead(sum, L"shade", kept) || kept.size() != open.size() * 4) return false;
    memcpy(open.data(), kept.data(), kept.size());
    for (const float v : open)
        if (v != M5S_NONE && !(v >= 0.2f && v <= 1.0f)) return false;
    return true;
}
static void m5ShadeOn(float *n, float open) { // the normal's length tells the shader how open its place is
    if (open == M5S_NONE) return;
    const float nl = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    for (int a = 0; a < 3; ++a) n[a] = n[a] / nl * open;
}
// verts: every part's vertices as read (32 bytes each: place, normal, uv), in g_m5Pos's order
static void mw5Shade(std::vector<std::vector<uint8_t>> &verts) {
    if (!(g_m5Shade > 0)) return;
    const DWORD t0 = GetTickCount();
    std::vector<float *> at; // every vertex's place in its part
    for (auto &v : verts)
        for (size_t k = 0; k + 32 <= v.size(); k += 32) at.push_back((float *)(v.data() + k));
    if (at.size() != g_m5Pos.size() / 3) return;
    std::vector<float> opens(at.size(), M5S_NONE);
    const uint64_t sum = cacheOn() ? m5ShadeSum(at) : 0;
    if (cacheOn() && m5ShadeRead(sum, opens)) {
        for (size_t i = 0; i < at.size(); ++i) m5ShadeOn(at[i] + 3, opens[i]);
        logf("mw5: the corners' shade read from mw4vr_cache - %u vertices, %lu ms", (unsigned)at.size(),
             GetTickCount() - t0);
        return;
    }
    opens.assign(at.size(), M5S_NONE); // (a file that is not whole left its beginning)
    M5Grid g;
    bool built = false;
    try {
        built = m5GridBuild(g);
    } catch (const std::bad_alloc &) {
        built = false; // (no memory for the grid: told below)
    }
    if (!built) {
        logf("mw5: the corners' shade is not reckoned for this cockpit (its shape is too large for it)");
        return;
    }
    // the rays about the normal: more of them near it (as the light falls)
    float ray[M5S_RAYS][3];
    for (int i = 0; i < M5S_RAYS; ++i) {
        unsigned b = (unsigned)i, r = 0;
        for (int k = 0; k < 8; ++k) r = (r << 1) | (b & 1), b >>= 1;
        const float u = (i + 0.5f) / M5S_RAYS, phi = 6.2831853f * (float)r / 256.0f, rad = sqrtf(u);
        ray[i][0] = rad * cosf(phi), ray[i][1] = rad * sinf(phi), ray[i][2] = sqrtf(1 - u);
    }
    auto work = [&](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i) {
            float *v = at[i], *n = v + 3;
            const float nl = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (!(nl > 0.5f && nl < 1.5f)) continue;
            const float N[3] = {n[0] / nl, n[1] / nl, n[2] / nl};
            // two directions across the normal
            float T[3] = {0, 0, 0};
            T[fabsf(N[0]) < 0.6f ? 0 : 1] = 1;
            float B[3] = {N[1] * T[2] - N[2] * T[1], N[2] * T[0] - N[0] * T[2], N[0] * T[1] - N[1] * T[0]};
            const float bl = sqrtf(B[0] * B[0] + B[1] * B[1] + B[2] * B[2]);
            for (float &x : B) x /= bl;
            T[0] = B[1] * N[2] - B[2] * N[1], T[1] = B[2] * N[0] - B[0] * N[2], T[2] = B[0] * N[1] - B[1] * N[0];
            const float o[3] = {v[0] + N[0] * 0.004f, v[1] + N[1] * 0.004f, v[2] + N[2] * 0.004f};
            float shade = 0;
            for (const float *r : ray) {
                const float d[3] = {T[0] * r[0] + B[0] * r[1] + N[0] * r[2], T[1] * r[0] + B[1] * r[1] + N[1] * r[2],
                                    T[2] * r[0] + B[2] * r[1] + N[2] * r[2]};
                shade += 1 - m5Ray(g, o, d, M5S_REACH) / M5S_REACH;
            }
            float open = 1 - shade / M5S_RAYS;
            if (open < 0.2f) open = 0.2f;
            opens[i] = open;
            m5ShadeOn(n, open);
        }
    };
    unsigned nt = std::thread::hardware_concurrency();
    nt = nt > 9 ? 8 : nt > 1 ? nt - 1 : 1;
    const size_t all = at.size(), part = (all + nt - 1) / nt;
    std::vector<std::thread> th;
    size_t done = 0;
    try {
        for (unsigned k = 1; k < nt; ++k, done += part) th.emplace_back(work, done, min(done + part, all));
    } catch (const std::system_error &) {
        logf("mw5: no more threads than %u for the corners' shade - the rest is done here", (unsigned)th.size());
    }
    work(min(done, all), all);
    for (auto &x : th) x.join();
    if (cacheOn()) cacheWrite(sum, L"shade", opens.data(), opens.size() * 4);
    logf("mw5: the corners' shade reckoned - %u vertices, %u triangles, %u threads, %lu ms", (unsigned)all,
         (unsigned)(g_m5Tri.size() / 3), (unsigned)th.size() + 1, GetTickCount() - t0);
}

// The file is not trusted (core.h: mcGroupBytes, mcScreen): every part's sizes are checked, and all parts together
// may take MW5_FILE_BYTES at most - a 32-bit process has little room, and a file asking for gigabytes left the
// game short of memory long after the cockpit had failed to load.
static const unsigned MW5_FILE_BYTES = 640u << 20;
static bool mw5ReadFile(FILE *f, const std::wstring &path) {
    bool ok = false;
    char magic[4];
    uint32_t n = 0;
    unsigned total = 0;
    std::vector<std::vector<uint8_t>> verts; // every part's vertices: their buffers are made when all are read
    if (fread(magic, 1, 4, f) == 4 && !memcmp(magic, "MWC1", 4) && fread(&n, 4, 1, f) == 1 && n >= 1 &&
        n <= MW5_GROUPS) {
        ok = true;
        for (uint32_t i = 0; i < n && ok; ++i) {
            struct {
                char name[48];
                uint32_t nv, ni, cs, es;
                float k;
            } h;
            ok = fread(&h, sizeof h, 1, f) == 1;
            unsigned bytes = ok ? mcGroupBytes(h.nv, h.ni, h.cs, h.es) : 0;
            if (ok && (!bytes || bytes > MW5_FILE_BYTES - total)) {
                h.name[47] = 0;
                logf("mw5:   part %u '%s' is refused: %u vertices, %u indices, pictures %u / %u (%u MB so far)", i,
                     h.name, h.nv, h.ni, h.cs, h.es, total >> 20);
                ok = false;
            }
            if (!ok) break;
            total += bytes;
            std::vector<uint8_t> v((size_t)h.nv * 32), ix((size_t)h.ni * 4);
            ok = fread(v.data(), 1, v.size(), f) == v.size() && fread(ix.data(), 1, ix.size(), f) == ix.size();
            if (!ok) break;
            Mw5Group &g = g_m5[g_m5N];
            g = {};
            D3D11_BUFFER_DESC bd = {(UINT)ix.size(), D3D11_USAGE_IMMUTABLE, D3D11_BIND_INDEX_BUFFER, 0, 0, 0};
            D3D11_SUBRESOURCE_DATA sd = {ix.data(), 0, 0};
            HRESULT h2 = ORIG(PFN_CreateBuffer, g_dev, VT_Dev_CreateBuffer)(g_dev, &bd, &sd, &g.ib);
            g.nIdx = h.ni;
            uint32_t base = (uint32_t)(g_m5Pos.size() / 3); // a copy of the shape for mw5GlassFit
            for (uint32_t k = 0; k < h.nv; ++k) {
                const float *vp = (const float *)(v.data() + (size_t)k * 32);
                g_m5Pos.insert(g_m5Pos.end(), vp, vp + 3);
            }
            for (uint32_t k = 0; k < h.ni; ++k)
                g_m5Tri.push_back(base + *(const uint32_t *)(ix.data() + (size_t)k * 4));
            for (uint32_t k = 0; k < h.nv; ++k) {
                const float *vp = (const float *)(v.data() + (size_t)k * 32);
                for (int a = 0; a < 3; ++a) g.centre[a] += vp[a] / (float)h.nv;
            }
            h.name[47] = 0;
            g.paint = !strncmp(h.name, "PAINT:", 6);
            if (!strncmp(h.name, "SCREEN:", 7)) {
                g.screen =
                    mcScreen(h.name + 7, MW5_SCREENS); // (0: none of the cockpit's monitors - a part like any other)
                g.aspect = h.k > 0.05f ? h.k : 1;
                if (g.screen) ++g_m5Screens;
            }
            g.clr = mw5Texture(f, h.cs);
            if (h.es) g.ems = mw5Texture(f, h.es);
            ok = SUCCEEDED(h2) && g.ib && g.clr && (!h.es || g.ems);
            h.name[47] = 0;
            logf("mw5:   %s - %u vertices, %u triangles, textures %u / %u%s", h.name, h.nv, h.ni / 3, h.cs, h.es,
                 ok ? "" : " - FAILED");
            if (ok) ++g_m5N, verts.push_back(std::move(v));
        }
        if (ok) {
            mw5Shade(verts);
            for (int i = 0; i < g_m5N && ok; ++i) {
                D3D11_BUFFER_DESC bd = {
                    (UINT)verts[i].size(), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0};
                D3D11_SUBRESOURCE_DATA sd = {verts[i].data(), 0, 0};
                ok = SUCCEEDED(ORIG(PFN_CreateBuffer, g_dev, VT_Dev_CreateBuffer)(g_dev, &bd, &sd, &g_m5[i].vb)) &&
                     g_m5[i].vb;
            }
            if (!ok) logf("mw5:   the parts' vertex buffers - FAILED");
        }
    } else {
        logf("mw5: %ls is not a cockpit file", path.c_str());
    }
    return ok && g_m5N > 0;
}

static bool mw5LoadFile() {
    mw5LoadDetail();
    if (!mcNameOk(g_mw5Name)) {
        logf("mw5: '%ls' is not a cockpit's name (a file's name alone, no path) - not loaded", g_mw5Name);
        return false;
    }
    std::wstring path = g_dir + L"mw4vr_cockpits\\" + g_mw5Name + L".mwc";
    FILE *f = fileOpen(path.c_str(), L"rb");
    if (!f) {
        logf("mw5: %ls not found", path.c_str());
        return false;
    }
    bool ok = false;
    try {
        ok = mw5ReadFile(f, path);
    } catch (const std::bad_alloc &) { // (not left to mw5Load's __except: the file would stay open, the parts stay)
        logf("mw5: no memory for %ls", path.c_str());
    }
    fclose(f);
    if (!ok) mw5Free(); // nothing of a file that failed half way stays
    return ok;
}

static bool mw5CreateStates() {
    if (!g_compile || !g_dev) return false;
    ID3DBlob *vc = nullptr, *pc = nullptr, *err = nullptr;
    HRESULT hr =
        g_compile(g_m5Hlsl, sizeof(g_m5Hlsl) - 1, "mw5_vs", nullptr, nullptr, "vs", "vs_5_0", 1 << 15, 0, &vc, &err);
    if (SUCCEEDED(hr)) {
        if (err) err->Release(), err = nullptr;
        hr = g_compile(g_m5Hlsl, sizeof(g_m5Hlsl) - 1, "mw5_ps", nullptr, nullptr, "ps", "ps_5_0", 1 << 15, 0, &pc,
                       &err);
    }
    if (FAILED(hr) || !vc || !pc) {
        logf("mw5: shaders failed to compile (0x%08lx): %s", hr, err ? (const char *)err->GetBufferPointer() : "");
        if (err) err->Release();
        if (vc) vc->Release();
        return false;
    }
    if (err) err->Release();
    HRESULT h1 = ORIG(PFN_CreateShader, g_dev, VT_Dev_CreateVertexShader)(
        g_dev, vc->GetBufferPointer(), vc->GetBufferSize(), nullptr, (void **)&g_m5VS);
    HRESULT h2 = ORIG(PFN_CreateShader, g_dev, VT_Dev_CreatePixelShader)(
        g_dev, pc->GetBufferPointer(), pc->GetBufferSize(), nullptr, (void **)&g_m5PS);
    const D3D11_INPUT_ELEMENT_DESC il[3] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    HRESULT h3 = g_dev->CreateInputLayout(il, 3, vc->GetBufferPointer(), vc->GetBufferSize(), &g_m5IL);
    vc->Release();
    pc->Release();
    D3D11_BUFFER_DESC bd = {
        M5_CB_FLOATS * 4, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
    HRESULT h4 = ORIG(PFN_CreateBuffer, g_dev, VT_Dev_CreateBuffer)(g_dev, &bd, nullptr, &g_m5CB);
    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_ANISOTROPIC, sd.MaxAnisotropy = 8;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.ComparisonFunc = D3D11_COMPARISON_NEVER, sd.MaxLOD = D3D11_FLOAT32_MAX;
    HRESULT h5 = g_dev->CreateSamplerState(&sd, &g_m5Samp);
    D3D11_BLEND_DESC bl = {};
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    bl.RenderTarget[0].SrcBlend = bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bl.RenderTarget[0].DestBlend = bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    bl.RenderTarget[0].BlendOp = bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    HRESULT h6 = g_dev->CreateBlendState(&bl, &g_m5Blend);
    D3D11_RASTERIZER_DESC rs = {};
    rs.FillMode = D3D11_FILL_SOLID, rs.CullMode = D3D11_CULL_NONE, rs.DepthClipEnable = TRUE;
    HRESULT h7 = g_dev->CreateRasterizerState(&rs, &g_m5RS);
    HRESULT h8 = S_OK;
    for (int r = 0; r < 2; ++r) {
        D3D11_DEPTH_STENCIL_DESC ds = {};
        ds.DepthEnable = TRUE, ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        ds.DepthFunc = r ? D3D11_COMPARISON_GREATER_EQUAL : D3D11_COMPARISON_LESS_EQUAL;
        HRESULT h = g_dev->CreateDepthStencilState(&ds, &g_m5DS[r]);
        if (FAILED(h)) h8 = h;
    }
    bool ok = SUCCEEDED(h1) && SUCCEEDED(h2) && SUCCEEDED(h3) && SUCCEEDED(h4) && SUCCEEDED(h5) && SUCCEEDED(h6) &&
              SUCCEEDED(h7) && SUCCEEDED(h8);
    if (!ok)
        logf("mw5: states not created (%08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx)", h1, h2, h3, h4, h5, h6, h7,
             h8);
    return ok;
}

// on the game's render thread, at the first use
static void mw5Load() {
    g_mw5State = -1;
    __try {
        if ((g_m5VS || mw5CreateStates()) && mw5LoadFile()) g_mw5State = 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        logf("mw5: exception 0x%08lx while loading", GetExceptionCode());
    }
    logf(g_mw5State == 1 ? "mw5: cockpit '%ls' loaded, %d parts"
                         : "mw5: cockpit '%ls' not usable - the game's own cockpit stays",
         g_mw5Name, g_m5N);
}

// the monitors show the HUD (the near HUD quads are then left out, vr.cpp)
bool mw5ScreensOn() { return mw5Active() && g_mw5ScreensWanted && g_m5Screens > 0 && g_m5HudSrv; }

// the monitor that shows this part of the HUD - its middle (0..MW5_SCREENS-1; -1: none). Heat and speed: by what
// the monitors show now (the radar's, given the strip, shows the radar alone).
static int mw5MonitorOf(int p) {
    float pr[4];
    mw5PartNow(p, pr);
    if (!(pr[2] > pr[0])) return -1;
    for (int i = 0; i < g_m5N && mw5ScreensOn(); ++i) {
        if (!g_m5[i].screen) continue;
        float r[4];
        if (p >= M5_HEAT)
            mw5RectNow(g_m5[i].screen - 1, r);
        else
            memcpy(r, g_m5Rect[g_m5[i].screen - 1], sizeof r);
        if (mcHolds(r, 0.5f * (pr[0] + pr[2]), 0.5f * (pr[1] + pr[3]))) return g_m5[i].screen - 1;
    }
    return -1;
}
static bool mw5PartOnMonitor(int p) { return mw5MonitorOf(p) >= 0; }
// Heat and speed are parts of their own: in a wide picture, while a monitor shows the radar. (On the glass the
// strip stays one thing: fewer parts, and nothing there makes it small.)
static bool mw5BarsOwn() {
    float u0, u1;
    return mcRadarAlone(g_m5Part[0], mw5HudAspect(), &u0, &u1) && mw5MonitorOf(0) >= 0;
}
static bool mw5PartIs(int p) { return p < M5_HEAT || mw5BarsOwn(); }

// a monitor's piece of the HUD image that reaches below the top strip (a list set longer by hand): the far HUD
// does not show that again
void mw5MonitorLists(McHud &hd, float T) {
    for (int i = 0; i < g_m5N && mw5ScreensOn(); ++i) {
        if (!g_m5[i].screen) continue;
        float r[4];
        mw5RectNow(g_m5[i].screen - 1, r);
        if (!(r[2] > r[0] && r[1] < T && r[3] > T + 0.01f)) continue;
        if (r[0] > 0.5f && r[0] < hd.R) hd.R = r[0];
        if (r[2] < 0.5f && r[2] > hd.L) hd.L = r[2];
        hd.leftAlt = mcLeftAlt(r, hd.L, hd.leftAlt);
        hd.rightAlt = mcRightAlt(r, hd.R, hd.rightAlt);
    }
}

// The parts of the HUD shown on the glass: those no monitor shows, with a width. 0: none (no cockpit of our own).
int mw5GlassItems(GlassItem *out) {
    if (!(mw5Active() && g_m5GlassOn) && !mw5Plain()) return 0;
    int n = 0;
    for (int p = 0; p < M5_PARTS; ++p) {
        if (!mw5PartIs(p)) continue;
        float r[4];
        mw5PartNow(p, r);
        const float *g = mw5G(p);
        if (!(g[2] > 0.5f)) continue;
        if (mw5PartOnMonitor(p)) continue;
        GlassItem &it = out[n++];
        memcpy(it.base, r, sizeof r), memcpy(it.rc, r, sizeof r);
        if (p == 3) it.rc[3] = mw5LanceBottom();
        if (p == 4) it.rc[0] = g_m5WeaponsLeft, it.rc[3] = g_m5LanceMenu; // the list is as long as the mech has weapons
        if (p == 5) it.base[3] = it.rc[3] = g_vr.hudTop, it.rc[2] = g_m5WeaponsLeft;
        it.right = g[0], it.up = g[1], it.width = g[2], it.dist = g[3];
        it.fixed = p >= M5_HEAT && g_flat; // (in the headset they are on the glass as the other parts are)
    }
    return n;
}

// the far HUD's left column begins below this row, while the lance list is on the glass or on a monitor that shows
// its menu (0: no such row)
float mw5LanceHold() {
    if (g_m5LanceOther) return 0;
    const int mon = mw5MonitorOf(3);
    if (mon >= 0) {
        float a[6];
        mw5AltNow(mon, a);
        return a[2] > a[0] && a[3] > g_m5Alt[mon][1] ? g_m5LanceHold : 0;
    }
    if (!(mw5Active() && g_m5GlassOn) && !mw5Plain()) return 0;
    return mw5G(3)[2] > 0.5f ? g_m5LanceHold : 0;
}

// the parts of the HUD image's top strip (above v = T) the monitors show, as spans of u in rising order
int mw5TopSpans(float T, float (*iv)[2]) {
    int n = 0;
    for (int i = 0; i < g_m5N; ++i)
        if (g_m5[i].screen) mcTopSpan(iv, n, g_m5Rect[g_m5[i].screen - 1], T);
    return n;
}

// the left side column of the HUD image (u < L): how far down the monitors' second parts reach (0: none)
float mw5LeftAltBottom(float L) {
    float v = 0;
    for (int i = 0; i < g_m5N; ++i)
        if (g_m5[i].screen) {
            float a[6];
            mw5AltNow(g_m5[i].screen - 1, a);
            v = mcLeftAlt(a, L, v);
        }
    return v;
}

// at Present, with the HUD image of this frame complete
// The world's light on the cockpit. A cockpit lit by a fixed lamp alone looks the same at noon and at night, flat
// before a bright sky. What light there is, the eye's picture tells: it is the world as the pilot sees it. Each
// frame a few small patches of the left eye's picture (M5L_COLS x M5L_ROWS of them, M5L_PATCH pixels square) are
// copied to a texture the CPU may read; two frames later - the GPU is not waited for - their colours are read and
// sorted by the side of the cockpit they shine from: right, left, above, below, ahead, behind. Sorted in the mesh's
// own space: turning the head moves the patches, not the light. A side no patch looks to (behind the pilot) drifts
// to the mean of all. The six colours go to the shader (env); it lights each face with those of the sides it faces.
// Light comes quickly (a flash) and goes slowly.
#define M5L_COLS 12
#define M5L_ROWS 9
#define M5L_PATCH 4
struct M5LShot {
    bool used;
    float rot[9];           // mesh -> view (a rotation times the size), as the mesh was drawn
    float p00, p11, ox, oy; // the view: clip x = p00 x + ox z, clip y = p11 y + oy z
};
static ID3D11Texture2D *g_m5LTex[3];
static DXGI_FORMAT g_m5LFmt;
static M5LShot g_m5LShot[3];
static unsigned g_m5LN, g_m5LFrame = ~0u;
static float g_m5Cube[6][3];
static bool g_m5CubeHave;
// The brightest place of the picture, where one stands out from the rest (the sun, a fire, a shot's flash): the side
// it lies on (mesh space, not of length 1), how much it stands out (0..1), its colour. It lights the faces turned to
// it and moves the gloss - with a sun low on the left the left of every knob is lit. Under a grey sky nothing
// stands out, and the cockpit's own lamp stays.
static float g_m5Key[3] = {0.25f, 0.85f, 0.45f}, g_m5KeyOn, g_m5KeyRgb[3] = {1, 1, 1};
static float g_m5Day = 1; // how bright the picture is as a whole (1: a day's)
static DWORD g_m5LTick;

static float m5Half(uint16_t h) {
    const int e = (h >> 10) & 31, m = h & 1023;
    float v = e == 0 ? ldexpf((float)m, -24) : e == 31 ? (m ? 0.0f : 65504.0f) : ldexpf((float)(m + 1024), e - 25);
    return (h & 0x8000) ? -v : v;
}

// a pixel of the read texture -> rgb; false: a format not known here
static bool m5Pixel(DXGI_FORMAT f, const uint8_t *p, float *rgb) {
    switch (f) {
    case DXGI_FORMAT_R16G16B16A16_FLOAT: {
        const uint16_t *h = (const uint16_t *)p;
        rgb[0] = m5Half(h[0]), rgb[1] = m5Half(h[1]), rgb[2] = m5Half(h[2]);
        return true;
    }
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        rgb[0] = p[0] / 255.0f, rgb[1] = p[1] / 255.0f, rgb[2] = p[2] / 255.0f;
        return true;
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8X8_UNORM:
        rgb[0] = p[2] / 255.0f, rgb[1] = p[1] / 255.0f, rgb[2] = p[0] / 255.0f;
        return true;
    default:
        return false;
    }
}

// The sun as the host tells it (mw4hook's own interface, api.cpp): where it stands, in the game camera's space -
// the mesh's but for the sway - and its colour beside the sky's. It takes the place of the picture's brightest
// spot, which is known only while it is in view. on: 0 no sun .. 1.
static unsigned g_m5ToldFrame = ~0u;
// The host tells where the sun stands, not whether the mech stands in a shadow. The picture does: the ground about
// the mech is much darker there than it was in the sun (g_m5Ground: the ground's brightness in the sun, the
// brightest of the last half minute). g_m5Lit: 1 in the sun .. 0 in a shadow; the sun's light on the cockpit goes
// with it, and the world's light a part of the way.
static float g_m5Lit = 1, g_m5Ground, g_m5GroundNow;
void mw5SunTold(const float *dir, const float *rgb, float on) {
    const bool first = g_m5ToldFrame == ~0u;
    g_m5ToldFrame = g_frame;
    const float w = first ? 1 : 0.1f;
    if (on > 0)
        for (int k = 0; k < 3; ++k) {
            const float c = rgb[k] / 0.55f;
            g_m5Key[k] = dir[k], g_m5KeyRgb[k] += ((c < 2.5f ? c : 2.5f) - g_m5KeyRgb[k]) * w;
        }
    g_m5KeyOn += (on - g_m5KeyOn) * w;
}
static bool mw5SunIsTold() { return g_m5ToldFrame != ~0u && g_frame - g_m5ToldFrame < 4; }

// the patches read two frames ago, into the six colours
static void mw5LightRead(ID3D11DeviceContext *c, int slot) {
    const M5LShot &s = g_m5LShot[slot];
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ORIG(PFN_Map, c, VT_Ctx_Map)(c, g_m5LTex[slot], 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m)))
        return; // (not ready: the next frame's are as good)
    const int px = g_m5LFmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4;
    float sum[6][3] = {}, wsum[6] = {}, mean[3] = {};
    static float pd[M5L_COLS * M5L_ROWS][3], pc[M5L_COLS * M5L_ROWS][3]; // each patch: where, its colour
    int np = 0;
    bool ok = true;
    for (int row = 0; row < M5L_ROWS && ok; ++row)
        for (int col = 0; col < M5L_COLS && ok; ++col) {
            float a[3] = {};
            for (int y = 0; y < M5L_PATCH && ok; ++y)
                for (int x = 0; x < M5L_PATCH; ++x) {
                    float q[3];
                    const uint8_t *p = (const uint8_t *)m.pData + (size_t)(row * M5L_PATCH + y) * m.RowPitch +
                                       (size_t)(col * M5L_PATCH + x) * px;
                    if (!m5Pixel(g_m5LFmt, p, q)) {
                        ok = false;
                        break;
                    }
                    for (int k = 0; k < 3; ++k) {
                        float v = q[k] > 0 ? q[k] : 0; // (also for what is no number)
                        if (g_mw5LinearOut) v = powf(v, 1 / 2.2f);
                        a[k] += (v < 4 ? v : 4) / (M5L_PATCH * M5L_PATCH);
                    }
                }
            // where the patch lies, seen from the mesh
            const float nx = (col + 0.5f) / M5L_COLS * 2 - 1, ny = 1 - (row + 0.5f) / M5L_ROWS * 2;
            const float v[3] = {(nx - s.ox) / s.p00, (ny - s.oy) / s.p11, 1};
            float d[3], len = 0;
            for (int j = 0; j < 3; ++j) {
                d[j] = s.rot[j] * v[0] + s.rot[3 + j] * v[1] + s.rot[6 + j] * v[2];
                len += d[j] * d[j];
            }
            len = sqrtf(len);
            if (!(len > 0)) continue;
            for (int j = 0; j < 3; ++j) {
                const float u = d[j] / len, w = u * u;
                const int side = j * 2 + (u > 0 ? 0 : 1);
                wsum[side] += w;
                for (int k = 0; k < 3; ++k) sum[side][k] += w * a[k];
            }
            for (int k = 0; k < 3; ++k) {
                mean[k] += a[k] / (M5L_COLS * M5L_ROWS);
                pd[np][k] = d[k] / len, pc[np][k] = a[k];
            }
            ++np;
        }
    ORIG(PFN_Unmap, c, VT_Ctx_Unmap)(c, g_m5LTex[slot], 0);
    if (!ok) return;
    const DWORD now = GetTickCount();
    float dt = g_m5CubeHave ? (now - g_m5LTick) / 1000.0f : 0;
    if (dt > 0.1f) dt = 0.1f;
    g_m5LTick = now;
    for (int a = 0; a < 6; ++a)
        for (int k = 0; k < 3; ++k) {
            const bool seen = wsum[a] > 0.5f;
            const float to = seen ? sum[a][k] / wsum[a] : mean[k];
            if (!g_m5CubeHave) {
                g_m5Cube[a][k] = to;
                continue;
            }
            // (seconds: light comes in 0.06, goes in 0.5; a side out of sight follows the mean in 2)
            const float tau = !seen ? 2.0f : to > g_m5Cube[a][k] ? 0.06f : 0.5f;
            float w = 1 - expf(-dt / tau);
            if (seen && wsum[a] < 4) w *= wsum[a] / 4; // (a few patches at the picture's edge: less sure)
            g_m5Cube[a][k] += (to - g_m5Cube[a][k]) * w;
        }
    { // the brightest place: the patches well above the mean, each by how far above
        const float m = (mean[0] + mean[1] + mean[2]) / 3;
        float dir[3] = {}, rgb[3] = {}, W = 0, top = 0;
        for (int i = 0; i < np; ++i) {
            const float lum = (pc[i][0] + pc[i][1] + pc[i][2]) / 3;
            if (lum > top) top = lum;
            float w = lum - 1.2f * m;
            if (w <= 0) continue;
            w *= w;
            W += w;
            for (int k = 0; k < 3; ++k) dir[k] += w * pd[i][k], rgb[k] += w * pc[i][k];
        }
        // (stands out: its brightest patch is more than 1.35 times the mean; fully at 2.2 times)
        float on = m > 0.01f && W > 0 ? (top / m - 1.35f) / 0.85f : 0;
        on = on < 0 ? 0 : on > 1 ? 1 : on;
        const float len = sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
        const float up = 1 - expf(-dt / 0.08f), down = 1 - expf(-dt / 1.5f);
        const bool told = mw5SunIsTold(); // (then the key light is the host's, not the picture's)
        if (!told && on > 0 && len > 0) {
            for (int k = 0; k < 3; ++k) {
                g_m5Key[k] += (dir[k] / len - g_m5Key[k]) * up;
                float c = rgb[k] / W / 0.55f;
                g_m5KeyRgb[k] += ((c < 2.5f ? c : 2.5f) - g_m5KeyRgb[k]) * up;
            }
        }
        if (!told) g_m5KeyOn += (on - g_m5KeyOn) * (on > g_m5KeyOn ? up : down);
        const float day = m / 0.55f;
        g_m5Day += ((day < 2 ? day : 2) - g_m5Day) * (g_m5CubeHave ? 1 - expf(-dt / 0.5f) : 1);
    }
    { // the ground: the patches seen below the horizon
        float g = 0;
        int n = 0;
        for (int i = 0; i < np; ++i)
            if (pd[i][1] < -0.15f) g += (pc[i][0] + pc[i][1] + pc[i][2]) / 3, ++n;
        if (n >= 4 && dt > 0) {
            g_m5GroundNow = g /= (float)n;
            g_m5Ground = max(g, g_m5Ground * (1 - dt / 30));
            const float x = g_m5Ground > 0.02f ? g / g_m5Ground : 1; // (0.45 of the sunlit ground: a shadow; 0.8: sun)
            const float lit = min(1.0f, max(0.0f, (x - 0.45f) / 0.35f));
            g_m5Lit += (lit - g_m5Lit) * (1 - expf(-dt / 0.4f));
        }
    }
    g_m5CubeHave = true;
    static unsigned told;
    if (told < 6 ? g_frame % 240 == 0 : g_dbg && g_frame % 1200 == 0) {
        ++told;
        const float(*q)[3] = g_m5Cube;
        logf("mw5: the world's light (frame %u) - mean %.2f %.2f %.2f; right %.2f left %.2f above %.2f below %.2f "
             "ahead %.2f behind %.2f (each rgb's mean; 0.55: a day's picture); the brightest place stands out %.2f, "
             "lies %.2f right %.2f up %.2f ahead; the ground %.2f, in the sun it was %.2f - how much in the sun: %.2f",
             g_frame, mean[0], mean[1], mean[2], (q[0][0] + q[0][1] + q[0][2]) / 3, (q[1][0] + q[1][1] + q[1][2]) / 3,
             (q[2][0] + q[2][1] + q[2][2]) / 3, (q[3][0] + q[3][1] + q[3][2]) / 3, (q[4][0] + q[4][1] + q[4][2]) / 3,
             (q[5][0] + q[5][1] + q[5][2]) / 3, g_m5KeyOn, g_m5Key[0], g_m5Key[1], g_m5Key[2], g_m5GroundNow,
             g_m5Ground, g_m5Lit);
    }
}

// Before the mesh is drawn for an eye: the six colours into the constants (cb: M5_CB_FLOATS, the mesh's matrix
// already in it); for the left eye, once a frame, the patches of the picture bound now are taken.
static void mw5Light(ID3D11DeviceContext *c, int e, float *cb, float p00, float p11, float ox, float oy) {
    if (!(g_m5LightOn > 0)) return;
    if (e == 0 && g_m5LFrame != g_frame && p00 > 0 && p11 > 0) {
        g_m5LFrame = g_frame;
        ID3D11RenderTargetView *rtv = nullptr;
        c->OMGetRenderTargets(1, &rtv, nullptr);
        ID3D11Resource *res = nullptr;
        ID3D11Texture2D *tex = nullptr;
        if (rtv) rtv->GetResource(&res);
        if (res) res->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&tex);
        D3D11_VIEWPORT vp = {};
        UINT nvp = 1;
        c->RSGetViewports(&nvp, &vp);
        if (tex && nvp && vp.Width >= 64 && vp.Height >= 64) {
            D3D11_TEXTURE2D_DESC d;
            D3D11_RENDER_TARGET_VIEW_DESC rd;
            tex->GetDesc(&d);
            rtv->GetDesc(&rd);
            const DXGI_FORMAT fmt = rd.Format != DXGI_FORMAT_UNKNOWN ? rd.Format : d.Format;
            float probe[3];
            const uint8_t zero[8] = {};
            UINT sub = 0;
            bool ok = d.SampleDesc.Count == 1 && m5Pixel(fmt, zero, probe);
            if (rd.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D)
                sub = D3D11CalcSubresource(rd.Texture2D.MipSlice, 0, d.MipLevels);
            else if (rd.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2DARRAY)
                sub = D3D11CalcSubresource(rd.Texture2DArray.MipSlice, rd.Texture2DArray.FirstArraySlice, d.MipLevels);
            else
                ok = false;
            if (ok && g_m5LTex[0] && g_m5LFmt != fmt) {
                for (ID3D11Texture2D *&t : g_m5LTex) {
                    if (t) t->Release();
                    t = nullptr;
                }
                for (M5LShot &s : g_m5LShot) s.used = false;
            }
            if (ok && !g_m5LTex[0]) {
                D3D11_TEXTURE2D_DESC n = {};
                n.Width = M5L_COLS * M5L_PATCH, n.Height = M5L_ROWS * M5L_PATCH, n.MipLevels = n.ArraySize = 1;
                n.Format = fmt, n.SampleDesc.Count = 1, n.Usage = D3D11_USAGE_STAGING;
                n.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                HRESULT hr = S_OK;
                for (int i = 0; i < 3 && SUCCEEDED(hr); ++i) hr = g_dev->CreateTexture2D(&n, nullptr, &g_m5LTex[i]);
                g_m5LFmt = fmt;
                logf("mw5: the world's light is read from the eye's picture (format %d, %.0f x %.0f; %d x %d patches) "
                     "-> 0x%08lx",
                     (int)fmt, vp.Width, vp.Height, M5L_COLS, M5L_ROWS, hr);
                if (FAILED(hr)) {
                    for (ID3D11Texture2D *&t : g_m5LTex) {
                        if (t) t->Release();
                        t = nullptr;
                    }
                    g_m5LightOn = 0; // (not asked again)
                }
            }
            if (ok && g_m5LTex[0]) {
                const int old = (g_m5LN + 1) % 3, cur = g_m5LN % 3;
                if (g_m5LShot[old].used) mw5LightRead(c, old);
                for (int row = 0; row < M5L_ROWS; ++row)
                    for (int col = 0; col < M5L_COLS; ++col) {
                        UINT x = (UINT)(vp.TopLeftX + (col + 0.5f) / M5L_COLS * vp.Width) - M5L_PATCH / 2;
                        UINT y = (UINT)(vp.TopLeftY + (row + 0.5f) / M5L_ROWS * vp.Height) - M5L_PATCH / 2;
                        if (x + M5L_PATCH > d.Width || y + M5L_PATCH > d.Height) continue;
                        const D3D11_BOX b = {x, y, 0, x + M5L_PATCH, y + M5L_PATCH, 1};
                        c->CopySubresourceRegion(g_m5LTex[cur], 0, col * M5L_PATCH, row * M5L_PATCH, 0, tex, sub, &b);
                    }
                M5LShot &s = g_m5LShot[cur];
                s.used = true;
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j) s.rot[i * 3 + j] = cb[i * 4 + j];
                s.p00 = p00, s.p11 = p11, s.ox = ox, s.oy = oy;
                ++g_m5LN;
            }
        }
        IUnknown *rel[] = {tex, res, rtv};
        for (IUnknown *u : rel)
            if (u) u->Release();
    }
    if (!g_m5CubeHave) return;
    // A face looking ahead or up looks out of the windows: the world lights it. One looking back at the pilot or
    // down looks into the cockpit - the panel's front, the undersides: little of the world's light gets there
    // ([vr] mw5_light_inside). The sides lie between.
    const bool told = mw5SunIsTold();
    const float shade =
        told ? 0.55f + 0.45f * g_m5Lit : 1; // (in a shadow the cockpit is darker than its windows' view)
    const float open[6] = {0.5f + 0.5f * g_m5LightIn, 0.5f + 0.5f * g_m5LightIn, 0.9f, g_m5LightIn, 1, g_m5LightIn};
    for (int a = 0; a < 6; ++a)
        for (int k = 0; k < 3; ++k) cb[60 + a * 4 + k] = g_m5Cube[a][k] * open[a] * shade;
    cb[63] = g_m5LightOn, cb[67] = g_m5LightFloor;
    const float kl = sqrtf(g_m5Key[0] * g_m5Key[0] + g_m5Key[1] * g_m5Key[1] + g_m5Key[2] * g_m5Key[2]);
    if (kl > 0.05f && g_m5Sun > 0) {
        for (int k = 0; k < 3; ++k) cb[84 + k] = g_m5Key[k] / kl, cb[88 + k] = g_m5KeyRgb[k];
        cb[87] = g_m5KeyOn * g_m5Sun * (kl < 1 ? kl : 1) * (told ? g_m5Lit : 1);
    }
    cb[125] = g_m5Reflect;
}

// What does not hang on the picture: the corners' shade, the monitors' light, gloss. night: 1 in the dark .. a
// little by day - a monitor lights its surroundings at night, by day one sees nothing of it.
static void mw5LightOwn(float *cb) {
    cb[91] = g_m5Shade;
    const float night = g_m5LightOn > 0 && g_m5CubeHave ? (g_m5Day > 0.95f ? 0.15f : 1.1f - g_m5Day) : 0.4f;
    int n = 0;
    for (int i = 0; i < g_m5N && n < 8; ++i) {
        if (!g_m5[i].screen || !g_mw5ScreensWanted) continue;
        const float *r = g_m5Rect[g_m5[i].screen - 1];
        if (!(r[2] > r[0])) continue; // (a dark monitor)
        for (int k = 0; k < 3; ++k) cb[92 + n * 4 + k] = g_m5[i].centre[k];
        cb[92 + n * 4 + 3] = g_m5Glow * night;
        ++n;
    }
    cb[124] = g_m5Gloss, cb[126] = 0.35f * g_m5Glow * night;
}

void mw5HudCopy(ID3D11DeviceContext *c, ID3D11Texture2D *hud) {
    if (!mw5Active() || !g_mw5ScreensWanted || !g_m5Screens || !hud || !c) return;
    D3D11_TEXTURE2D_DESC d;
    hud->GetDesc(&d);
    if (d.SampleDesc.Count != 1) return;
    if (!g_m5Hud || d.Width != g_m5HudW || d.Height != g_m5HudH) {
        if (g_m5HudSrv) g_m5HudSrv->Release();
        if (g_m5Hud) g_m5Hud->Release();
        g_m5HudSrv = nullptr, g_m5Hud = nullptr;
        D3D11_TEXTURE2D_DESC n = d;
        n.MipLevels = 1, n.ArraySize = 1, n.Usage = D3D11_USAGE_DEFAULT, n.BindFlags = D3D11_BIND_SHADER_RESOURCE,
        n.CPUAccessFlags = 0, n.MiscFlags = 0;
        HRESULT hr = g_dev->CreateTexture2D(&n, nullptr, &g_m5Hud);
        if (SUCCEEDED(hr)) hr = g_dev->CreateShaderResourceView(g_m5Hud, nullptr, &g_m5HudSrv);
        g_m5HudW = d.Width, g_m5HudH = d.Height;
        logf("mw5: HUD image for %d monitors, %ux%u format %d -> 0x%08lx", g_m5Screens, d.Width, d.Height,
             (int)d.Format, hr);
        if (FAILED(hr)) {
            if (g_m5Hud) g_m5Hud->Release();
            g_m5Hud = nullptr, g_m5HudSrv = nullptr;
        }
    }
    if (g_m5Hud) c->CopyResource(g_m5Hud, hud);
    memset(g_m5Hole, 0, sizeof g_m5Hole);
    for (int i = 0; g_m5Hud && g_hudCamFrame == g_frame && g_hudW && g_hudH && i < g_hudCamN; ++i) {
        const HudCamRect &r = g_hudCams[i];
        const float u0 = (float)r.x / g_hudW, u1 = (float)(r.x + r.w) / g_hudW, rim = 0.003f;
        if (!(u0 + u1 > 0.6f && u0 + u1 < 1.4f)) continue; // (core.h, mcZoomWindow: the window about the middle)
        g_m5Hole[0] = u0 - rim, g_m5Hole[1] = (float)r.y / g_hudH - rim, g_m5Hole[2] = u1 + rim,
        g_m5Hole[3] = (float)(r.y + r.h) / g_hudH + rim;
    }
}

// at a CPU-path draw of the main camera's pass for an eye (our replacement shader is bound): once per pass
// gameCockpit: this draw is one of the game's own cockpit
// for a test run's record (e2e.cpp): an eye's pass of this frame - its CPU-path draws so far, at which of them our
// cockpit was drawn (0: not), and how many of the game's cockpit's triangles that draw had
unsigned g_m5PassFrame[2] = {~0u, ~0u};
int g_m5PassDraws[2], g_m5PassOrd[2], g_m5PassCk[2];
unsigned g_m5AllDraws; // every Draw / DrawIndexed of the immediate context, counted on (which draw of the frame
                       // is this one?)
ID3D11RenderTargetView *g_m5LateRt[2][8]; // (each eye's own: the game draws them into different targets)
ID3D11DepthStencilView *g_m5LateDs[2];
D3D11_VIEWPORT g_m5LateVp[2];
Mw5PFN_DrawIdx g_m5LateDraw;
unsigned g_m5DrawnFrame[2] = {~0u, ~0u};
float g_m5ArmM[2][16], g_m5ArmSw[2], g_m5ArmOff[2][2];
unsigned g_m5ArmFrame[2] = {~0u, ~0u};
bool g_m5LateNow;
struct M5Seq {
    unsigned at; // g_m5AllDraws
    int ck;      // the game's cockpit's triangles
    void *rtv;
    int vpW, ours; // ours: 1 - our cockpit was drawn at this draw
};
struct Mw5View {
    float p00, p11, ox, oy; // clip x = p00 x + ox z, clip y = p11 y + oy z (view space: x right, y up, z ahead)
    float nearD;
    int rev; // the depth runs from 1 (near) to 0
};
static void mw5DrawMesh(ID3D11DeviceContext *c, Mw5PFN_DrawIdx draw, int e, const Mw5View *view);
void mw5Draw(ID3D11DeviceContext *c, Mw5PFN_DrawIdx draw, int ckTris) {
    int e = g_camPassEye;
    if (e < 0 || e > 1 || !g_camInMain || !g_kTlOnly || mw5Waiting()) return;
    // Ten triangles of the game's cockpit make a draw one of its cockpit's. While it was seen in the frames before, a
    // few do: a small cockpit (the Marauder II's has some thirty) is cut down to less by the picture's edge as the
    // head moves, and ours went with it.
    static unsigned ckFrame[2] = {~0u, ~0u}; // the frame the game's cockpit was last drawn in for this eye
    const bool expected = ckFrame[e] != ~0u && g_frame - ckFrame[e] <= 2;
    // (or the game handed its cockpit's shape to its renderer in this frame, sway.cpp: then any of it does)
    const bool shapeNow = g_swayShapeWFrame == g_frame;
    const bool gameCockpit = mcCockpitDraw(ckTris, expected, shapeNow);
    if (gameCockpit && e == 0) armsSeatFrame();
    // A pass that went by without our cockpit (one eye bright for a frame): told with what its draws were.
    static unsigned trFrame[2] = {~0u, ~0u};
    static int trDraws[2], trCk[2][8];
    static bool trDrew[2];
    static M5Seq seq[2][32];
    if (trFrame[e] != g_frame) {
        static int toldMiss;
        if (trFrame[e] != ~0u && !trDrew[e] && g_mw5State == 1 && toldMiss < 40) {
            ++toldMiss;
            const int *k = trCk[e];
            logf("mw5: frame %u, eye %d: OUR COCKPIT WAS NOT DRAWN - %d CPU-path draws in the pass, cockpit triangles "
                 "in the first 8: %d %d %d %d %d %d %d %d (next pass seen %u frames later)",
                 trFrame[e], e, trDraws[e], k[0], k[1], k[2], k[3], k[4], k[5], k[6], k[7], g_frame - trFrame[e]);
        }
        if (trFrame[e] != ~0u && g_frame - trFrame[e] > 1 && g_frame - trFrame[e] < 30 && toldMiss < 40) {
            ++toldMiss;
            logf("mw5: eye %d: no CPU-path draw at all in its passes of the %u frames before frame %u - our cockpit "
                 "was not drawn in them",
                 e, g_frame - trFrame[e] - 1, g_frame);
        }
        static int toldSeq;
        if (trFrame[e] != ~0u && trDraws[e] > 12 &&
            toldSeq < 8) { // a pass with many more CPU-path draws than usual: which, where
            ++toldSeq;
            char s[1600] = "";
            for (int i = 0; i < trDraws[e] && i < 32; ++i) {
                const M5Seq &q = seq[e][i];
                snprintf(s + strlen(s), sizeof s - strlen(s), " [%u ck%d rt%04x w%d%s]", q.at - seq[e][0].at, q.ck,
                         (unsigned)((uintptr_t)q.rtv & 0xffff), q.vpW, q.ours ? " OURS" : "");
            }
            logf("mw5: frame %u, eye %d: %d CPU-path draws in the pass (draw of the frame, counted from the first; "
                 "cockpit triangles; target; viewport):%s",
                 trFrame[e], e, trDraws[e], s);
        }
        trFrame[e] = g_frame, trDraws[e] = 0, trDrew[e] = false;
        memset(trCk[e], 0, sizeof trCk[e]);
    }
    if (trDraws[e] < 8) trCk[e][trDraws[e]] = ckTris;
    if (trDraws[e] < 32) {
        M5Seq &q = seq[e][trDraws[e]];
        ID3D11RenderTargetView *rt = nullptr;
        c->OMGetRenderTargets(1, &rt, nullptr);
        D3D11_VIEWPORT vp1 = {};
        UINT n1 = 1;
        c->RSGetViewports(&n1, &vp1);
        q.at = g_m5AllDraws, q.ck = ckTris, q.rtv = rt, q.vpW = (int)vp1.Width, q.ours = 0;
        if (rt) rt->Release();
    }
    ++trDraws[e];
    if (g_m5PassFrame[e] != g_frame) g_m5PassFrame[e] = g_frame, g_m5PassOrd[e] = 0, g_m5PassCk[e] = 0;
    g_m5PassDraws[e] = trDraws[e];
    static unsigned done[2] = {~0u, ~0u}; // the frame ours was drawn in for this eye
    static int others[2], again[2]; // CPU-path draws not of the game's cockpit since then; times ours was drawn again
    if (done[e] == g_frame && !gameCockpit) ++others[e];
    // Where in the pass? Where the game draws its own cockpit: it puts that in the right place among its other
    // draws, and a CPU-path draw that comes earlier in some frames is not taken for it. (It is the pass's first
    // CPU-path draw as a rule - the log of a test.) The first CPU-path draw only while no cockpit of the game's
    // was seen in the frames before.
    {
        static unsigned ordFrame[2] = {~0u, ~0u};
        static int ord[2];
        if (ordFrame[e] != g_frame) ordFrame[e] = g_frame, ord[e] = 0;
        ++ord[e];
        if (gameCockpit) {
            static int told;
            if (ckFrame[e] != g_frame && told < 6) {
                ++told;
                logf("mw5: frame %u, eye %d: the game's cockpit is CPU-path draw %d of the pass - ours is drawn there",
                     g_frame, e, ord[e]);
            }
            ckFrame[e] = g_frame;
        } else if (expected && !shapeNow) {
            // (with the shape handed on and nothing of the cockpit in the picture - a look up out of a low cockpit -
            // there is no draw of the game's to wait for: ours goes to the pass's first CPU-path draw)
            return;
        }
    }
    // Once a pass - or again: in some frames the game draws a first part of its cockpit, then other things on the CPU
    // path (17 draws, measured in a test run; they cover the whole picture), and only then its cockpit. Ours, drawn
    // at the first of them, was painted over: one eye showed the world without a cockpit for a frame. So when the
    // game's cockpit comes again after other CPU-path draws, ours is drawn again there (same depths: it passes).
    if (done[e] == g_frame) {
        if (!gameCockpit || !others[e] || again[e] >= 2) return;
        ++again[e];
        static int toldAgain;
        if (toldAgain < 6) {
            ++toldAgain;
            logf("mw5: frame %u, eye %d: the game's cockpit comes again after %d other CPU-path draws - ours is drawn "
                 "again",
                 g_frame, e, others[e]);
        }
    } else {
        again[e] = 0;
    }
    others[e] = 0;
    { // a small camera (the target's view) drawn inside the main camera's pass: not there
        D3D11_VIEWPORT vp[1] = {};
        UINT nvp = 1;
        c->RSGetViewports(&nvp, vp);
        if (nvp && g_eyeTexW && vp[0].Width < 0.9f * g_eyeTexW) return;
    }
    done[e] = g_frame;
    if (g_mw5State == 0 && g_mw5Name[0]) mw5Load();
    if (g_mw5State != 1 || !g_vrPoseOk[e] || g_P00 <= 0 || g_P11 <= 0 || g_near <= 0) return;
    trDrew[e] = true;
    g_m5DrawnFrame[e] = g_frame;
    if (!g_m5LateNow) { // where: kept for a pass that has no draw of the game's to put ours at (mw5Late)
        for (auto &x : g_m5LateRt[e])
            if (x) x->Release(), x = nullptr;
        if (g_m5LateDs[e]) g_m5LateDs[e]->Release(), g_m5LateDs[e] = nullptr;
        c->OMGetRenderTargets(8, g_m5LateRt[e], &g_m5LateDs[e]);
        UINT nLate = 1;
        c->RSGetViewports(&nLate, &g_m5LateVp[e]);
        g_m5LateDraw = draw;
    }
    g_m5PassOrd[e] = trDraws[e], g_m5PassCk[e] = ckTris;
    if (trDraws[e] >= 1 && trDraws[e] <= 32) seq[e][trDraws[e] - 1].ours = 1;
    mw5DrawMesh(c, draw, e, nullptr);
}

// Where the cockpit lay in an eye's view in this frame and in the one before (mesh -> view space), for the calm rim
// (aa.cpp, aaSeat): the cockpit's pixels are found again by it.
static float g_m5Seat[2][2][12], g_m5SeatNear[2];
static unsigned g_m5SeatFrame[2][2] = {{~0u, ~0u}, {~0u, ~0u}};
static void mw5SeatKeep(int e, const float *m, float nearD) {
    if (g_m5SeatFrame[e][0] != g_frame) {
        memcpy(g_m5Seat[e][1], g_m5Seat[e][0], sizeof g_m5Seat[e][0]);
        g_m5SeatFrame[e][1] = g_m5SeatFrame[e][0];
    }
    memcpy(g_m5Seat[e][0], m, sizeof g_m5Seat[e][0]);
    g_m5SeatFrame[e][0] = g_frame, g_m5SeatNear[e] = nearD;
}
bool mw5SeatStep(int e, float *step, float *front, float *nearD) {
    if (g_m5SeatFrame[e][0] != g_frame || g_m5SeatFrame[e][1] + 1 != g_frame) return false;
    *front = g_mw5DepthFront, *nearD = g_m5SeatNear[e];
    return mcSeatStep(g_m5Seat[e][1], g_m5Seat[e][0], step);
}

// The mesh drawn for an eye into what is bound. view: the eye's projection as told (mw4hook's own interface,
// mw5DrawApi); null: the game's own, as the mod reads it on its own way - and the depth's direction from the
// game's state.
static void mw5DrawMesh(ID3D11DeviceContext *c, Mw5PFN_DrawIdx draw, int e, const Mw5View *view) {
    // what is bound now
    ID3D11InputLayout *oIL = nullptr;
    D3D11_PRIMITIVE_TOPOLOGY oTopo;
    ID3D11Buffer *oVB = nullptr, *oIB = nullptr, *oVCB = nullptr, *oPCB = nullptr;
    UINT oStride = 0, oOff = 0, oIOff = 0, oMask = 0, oRef = 0;
    DXGI_FORMAT oIFmt = DXGI_FORMAT_UNKNOWN;
    ID3D11VertexShader *oVS = nullptr;
    ID3D11PixelShader *oPS = nullptr;
    ID3D11ShaderResourceView *oSRV[4] = {};
    ID3D11SamplerState *oSamp = nullptr;
    ID3D11BlendState *oBlend = nullptr;
    ID3D11DepthStencilState *oDS = nullptr;
    ID3D11RasterizerState *oRS = nullptr;
    float oFactor[4];
    c->IAGetInputLayout(&oIL);
    c->IAGetPrimitiveTopology(&oTopo);
    c->IAGetVertexBuffers(0, 1, &oVB, &oStride, &oOff);
    c->IAGetIndexBuffer(&oIB, &oIFmt, &oIOff);
    c->VSGetShader(&oVS, nullptr, nullptr);
    c->PSGetShader(&oPS, nullptr, nullptr);
    c->VSGetConstantBuffers(13, 1, &oVCB);
    c->PSGetConstantBuffers(13, 1, &oPCB);
    c->PSGetShaderResources(0, 4, oSRV);
    c->PSGetSamplers(0, 1, &oSamp);
    c->OMGetBlendState(&oBlend, oFactor, &oMask);
    c->OMGetDepthStencilState(&oDS, &oRef);
    c->RSGetState(&oRS);

    // depth: the way the game's own state compares, when it tells
    int rev = g_mw5Reversed ? 1 : 0;
    D3D11_DEPTH_STENCIL_DESC dd = {};
    if (oDS) {
        oDS->GetDesc(&dd);
        if (dd.DepthEnable &&
            (dd.DepthFunc == D3D11_COMPARISON_GREATER || dd.DepthFunc == D3D11_COMPARISON_GREATER_EQUAL))
            rev = 1;
        if (dd.DepthEnable && (dd.DepthFunc == D3D11_COMPARISON_LESS || dd.DepthFunc == D3D11_COMPARISON_LESS_EQUAL))
            rev = 0;
    }
    if (view) rev = view->rev;
    static bool told;
    if (!told) {
        told = true;
        ID3D11RenderTargetView *rt[8] = {};
        ID3D11DepthStencilView *dsv = nullptr;
        c->OMGetRenderTargets(8, rt, &dsv);
        char s[200] = "";
        for (int i = 0; i < 8; ++i)
            if (rt[i]) {
                D3D11_RENDER_TARGET_VIEW_DESC d;
                rt[i]->GetDesc(&d);
                snprintf(s + strlen(s), sizeof s - strlen(s), " %d:fmt%d", i, (int)d.Format);
                rt[i]->Release();
            }
        D3D11_VIEWPORT vp[1] = {};
        UINT nvp = 1;
        c->RSGetViewports(&nvp, vp);
        logf("mw5: first draw - targets%s, depth view %s, game depth state: enable %d write %d func %d -> %s depth; "
             "viewport %.0f x %.0f",
             s, dsv ? "yes" : "NO", (int)dd.DepthEnable, (int)dd.DepthWriteMask, (int)dd.DepthFunc,
             rev ? "reversed" : "forward", vp[0].Width, vp[0].Height);
        if (dsv) dsv->Release();
    }

    // mesh -> this eye's view: c = S (v - eye); p = R^T (c - t - raw (cockpit scale - world scale))
    const float *R = g_vrR[e], *T = g_vrT[e], *raw = g_vrRaw[e];
    float S = g_vr.cockpitScale * g_mw5Scale;
    float cb[M5_CB_FLOATS] = {};
    // The cockpit sways with the mech's steps, as the game's own does (sway.cpp: the game's cockpit against the
    // camera, in the camera's space): c' = D c + d. Without a sway D is the identity.
    float D[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, d[3] = {0, 0, 0};
    if (g_swayValid && g_swayOn) {
        memcpy(D, g_swayR, sizeof D);
        for (int i = 0; i < 3; ++i) d[i] = g_swayT[i] * g_swayGain;
    }
    float o[3];
    for (int i = 0; i < 3; ++i)
        o[i] = -S * (D[i * 3] * g_mw5Eye[0] + D[i * 3 + 1] * g_mw5Eye[1] + D[i * 3 + 2] * g_mw5Eye[2]) + d[i] - T[i] -
               raw[i] * g_cockpitDelta;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j)
            cb[i * 4 + j] =
                (R[0 * 3 + i] * D[0 * 3 + j] + R[1 * 3 + i] * D[1 * 3 + j] + R[2 * 3 + i] * D[2 * 3 + j]) * S;
        cb[i * 4 + 3] = R[0 * 3 + i] * o[0] + R[1 * 3 + i] * o[1] + R[2 * 3 + i] * o[2];
    }
    cb[15] = 1;
    mcEyeInMesh(cb, S, cb + 52);
    cb[56] = g_m5PaintWear;
    if (e == 0) { // which monitor lies nearest the middle of the view (within 12 degrees)?
        int looked = 0;
        float best = 0.978f;
        for (int i = 0; i < g_m5N; ++i) {
            if (!g_m5[i].screen) continue;
            const float *q = g_m5[i].centre;
            float p[3];
            for (int a = 0; a < 3; ++a)
                p[a] = cb[a * 4] * q[0] + cb[a * 4 + 1] * q[1] + cb[a * 4 + 2] * q[2] + cb[a * 4 + 3];
            float l = sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
            if (p[2] > 0 && l > 0 && p[2] / l > best) best = p[2] / l, looked = g_m5[i].screen;
        }
        g_m5Looked = looked;
    }
    // the mesh has a near plane of its own, 2 cm of the cockpit: the game's (1 m of its world) cuts the ceiling above
    // the head
    cb[16] = view ? view->p00 : g_P00, cb[17] = view ? view->p11 : g_P11;
    cb[18] = min(view ? view->nearD : g_near, 0.02f * S), cb[19] = (float)rev;
    if (view) mw5SeatKeep(e, cb, cb[18]);
    cb[57] = view ? view->ox : 0, cb[58] = view ? view->oy : 0;
    cb[20] = 0.25f, cb[21] = 0.85f, cb[22] = 0.45f; // the lamp: above, a little ahead and to the right
    cb[23] = g_mw5DepthFront;
    cb[24] = g_mw5Ems, cb[25] = g_mw5Amb, cb[26] = (float)g_mw5LinearOut;
    mw5Light(c, e, cb, cb[16], cb[17], cb[57], cb[58]);
    mw5LightOwn(cb);
    auto put = [&]() {
        D3D11_MAPPED_SUBRESOURCE m;
        if (FAILED(ORIG(PFN_Map, c, VT_Ctx_Map)(c, g_m5CB, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
        memcpy(m.pData, cb, sizeof cb);
        ORIG(PFN_Unmap, c, VT_Ctx_Unmap)(c, g_m5CB, 0);
        return true;
    };
    if (put()) {
        c->IASetInputLayout(g_m5IL);
        c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, g_m5VS, nullptr, 0);
        ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, g_m5PS, nullptr, 0);
        ORIG(PFN_SetCB, c, VT_Ctx_VSSetConstantBuffers)(c, 13, 1, &g_m5CB);
        ORIG(PFN_SetCB, c, VT_Ctx_PSSetConstantBuffers)(c, 13, 1, &g_m5CB);
        c->PSSetSamplers(0, 1, &g_m5Samp);
        const float one[4] = {1, 1, 1, 1};
        c->OMSetBlendState(g_m5Blend, one, 0xffffffff);
        c->OMSetDepthStencilState(g_m5DS[rev], 0);
        c->RSSetState(g_m5RS);
        for (int i = 0; i < g_m5N; ++i) {
            const Mw5Group &g = g_m5[i];
            UINT stride = 32, off = 0;
            c->IASetVertexBuffers(0, 1, &g.vb, &stride, &off);
            c->IASetIndexBuffer(g.ib, DXGI_FORMAT_R32_UINT, 0);
            ID3D11ShaderResourceView *sv[4] = {g.clr, g.ems, nullptr, g_m5Detail};
            bool scr = g.screen && g_mw5ScreensWanted;
            float paint = g.paint && g_m5Detail ? g_m5Paint : 0;
            if (cb[55] != paint) {
                cb[55] = paint;
                if (!scr && !put()) continue;
            }
            if (scr) { // the part of the HUD image, whole and undistorted in the monitor
                float r[4];
                mw5RectNow(g.screen - 1, r);
                bool have = g_m5HudSrv && r[2] > r[0] && r[3] > r[1] && g_m5HudH;
                // the rectangles count in pictures (u = 1: the game's right edge); the HUD image may be wider (hud.cpp)
                float pw = g_hudW ? (float)g_hudW : (float)g_m5HudW, ku = g_m5HudW ? pw / g_m5HudW : 1;
                float ar = have ? (r[2] - r[0]) * pw / ((r[3] - r[1]) * g_m5HudH) : 1;
                cb[27] = 1;
                cb[28] = r[0] * ku, cb[29] = r[1], cb[30] = (have ? r[2] : r[0]) * ku, cb[31] = r[3];
                cb[34] = g_m5ScreenGain, cb[35] = g_m5RedBoost;
                mcTurnFit(g.aspect, ar, g_m5Turn[g.screen - 1], cb + 44);
                // the weapon list hangs at the monitor's top: it grows downwards, its head stays where it is
                const float *wp = g_m5Part[4];
                const bool list = have && mcHolds(r, g_m5WeaponsColumn, 0.5f * (wp[1] + wp[3]));
                cb[59] = list ? mcTurnTop(cb + 44) : 0;
                float a[6];
                mw5AltNow(g.screen - 1, a);
                bool haveA = have && a[2] > a[0] && a[3] > a[1];
                float aa = haveA ? (a[2] - a[0]) * pw / ((a[3] - a[1]) * g_m5HudH) : 1;
                cb[36] = a[0] * ku, cb[37] = a[1], cb[38] = (haveA ? a[2] : a[0]) * ku, cb[39] = a[3];
                cb[42] = a[4] * ku, cb[43] = a[5];
                const float *o = g_m5Hole, ou = 0.5f * (o[0] + o[2]), ov = 0.5f * (o[1] + o[3]);
                const bool out = have && o[2] > o[0] && !mcHolds(r, ou, ov) && !(haveA && mcHolds(a, ou, ov));
                cb[32] = out ? o[0] * ku : 0, cb[33] = o[1], cb[40] = out ? o[2] * ku : 0, cb[41] = o[3];
                mcTurnFit(g.aspect, aa, g_m5Turn[g.screen - 1], cb + 48);
                sv[2] = have ? g_m5HudSrv : nullptr;
                if (!put()) continue;
            }
            c->PSSetShaderResources(0, 4, sv);
            draw(c, g.nIdx, 0, 0);
            if (scr) {
                cb[27] = 0, cb[59] = 0;
                put();
            }
        }
        // The mech's own arms and weapon pods (arms.cpp): shapes in the game camera's space, at the world's scale
        // and at the world's depth - what the world draws later (a shot's beam) lies before or behind them rightly.
        // They go with the cockpit's sway; the monitors' glow does not reach them.
        if (g_armsOn && g_armN && !armsGameDraws()) {
            float ob[3];
            for (int i = 0; i < 3; ++i) ob[i] = d[i] - T[i];
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j)
                    cb[i * 4 + j] =
                        R[0 * 3 + i] * D[0 * 3 + j] + R[1 * 3 + i] * D[1 * 3 + j] + R[2 * 3 + i] * D[2 * 3 + j];
                cb[i * 4 + 3] = R[0 * 3 + i] * ob[0] + R[1 * 3 + i] * ob[1] + R[2 * 3 + i] * ob[2];
            }
            mcEyeInMesh(cb, 1, cb + 52);
            cb[18] = view ? view->nearD : g_near, cb[23] = 0, cb[27] = 0, cb[55] = 0;
            for (int i = 0; i < 8; ++i) cb[92 + i * 4 + 3] = 0;
            float base[12];
            memcpy(base, cb, sizeof base);
            const float sw = armsSwing();
            memcpy(g_m5ArmM[e], cb, 12 * sizeof(float)); // (for the cockpit's mask)
            g_m5ArmM[e][12] = view ? view->p00 : g_P00, g_m5ArmM[e][13] = view ? view->p11 : g_P11;
            g_m5ArmM[e][14] = view ? view->nearD : g_near, g_m5ArmM[e][15] = (float)rev;
            g_m5ArmOff[e][0] = view ? view->ox : 0, g_m5ArmOff[e][1] = view ? view->oy : 0;
            g_m5ArmSw[e] = sw, g_m5ArmFrame[e] = g_frame;
            if (put()) {
                int shifted = 0;
                for (int i = 0; i < g_armN; ++i) {
                    const ArmPart &a = g_arm[i];
                    const int how = a.swing * 3 + a.turn;
                    if (how != shifted) { // (an arm ahead of or behind its place, and turned to a glance's side)
                        shifted = how;
                        float place[12];
                        armsPlace(a.swing, a.turn, sw, place);
                        mcMul34(base, place, cb);
                        mcEyeInMesh(cb, 1, cb + 52);
                        if (!put()) continue;
                    }
                    UINT stride = 32, off = 0;
                    c->IASetVertexBuffers(0, 1, &a.vb, &stride, &off);
                    c->IASetIndexBuffer(a.ib, DXGI_FORMAT_R32_UINT, 0);
                    ID3D11ShaderResourceView *sv[4] = {a.clr, nullptr, nullptr, g_m5Detail};
                    c->PSSetShaderResources(0, 4, sv);
                    draw(c, a.nIdx, 0, 0);
                }
            }
        }
    }

    // and back
    c->IASetInputLayout(oIL);
    c->IASetPrimitiveTopology(oTopo);
    c->IASetVertexBuffers(0, 1, &oVB, &oStride, &oOff);
    c->IASetIndexBuffer(oIB, oIFmt, oIOff);
    ORIG(PFN_SetShader, c, VT_Ctx_VSSetShader)(c, oVS, nullptr, 0);
    ORIG(PFN_SetShader, c, VT_Ctx_PSSetShader)(c, oPS, nullptr, 0);
    ORIG(PFN_SetCB, c, VT_Ctx_VSSetConstantBuffers)(c, 13, 1, &oVCB);
    ORIG(PFN_SetCB, c, VT_Ctx_PSSetConstantBuffers)(c, 13, 1, &oPCB);
    c->PSSetShaderResources(0, 4, oSRV);
    c->PSSetSamplers(0, 1, &oSamp);
    c->OMSetBlendState(oBlend, oFactor, oMask);
    c->OMSetDepthStencilState(oDS, oRef);
    c->RSSetState(oRS);
    IUnknown *rel[] = {oIL,     oVB,     oIB,     oVS,   oPS,    oVCB, oPCB, oSRV[0],
                       oSRV[1], oSRV[2], oSRV[3], oSamp, oBlend, oDS,  oRS};
    for (IUnknown *u : rel)
        if (u) u->Release();
}

// mw4hook's own interface (api.cpp), in WORLD_DONE for an eye: the lit picture and its depth are told, nothing is
// bound. The eye's view is the headset's own - not symmetric about its axis.
static void STDMETHODCALLTYPE mw5DrawIdx(ID3D11DeviceContext *c, UINT n, UINT start, INT base) {
    c->DrawIndexed(n, start, base);
}
void mw5DrawApi(ID3D11DeviceContext *c, int e, const MW4FrameInfo *info) {
    if (e < 0 || e > 3 || !c || !g_mw5On || mw5Waiting()) return;
    const float *view = g_apiTan[e];
    e &= 1; // (the third and fourth view are the eyes' middles, inset.cpp: the same eyes, a narrower view)
    if (g_helpOn) return; // (the page of keys is up: nothing of the cockpit before or behind it)
    if (g_mw5State == 0 && g_mw5Name[0]) mw5Load();
    if (g_mw5State != 1 || !g_vrPoseOk[e] || !info->colourRtv || !info->depthDsv || !info->width) return;
    const float tl = view[0], tr = view[1], tu = view[2], td = view[3];
    if (!(tr > tl && tu > td)) return;
    Mw5View v;
    v.p00 = 2 / (tr - tl), v.ox = -(tr + tl) / (tr - tl);
    v.p11 = 2 / (tu - td), v.oy = -(tu + td) / (tu - td);
    v.nearD = info->viewNearDistance > 0 ? info->viewNearDistance : 0.1f;
    v.rev = info->reversedDepth ? 1 : 0;
    c->OMSetRenderTargets(1, &info->colourRtv, info->depthDsv);
    D3D11_VIEWPORT vp = {0, 0, (float)info->width, (float)info->height, 0, 1};
    c->RSSetViewports(1, &vp);
    mw5DrawMesh(c, mw5DrawIdx, e, &v);
}

// On the monitor: where a point of the cockpit's lies in the picture, as mw5DrawFlat drew the cockpit last. m: from
// the seat's place (metres; x right, y up, z ahead) into the camera's view (the same axes), 3 x 4, with the
// cockpit's sway; view: p00, p11, ox, oy (clip x = p00 x + ox z, clip y = p11 y + oy z). false: no cockpit was
// drawn in this frame.
static float g_m5FlatM[12], g_m5FlatP[4];
static unsigned g_m5FlatFrame = ~0u;
bool mw5FlatView(float *m, float *view) {
    if (g_m5FlatFrame != g_frame) return false;
    memcpy(m, g_m5FlatM, sizeof g_m5FlatM), memcpy(view, g_m5FlatP, sizeof g_m5FlatP);
    return true;
}

// On the monitor ([vr] enabled=2): the cockpit in the game's one picture. The head is the game's camera - no turn,
// no way of its own - and the view is the camera's own projection.
void mw5DrawFlat(ID3D11DeviceContext *c, const MW4FrameInfo *info, const float *turn) {
    if (!c || !g_mw5On || mw5Waiting() || g_helpOn) return;
    if (g_mw5State == 0 && g_mw5Name[0]) mw5Load();
    if (g_mw5State != 1 || !info->cameraValid || !info->colourRtv || !info->depthDsv || !info->width) return;
    const float *P = info->mainCamera.projection;
    if (!(P[0] > 0 && P[5] > 0)) return;
    // (the head in the cockpit: the transpose of the cockpit's turn against the camera)
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) g_vrR[0][i * 3 + j] = turn[j * 3 + i];
    // The head against the seat's place as the headset has it: at a screen's field of view the dashboard and its
    // monitors lay below the picture's lower edge (found by trial: at 16:9 none of them seen below 105 degrees). So
    // the head sits farther back and a little lower, as a game for the screen has it - 0.3 m and 0.1 m, tried with
    // the Timber Wolf's cockpit at 16:9: all its monitors are in the picture from 90 degrees on; from 0.45 m back the
    // head is in the wall behind the seat. [vr] flat_seat: metres right, up, back.
    static float seat[3] = {0, -0.10f, 0.30f};
    static bool seatRead;
    if (!seatRead) {
        seatRead = true;
        wchar_t t[64];
        GetPrivateProfileStringW(L"vr", L"flat_seat", L"", t, 64, (g_dir + L"mw4vr.ini").c_str());
        float x, y, z;
        if (swscanf_s(t, L"%f %f %f", &x, &y, &z) == 3 && fabsf(x) <= 2 && fabsf(y) <= 2 && fabsf(z) <= 2)
            seat[0] = x, seat[1] = y, seat[2] = z;
        logf("mw5: on the monitor - the head sits %.2f m right, %.2f m up, %.2f m back of the seat's place", seat[0],
             seat[1], seat[2]);
    }
    // (glancing to the side the head is back at the seat's own place, by as much as it looks away from the nose:
    // 0.3 m back it had the wall behind the seat across a third of the picture)
    // (As in the headset the head's way is told at two scales - the world's, and what the cockpit's is more: the
    // cockpit goes by its own scale, the mech's arms beside it by the world's. With the whole way at the cockpit's
    // scale the arms stood too high and too far ahead of the cockpit, by metres.)
    const float back = g_mw5Scale * (turn[8] > 0 ? turn[8] : 0);
    const float raw[3] = {seat[0] * back, seat[1] * back, -seat[2] * back};
    for (int i = 0; i < 3; ++i) g_vrRaw[0][i] = raw[i], g_vrT[0][i] = raw[i] * g_vr.worldScale;
    Mw5View v;
    // (the camera looks along -z, the mesh's view along +z: a shift of the picture's middle changes its sign)
    v.p00 = P[0], v.ox = -P[2];
    v.p11 = P[5], v.oy = -P[6];
    { // (for what else is fixed to the cockpit - the HUD's parts on its glass: view = turn (sway p - head))
        float D[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, d[3] = {0, 0, 0};
        const float cs = g_vr.cockpitScale > 0.01f ? g_vr.cockpitScale : 1.0f;
        if (g_swayValid && g_swayOn) {
            memcpy(D, g_swayR, sizeof D);
            for (int i = 0; i < 3; ++i) d[i] = g_swayT[i] * g_swayGain / cs;
        }
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j)
                g_m5FlatM[i * 4 + j] = turn[i * 3] * D[j] + turn[i * 3 + 1] * D[3 + j] + turn[i * 3 + 2] * D[6 + j];
            float head[3]; // (the head's way at the cockpit's scale)
            for (int k = 0; k < 3; ++k) head[k] = (g_vrT[0][k] + raw[k] * g_cockpitDelta) / cs;
            g_m5FlatM[i * 4 + 3] = turn[i * 3] * (d[0] - head[0]) + turn[i * 3 + 1] * (d[1] - head[1]) +
                                   turn[i * 3 + 2] * (d[2] - head[2]);
        }
        g_m5FlatP[0] = v.p00, g_m5FlatP[1] = v.p11, g_m5FlatP[2] = v.ox, g_m5FlatP[3] = v.oy;
        g_m5FlatFrame = g_frame;
    }
    v.nearD = info->viewNearDistance > 0 ? info->viewNearDistance : info->nearDistance > 0 ? info->nearDistance : 0.1f;
    v.rev = info->reversedDepth ? 1 : 0;
    c->OMSetRenderTargets(1, &info->colourRtv, info->depthDsv);
    D3D11_VIEWPORT vp = {0, 0, (float)info->width, (float)info->height, 0, 1};
    c->RSSetViewports(1, &vp);
    mw5DrawMesh(c, mw5DrawIdx, 0, &v);
}

// another cockpit file: what is loaded goes, the new one is loaded at its first use
static void mw5Switch(const wchar_t *name) {
    if (!_wcsicmp(name, g_mw5Name) && g_mw5State >= 0) return;
    if (!mcNameOk(name)) { // (it goes into paths: the cockpit's file, its settings)
        static int told;
        if (told++ < 5)
            logf("mw5: '%ls' is not a cockpit's name (a file's name alone, no path) - the cockpit stays as it is",
                 name);
        return;
    }
    mw5Free();
    g_mw5State = 0;
    wcsncpy_s(g_mw5Name, name, _TRUNCATE);
    g_mw5Name[63] = 0;
    mw5ReadIni();
}

// the cockpit files there are, in the order of their names
static std::vector<std::wstring> mw5Files() {
    std::vector<std::wstring> v;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((g_dir + L"mw4vr_cockpits\\*.mwc").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return v;
    do {
        std::wstring n = fd.cFileName;
        v.push_back(n.substr(0, n.size() - 4));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(v.begin(), v.end(),
              // NOLINTNEXTLINE(clang-analyzer-cplusplus.Move): the library's own sort, read wrongly
              [](const std::wstring &a, const std::wstring &b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    return v;
}

// the cockpit of the mech one sits in: what mw4vr_mechs.ini remembers for it, else [vr] mw5_cockpit
static void mw5ForMech() {
    if (g_mechSearching) { // the profile is not known yet, the mech's name is: its cockpit at once
        static unsigned battle = ~0u;
        static wchar_t early[32];
        if (battle != g_mechBattleFrame) battle = g_mechBattleFrame, early[0] = 0;
        char mech[32];
        wchar_t model[32], name[64] = L"", list[256] = L"";
        if (!early[0] && gmPlayerMech(mech, 32)) {
            swprintf(model, 32, L"%hs", mech);
            wcscpy_s(early, model);
            GetPrivateProfileStringW(L"mechs", model, L"", list, 256, (g_dir + L"mw4vr_cockpit_map.ini").c_str());
            for (wchar_t *p = list; *p && !name[0];) {
                wchar_t *e = wcschr(p, L',');
                if (e) *e = 0;
                while (*p == L' ') ++p;
                size_t n = wcslen(p);
                while (n && p[n - 1] == L' ') p[--n] = 0;
                if (n && n < 64 && mcNameOk(p) &&
                    GetFileAttributesW((g_dir + L"mw4vr_cockpits\\" + p + L".mwc").c_str()) != INVALID_FILE_ATTRIBUTES)
                    wcscpy_s(name, 64, p);
                if (!e) break;
                p = e + 1;
            }
            if (!name[0])
                GetPrivateProfileStringW(L"vr", L"mw5_cockpit", L"", name, 64, (g_dir + L"mw4vr.ini").c_str());
            if (name[0] && _wcsicmp(name, g_mw5Name) != 0) {
                logf("mw5: cockpit '%ls' for the mech '%ls' by its name, before its profile is known", name, model);
                mw5Switch(name);
            }
        }
    }
    if (g_mw5State == 0 && g_mw5Name[0] && mw5Waiting()) mw5Load(); // ready when the camera sits down
    if (g_mechCur == g_mw5Mech) return;
    g_mw5Mech = g_mechCur;
    if (g_mechCur < 0) return; // between battles: what is loaded stays
    mw5ReadIni();              // (this mech's own places of the HUD's parts)
    wchar_t name[64] = L"", sec[32];
    swprintf(sec, 32, L"mech_%d", g_mechCur + 1);
    const wchar_t *model = g_mechs[g_mechCur].model;
    const char *from = "chosen for it";
    GetPrivateProfileStringW(sec, L"mw5_cockpit", L"", name, 64, mechIni().c_str());
    if (!name[0] && model[0]) { // the list of mechs and their cockpits
        // several names, the best first (a mod's cockpit, then one of the game's): the first there is a file of
        wchar_t list[256] = L"";
        GetPrivateProfileStringW(L"mechs", model, L"", list, 256, (g_dir + L"mw4vr_cockpit_map.ini").c_str());
        from = "from mw4vr_cockpit_map.ini";
        for (wchar_t *p = list; *p && !name[0];) {
            wchar_t *e = wcschr(p, L',');
            if (e) *e = 0;
            while (*p == L' ') ++p;
            size_t n = wcslen(p);
            while (n && p[n - 1] == L' ') p[--n] = 0;
            if (n && n < 64 && mcNameOk(p) &&
                GetFileAttributesW((g_dir + L"mw4vr_cockpits\\" + p + L".mwc").c_str()) != INVALID_FILE_ATTRIBUTES)
                wcscpy_s(name, 64, p);
            if (!e) break;
            p = e + 1;
        }
        if (list[0] && !name[0]) logf("mw5: mw4vr_cockpit_map.ini has no cockpit file for the mech '%ls'", model);
    }
    if (!name[0]) {
        GetPrivateProfileStringW(L"vr", L"mw5_cockpit", L"", name, 64, (g_dir + L"mw4vr.ini").c_str());
        from = "the one for all ([vr] mw5_cockpit)";
    }
    if (!name[0]) return;
    wchar_t note[160];
    if (model[0])
        swprintf(note, 160, L"Mech: %ls   Cockpit: %ls", model, name);
    else
        swprintf(note, 160, L"Cockpit: %ls  (mech %d)", name, g_mechCur + 1);
    noteShow(note);
    if (!_wcsicmp(name, g_mw5Name)) return;
    logf("mw5: cockpit '%ls' for mech profile %d '%ls' (%s)", name, g_mechCur + 1, model, from);
    mw5Switch(name);
}

// Ctrl+Alt+F11: the next cockpit file (Shift: the one before), remembered for this mech
static void mw5Next(int step) {
    std::vector<std::wstring> v = mw5Files();
    int n = (int)v.size();
    if (n == 0) {
        logf("mw5: no cockpit files in mw4vr_cockpits");
        Beep(300, 200);
        return;
    }
    int at = step > 0 ? -1 : 0;
    for (int i = 0; i < n; ++i)
        if (!_wcsicmp(v[i].c_str(), g_mw5Name)) at = i;
    int pick = ((at + step) % n + n) % n;
    const std::wstring &name = v[pick];
    wchar_t sec[32];
    swprintf(sec, 32, L"mech_%d", g_mechCur + 1);
    if (g_mechCur >= 0)
        WritePrivateProfileStringW(sec, L"mw5_cockpit", name.c_str(), mechIni().c_str());
    else
        WritePrivateProfileStringW(L"vr", L"mw5_cockpit", name.c_str(), (g_dir + L"mw4vr.ini").c_str());
    logf(g_mechCur >= 0 ? "mw5: cockpit '%ls' chosen for mech profile %d"
                        : "mw5: cockpit '%ls' chosen (no mech known: for all)",
         name.c_str(), g_mechCur + 1);
    mw5Switch(name.c_str());
    g_mw5On = true;
    wchar_t note[160];
    if (g_mechCur >= 0)
        swprintf(note, 160, L"Cockpit %d / %d: %ls  (mech %d)", pick + 1, n, name.c_str(), g_mechCur + 1);
    else
        swprintf(note, 160, L"Cockpit %d / %d: %ls  (no mech known)", pick + 1, n, name.c_str());
    noteShow(note);
    Beep(1000, 40);
}

// a cockpit's value written: into its own file or, without one, into mw4vr.ini (nullptr: the key goes)
static void mw5CockpitPutStr(const wchar_t *key, const wchar_t *val) {
    wchar_t k[48];
    swprintf(k, 48, L"mw5_%ls", key);
    if (g_mw5Own)
        WritePrivateProfileStringW(L"cockpit", key, val, mw5OwnIni().c_str());
    else
        WritePrivateProfileStringW(L"vr", k, val, (g_dir + L"mw4vr.ini").c_str());
}

// ---- the parts on the glass: where they go ----

// a part's height / width as shown (its base: the lance list without its menu). The HUD picture's own shape counts:
// on mw4hook's interface it is as wide as a screen, not as an eye's picture. (Taken for as narrow as that, the
// compass's strip was reckoned nearly twice as high as it is: over the cross-hair it did not fit below the roof any
// more and was put 18 degrees to the left - the King Crab's, recording of 2026-12-24.)
static float mw5GlassAspect(int p) {
    float r[4];
    mw5PartNow(p, r);
    if (!(r[2] > r[0])) memcpy(r, g_m5Part[p], sizeof r);
    float v1 = p == 5 ? g_vr.hudTop : r[3];
    const float hud = mw5HudAspect();
    float px = hud > 0 ? 1 / hud : g_vr.w && g_vr.h ? (float)g_vr.h / (float)g_vr.w : 1.0f;
    return (v1 - r[1]) / (r[2] - r[0]) * px;
}

// The cockpit as seen from the seat (the head at the reference pose), in the grid of directions. A vertex v of
// the mesh lies at size (v - eye) - seat / cockpit scale: metres right, up, ahead.
static McGrid g_m5Grid;
static void mw5GlassGrid() {
    memset(&g_m5Grid, 0, sizeof g_m5Grid);
    const float cs = g_vr.cockpitScale > 0.05f ? g_vr.cockpitScale : 1.0f, S = g_mw5Scale;
    const float o[3] = {g_mw5Eye[0] * S, g_mw5Eye[1] * S + g_vr.seatUp / cs, g_mw5Eye[2] * S + g_vr.seatFwd / cs};
    const size_t nv = g_m5Pos.size() / 3;
    for (size_t t = 0; t + 2 < g_m5Tri.size(); t += 3) {
        float p[3][3];
        bool ok = true;
        for (int k = 0; k < 3 && ok; ++k) {
            size_t i = g_m5Tri[t + k];
            ok = i < nv;
            for (int a = 0; a < 3 && ok; ++a) p[k][a] = g_m5Pos[i * 3 + a] * S - o[a];
        }
        if (ok) mcGridTri(g_m5Grid, p[0], p[1], p[2]);
    }
}

// Places for the parts not set by hand: each in the open view (a window of the cockpit) nearest to where it
// usually is, clear of the cross-hair's surroundings and of each other, as far away as the window's frame.
static void mw5GlassFit() {
    if (g_mw5State != 1 || g_m5Tri.empty() || !g_m5GlassOn) return;
    mw5GlassGrid();
    float taken[M5_PARTS + 1][4] = {{-10, -8, 10, 8}};
    int nt = 1, fitted = 0, failed = 0;
    for (int p = 0; p < M5_PARTS; ++p) { // those set by hand keep their places
        const float *g = g_m5Glass[p];
        if (!g_m5GlassSaved[p] || !(g[2] > 0.5f) || !mw5PartIs(p) || mw5PartOnMonitor(p)) continue;
        float w = g[2], h = w * mw5GlassAspect(p);
        float *t = taken[nt++];
        t[0] = g[0] - 0.5f * w, t[1] = g[1] - 0.5f * h, t[2] = g[0] + 0.5f * w, t[3] = g[1] + 0.5f * h;
    }
    static const int order[M5_PARTS] = {0, 5, 1, 2, 3, 4, 6, 7}; // the wide ones first: radar, top strip
    for (int oi = 0; oi < M5_PARTS; ++oi) {
        int p = order[oi];
        if (g_m5GlassSaved[p] || !mw5PartIs(p) || mw5PartOnMonitor(p)) continue;
        const float *def = g_m5GlassDef[p];
        float *g = g_m5Glass[p];
        float a = mw5GlassAspect(p), r = def[0], u = def[1], w = def[2];
        bool ok = false;
        static const float shrink[4] = {1.0f, 0.85f, 0.7f, 0.55f}; // smaller if it does not fit whole
        if (p == M5_TOP) { // the compass: above the cross-hair, a little smaller if need be, rather than whole to a side
            float side[M5_PARTS + 4][4] = {{-180, -90, 0, 90}, {0, -90, 180, 90}, {-180, -90, 180, 8}};
            memcpy(side + 3, taken, sizeof taken);
            for (int s = 0; s < 3 && !ok; ++s) {
                w = def[2] * shrink[s];
                side[0][2] = -0.5f * w - 3, side[1][0] = 0.5f * w + 3;
                ok = mcGridFit(g_m5Grid, w + 1, w * a + 1, def[0], def[1], 13, side, nt + 3, &r, &u);
            }
        }
        for (int s = 0; s < 4 && !ok; ++s) {
            w = def[2] * shrink[s];
            ok = mcGridFit(g_m5Grid, w + 1, w * a + 1, def[0], def[1], 40, taken, nt, &r,
                           &u); // (half a degree of margin; within 40 degrees)
        }
        if (!ok)
            r = def[0], u = def[1], w = def[2], ++failed;
        else
            ++fitted;
        float rim = mcGridRim(g_m5Grid, r, u, w, w * a);
        g[0] = r, g[1] = u, g[2] = w;
        g[3] = rim > 0 ? min(5.0f, max(0.4f, 0.95f * rim)) : g_m5GlassDistDef;
        float *t = taken[nt++];
        t[0] = r - 0.5f * w, t[1] = u - 0.5f * w * a, t[2] = r + 0.5f * w, t[3] = u + 0.5f * w * a;
    }
    static wchar_t told[64];
    static int toldN = -1;
    if (wcscmp(told, g_mw5Name) != 0 || toldN != fitted * 16 + failed) {
        wcscpy_s(told, g_mw5Name);
        toldN = fitted * 16 + failed;
        logf("mw5: cockpit '%ls': %d parts of the HUD placed in its windows, %d found no open place (left where they "
             "usually are)",
             g_mw5Name, fitted, failed);
        for (int p = 0; p < M5_PARTS; ++p)
            if (mw5PartIs(p) && !mw5PartOnMonitor(p))
                logf("mw5:   %ls %s: %.0f right, %.0f up, %.1f wide, %.2f m away", g_m5PartName[p],
                     g_m5GlassSaved[p] ? "(set by hand)" : "(automatic)", g_m5Glass[p][0], g_m5Glass[p][1],
                     g_m5Glass[p][2], g_m5Glass[p][3]);
    }
}

// where the pilot looks at the glass at the distance D (degrees right and up from the seat); false: no head pose
static bool mw5GlassAim(float D, float *right, float *up) {
    if (!(g_vr.haveRef && g_vr.nextOk[0] && g_vr.nextOk[1])) return false;
    XrQuaternionf ri = qconj(g_vr.ref.orientation);
    const XrVector3f &a = g_vr.next[0].position, &b = g_vr.next[1].position, &o = g_vr.ref.position;
    XrVector3f hp = qrot(ri, XrVector3f{0.5f * (a.x + b.x) - o.x, 0.5f * (a.y + b.y) - o.y, 0.5f * (a.z + b.z) - o.z});
    XrVector3f hf = qrot(ri, qrot(g_vr.next[0].orientation, XrVector3f{0, 0, -1}));
    const float p[3] = {hp.x, hp.y, hp.z}, f[3] = {hf.x, hf.y, hf.z};
    mcGlassAim(p, f, D, right, up);
    return true;
}
// a part's place written into the cockpit's file: it is set by hand from now on
static void mw5GlassPut(int p) {
    wchar_t k[32], b[96];
    const float *g = mw5G(p);
    swprintf(b, 96, L"%.1f %.1f %.1f %.2f", g[0], g[1], g[2], g[3]);
    if (mw5Outside()) { // the outside view's places: one set for all mechs
        swprintf(k, 32, L"hud_out_%ls", g_m5PartKey[p]);
        WritePrivateProfileStringW(L"vr", k, b, (g_dir + L"mw4vr.ini").c_str());
        return;
    }
    if (!mw5Active()) {
        swprintf(k, 32, L"hud_part_%ls", g_m5PartKey[p]);
        std::wstring file;
        wchar_t sec[32];
        mw5PlainWhere(&file, sec);
        WritePrivateProfileStringW(sec, k, b, file.c_str());
        return;
    }
    swprintf(k, 32, L"glass_%ls", g_m5PartKey[p]);
    mw5CockpitPutStr(k, b);
    g_m5GlassSaved[p] = true;
}

// The part the keys change, for some seconds after it was chosen, placed or changed: a yellow frame around it in
// the HUD picture of this frame - seen wherever the part is shown, on a monitor, on the glass or in the row.
void mw5HighlightDraw(ID3D11DeviceContext *c, ID3D11RenderTargetView *into) {
    int p = g_m5GlassLast;
    if (p < 0 || p >= M5_PARTS || !g_m5HiUntil || !c || !mw5PartIs(p)) return;
    if (GetTickCount64() > g_m5HiUntil) {
        g_m5HiUntil = 0;
        return;
    }
    ID3D11RenderTargetView *rtv = into ? into : g_hudRtv; // (into: the HUD's picture as mw4hook's interface gave it)
    if (!(mw5Active() || mw5Plain()) || !rtv || !g_hudW || !g_hudH) return;
    float rc[4];
    int mon = p != M5_TOP ? mw5MonitorOf(p) : -1;
    if (mon >= 0) {
        mw5RectNow(mon, rc);
    } else {
        if (!(mw5G(p)[2] > 0.5f)) return; // hidden
        mw5PartNow(p, rc);
        if (p == 3) rc[3] = mw5LanceBottom();
        if (p == 4) rc[0] = g_m5WeaponsLeft, rc[3] = g_m5LanceMenu;
        if (p == 5) rc[3] = g_vr.hudTop, rc[2] = g_m5WeaponsLeft;
    }
    LONG W = (LONG)(into ? g_hudW : g_hudTexW), H = (LONG)g_hudH, t = max(3L, H / 400);
    LONG x0 = (LONG)(rc[0] * g_hudW), y0 = (LONG)(rc[1] * g_hudH), x1 = (LONG)(rc[2] * g_hudW),
         y1 = (LONG)(rc[3] * g_hudH);
    x0 = max(0L, x0), y0 = max(0L, y0), x1 = min(W, x1), y1 = min(H, y1);
    if (x1 - x0 < 4 * t || y1 - y0 < 4 * t) return;
    ID3D11DeviceContext1 *c1 = nullptr;
    if (FAILED(c->QueryInterface(__uuidof(ID3D11DeviceContext1), (void **)&c1)) || !c1) return;
    const D3D11_RECT r[4] = {{x0, y0, x1, y0 + t}, {x0, y1 - t, x1, y1}, {x0, y0, x0 + t, y1}, {x1 - t, y0, x1, y1}};
    const float yellow[4] = {1.0f, 0.8f, 0.0f, 1.0f};
    c1->ClearView(rtv, yellow, r, 4);
    c1->Release();
}

// Ctrl+Alt+1..6 (radar, target, damage, lance list, weapons, top strip): the monitor looked at shows this part of the
// HUD from now on; looking elsewhere, the part goes onto the glass there. Ctrl+Alt+0: the monitor looked at goes dark.
// Ctrl+Alt+7: all parts on the glass are placed automatically again. Ctrl+Alt+9: this cockpit's monitors off / on
// (off: all of the HUD on the glass); Ctrl+Alt+Shift+9: the chosen part leaves its monitor for the glass.
// With Shift: 1..6 chooses the part the Ctrl+Alt+Shift keys change (arrows: its place, PgUp / PgDn: its size,
// Ins / Del: farther / nearer), 0 takes that part off the glass. Remembered for the cockpit.
static void mw5Assign(int part, bool shift) {
    static const wchar_t *lanceAlt =
        L"0.000 0.000 0.243 0.435 0.210 0.125"; // the list with the open orders menu, and where that shows
    const bool plain = !mw5Active(), outside = mw5Outside();
    int n = plain ? -1 : g_m5Looked - 1, p = part - 1;
    wchar_t note[200], k[32];
    // Heat and speed have no key of their own: they belong to the radar's. While one of the three is framed (chosen
    // a moment ago), Ctrl+Alt+Shift+1 chooses the next of them - and Ctrl+Alt+1 places the one framed.
    const bool framed = g_m5HiUntil && GetTickCount64() <= g_m5HiUntil && mw5BarsOwn();
    if (part == 1 && framed && shift && (g_m5GlassLast == 0 || g_m5GlassLast >= M5_HEAT))
        p = g_m5GlassLast == 0 ? M5_HEAT : g_m5GlassLast == M5_HEAT ? M5_SPEED : 0;
    else if (part == 1 && framed && g_m5GlassLast >= M5_HEAT)
        p = g_m5GlassLast;
    if (part == 8) { // with Shift: all parts together - in the row without a cockpit of ours (the game's cockpits, seen
                     // from outside)
        if (!shift) return;
        if (!plain) {
            noteShow(L"All parts together only without a cockpit of ours: there each has its place in a window or on a "
                     L"monitor",
                     5);
            Beep(300, 150);
            return;
        }
        g_m5All = true;
        swprintf(note, 200,
                 L"%ls: all parts chosen - Ctrl+Alt+Shift + arrows move them together, PgUp/PgDn size, Ins/Del depth",
                 mw5Who());
        noteShow(note, 5);
        Beep(900, 40);
        return;
    }
    if (plain && part == 9) return;
    if (part == 7) {
        if (shift) return;
        for (int i = 0; i < M5_PARTS; ++i) {
            swprintf(k, 32, outside ? L"hud_out_%ls" : plain ? L"hud_part_%ls" : L"glass_%ls", g_m5PartKey[i]);
            if (outside) { // the outside view's own places go (the row as it comes is used again)
                WritePrivateProfileStringW(L"vr", k, nullptr, (g_dir + L"mw4vr.ini").c_str());
            } else if (plain) { // this mech's own places go (those for all, or the row, are used again)
                std::wstring file;
                wchar_t sec[32];
                mw5PlainWhere(&file, sec);
                WritePrivateProfileStringW(sec, k, nullptr, file.c_str());
            } else {
                mw5CockpitPutStr(k, nullptr);
            }
        }
        mw5ReadIni();
        swprintf(note, 200,
                 plain ? L"%ls: its parts back in their row"
                       : L"%ls: the HUD's parts placed in the windows automatically",
                 mw5Who());
        noteShow(note, 4);
        logf("mw5: cockpit '%ls': the parts on the glass are automatic again", g_mw5Name);
        Beep(1000, 40);
        return;
    }
    if (part == 9 && !shift) { // all of this cockpit's monitors off / on: off, every part is on the glass
        bool on = !g_mw5ScreensWanted;
        mw5CockpitPutStr(L"screens", on ? L"1" : L"0");
        mw5ReadIni();
        swprintf(note, 200,
                 on ? L"%ls: the monitors show the HUD again" : L"%ls: monitors off - all of the HUD on the glass",
                 g_mw5Name);
        noteShow(note, 4);
        logf("mw5: cockpit '%ls': monitors %s (saved)", g_mw5Name, on ? "on" : "off - the HUD on the glass");
        Beep(on ? 1200 : 700, 40);
        return;
    }
    if (part == 9) { // the chosen part leaves its monitor and goes onto the glass
        p = g_m5GlassLast;
        int mon = p >= 0 && p != M5_TOP ? mw5MonitorOf(p) : -1;
        if (mon < 0) {
            noteShow(p < 0 ? L"Choose a part first: Ctrl+Alt+Shift+1..5 (radar, target, damage, lance, weapons)"
                           : L"That part is not on a monitor",
                     4);
            Beep(300, 150);
            return;
        }
        swprintf(k, 32, L"screen_%d", mon);
        mw5CockpitPutStr(k, nullptr);
        swprintf(k, 32, L"screen_%d_alt", mon);
        mw5CockpitPutStr(k, nullptr);
        if (!(g_m5Glass[p][2] > 0.5f)) { // it was taken off the glass once: placed automatically
            swprintf(k, 32, L"glass_%ls", g_m5PartKey[p]);
            mw5CockpitPutStr(k, nullptr);
        }
        mw5ReadIni();
        swprintf(note, 200, L"%ls: %ls off monitor %d, on the glass now (Ctrl+Alt+Shift + arrows move it)", g_mw5Name,
                 g_m5PartName[p], mon);
        noteShow(note, 5);
        logf("mw5: cockpit '%ls': %ls off monitor %d, onto the glass (saved)", g_mw5Name, g_m5PartName[p], mon);
        Beep(1000, 40);
        return;
    }
    if (shift && p >= 0) {
        g_m5All = false;
        g_m5GlassLast = p, mw5HiTouch();
        if (p != M5_TOP && mw5MonitorOf(p) >= 0)
            swprintf(note, 200,
                     L"%ls (on a monitor) chosen: Ctrl+Alt+Shift + arrows move what it shows, PgUp/PgDn nearer/more, "
                     L"Ins/Del longer/shorter",
                     g_m5PartName[p]);
        else
            swprintf(note, 200,
                     L"%ls chosen: Ctrl+Alt+Shift + arrows move it, PgUp/PgDn size, Ins/Del depth, 0 removes%ls",
                     g_m5PartName[p],
                     (p == 0 || p >= M5_HEAT) && mw5BarsOwn() ? L" - 1 again: the next of radar, heat, speed" : L"");
        noteShow(note, 5);
        Beep(900, 40);
        return;
    }
    if (shift) {
        p = g_m5GlassLast;
        if (p < 0 || !mw5PartIs(p)) {
            noteShow(L"Choose a part first: Ctrl+Alt+Shift+1..6 (radar, target, damage, lance, weapons, top strip)", 4);
            Beep(300, 150);
            return;
        }
        mw5G(p)[2] = 0;
        mw5GlassPut(p);
        swprintf(note, 200, L"%ls: %ls not shown", mw5Who(), g_m5PartName[p]);
        noteShow(note, 4);
        logf("mw5: cockpit '%ls': %ls off the glass (saved)", g_mw5Name, g_m5PartName[p]);
        Beep(600, 40);
        return;
    }
    bool onMonitor = n >= 0 && n < MW5_SCREENS && p != M5_TOP;
    float right = 0, up = 0;
    if (!onMonitor && (p < 0 || !g_m5GlassOn || !mw5GlassAim(mw5G(p)[3], &right, &up))) {
        noteShow(L"Ctrl+Alt+1..6 (radar, target, damage, lance, weapons, top strip): onto the monitor or the glass you "
                 L"look at",
                 4);
        Beep(300, 150);
        return;
    }
    float want[4] = {};
    if (p >= 0) mw5PartNow(p, want);
    // the part leaves the monitor that showed it
    for (int i = 0; i < MW5_SCREENS && p >= 0 && p != M5_TOP && !plain; ++i) {
        float r[4]; // (heat and speed: by what the monitor shows now - the radar's strip holds their places too)
        if (p >= M5_HEAT)
            mw5RectNow(i, r);
        else
            memcpy(r, g_m5Rect[i], sizeof r);
        if (i == n || !mcHolds(r, 0.5f * (want[0] + want[2]), 0.5f * (want[1] + want[3]))) continue;
        swprintf(k, 32, L"screen_%d", i);
        mw5CockpitPutStr(k, nullptr);
        swprintf(k, 32, L"screen_%d_alt", i);
        mw5CockpitPutStr(k, nullptr);
    }
    if (onMonitor) {
        wchar_t b[96] = L"";
        if (p >= 0) swprintf(b, 96, L"%.3f %.3f %.3f %.3f", want[0], want[1], want[2], want[3]);
        swprintf(k, 32, L"screen_%d", n);
        mw5CockpitPutStr(k, p >= 0 ? b : nullptr);
        swprintf(k, 32, L"screen_%d_alt", n);
        mw5CockpitPutStr(k, p == 3 ? lanceAlt : nullptr);
        if (p >= 0) mw5CockpitPutStr(L"screens", L"1");
        mw5ReadIni();
        swprintf(note, 200, L"%ls: monitor %d shows %ls", g_mw5Name, n, p >= 0 ? g_m5PartName[p] : L"nothing");
        logf("mw5: cockpit '%ls': monitor %d shows %ls (saved)", g_mw5Name, n, p >= 0 ? g_m5PartName[p] : L"nothing");
    } else {
        float *g = mw5G(p);
        g[0] = right, g[1] = up;
        if (!(g[2] > 0.5f)) g[2] = mw5DefW(p);
        mw5GlassPut(p);
        mw5ReadIni();
        g = mw5G(p);
        g_m5GlassLast = p, mw5HiTouch();
        swprintf(note, 200,
                 plain ? L"%ls: %ls at %+.0f right %+.0f up" : L"%ls: %ls on the glass, %+.0f right %+.0f up", mw5Who(),
                 g_m5PartName[p], right, up);
        logf("mw5: cockpit '%ls': %ls on the glass at %.1f right, %.1f up, %.1f wide, %.2f m away (saved)", g_mw5Name,
             g_m5PartName[p], right, up, g[2], g[3]);
    }
    noteShow(note, 4);
    Beep(1200, 40);
}

// Ctrl+Alt+Shift + Home / End: the picture of the chosen part's monitor is turned (step degrees, clockwise)
static void mw5MonitorTurn(float step) {
    int p = g_m5GlassLast, mon = p >= 0 && p != M5_TOP ? mw5MonitorOf(p) : -1;
    if (mon < 0) {
        noteShow(p < 0 ? L"Choose a part first: Ctrl+Alt+Shift+1..5 (radar, target, damage, lance, weapons)"
                       : L"That part is not on a monitor",
                 4);
        Beep(300, 150);
        return;
    }
    mw5HiTouch();
    g_m5Turn[mon] = mcTurnNorm(g_m5Turn[mon] + step);
    wchar_t key[32], b[32], note[200];
    swprintf(key, 32, L"screen_%d_turn", mon);
    swprintf(b, 32, L"%.0f", g_m5Turn[mon]);
    mw5CockpitPutStr(key, g_m5Turn[mon] ? b : nullptr);
    swprintf(note, 200, L"%ls on monitor %d: turned %+.0f degrees", g_m5PartName[p], mon, g_m5Turn[mon]);
    noteShow(note, 3);
    logf("mw5: cockpit '%ls': monitor %d turned %.0f degrees (saved)", g_mw5Name, mon, g_m5Turn[mon]);
    Beep(1100, 30);
}

// Ctrl+Alt+Shift + arrows, PgUp / PgDn, Ins / Del (k: 0..7): the chosen part's place, size, distance
static void mw5GlassAdjust(int k) {
    if (g_m5All && !mw5Active()) { // all parts of the row together: they keep their places against each other
        int n = 0;
        for (int i = 0; i < M5_HEAT; ++i) { // (heat and speed are no parts of the row's)
            float *g = mw5G(i);
            if (!(g[2] > 0.5f)) continue; // (hidden: stays hidden)
            if (k == 0) g[1] += 1;
            if (k == 1) g[1] -= 1;
            if (k == 2) g[0] += 1;
            if (k == 3) g[0] -= 1;
            if (k == 4)
                g[2] = min(120.0f, g[2] * 1.05f), g[0] *= 1.05f,
                g[1] *= 1.05f; // (larger about the view's middle: the row stays a row)
            if (k == 5) g[2] = max(2.0f, g[2] / 1.05f), g[0] /= 1.05f, g[1] /= 1.05f;
            if (k == 6) g[3] = min(20.0f, g[3] * 1.05f);
            if (k == 7) g[3] = max(0.3f, g[3] / 1.05f);
            mw5GlassPut(i);
            ++n;
        }
        wchar_t note[200];
        swprintf(note, 200, L"%ls: all %d parts %ls", mw5Who(), n,
                 k < 2   ? (k == 0 ? L"up" : L"down")
                 : k < 4 ? (k == 2 ? L"right" : L"left")
                 : k < 6 ? (k == 4 ? L"larger" : L"smaller")
                         : (k == 6 ? L"farther" : L"nearer"));
        noteShow(note, 3);
        logf("mw5: %ls: all %d parts of the row changed together (key %d, saved)", mw5Who(), n, k);
        Beep(k < 4 ? 1000 : k < 6 ? 1400 : 800, 30);
        return;
    }
    int p = g_m5GlassLast;
    if (p < 0 || !mw5PartIs(p)) {
        noteShow(L"Choose a part first: Ctrl+Alt+Shift+1..6 (radar, target, damage, lance, weapons, top strip)", 4);
        Beep(300, 150);
        return;
    }
    mw5HiTouch();
    int mon = p != M5_TOP ? mw5MonitorOf(p) : -1;
    if (mon >= 0) { // on a monitor: which piece of the HUD image it shows
        float *r = g_m5Rect[mon], was[4];
        memcpy(was, r, sizeof was);
        float now[4]; // (a list as long as drawn: changed from what is shown; set by hand from now on)
        mw5RectNow(mon, now);
        memcpy(r, now, sizeof now);
        float w = r[2] - r[0], h = r[3] - r[1], cu = 0.5f * (r[0] + r[2]), cv = 0.5f * (r[1] + r[3]);
        if (k == 0) r[1] -= 0.01f, r[3] -= 0.01f; // the picture's window moves: up, down, right, left
        if (k == 1) r[1] += 0.01f, r[3] += 0.01f;
        if (k == 2) r[0] += 0.01f, r[2] += 0.01f;
        if (k == 3) r[0] -= 0.01f, r[2] -= 0.01f;
        if (k == 4 || k == 5) { // PgUp: nearer (less of the picture, larger), PgDn: more of it
            float f = k == 4 ? 1 / 1.05f : 1.05f;
            r[0] = cu - 0.5f * w * f, r[2] = cu + 0.5f * w * f, r[1] = cv - 0.5f * h * f, r[3] = cv + 0.5f * h * f;
        }
        if (k == 6) r[3] += 0.02f; // Ins: longer downwards (a list with more lines), Del: shorter
        if (k == 7) r[3] -= 0.02f;
        float d[4];
        mw5PartNow(p, d);
        bool ok = r[0] >= -0.02f && r[1] >= -0.02f && r[2] <= 1.06f && r[3] <= 1.02f && r[2] - r[0] >= 0.03f &&
                  r[3] - r[1] >= 0.03f && mcHolds(r, 0.5f * (d[0] + d[2]), 0.5f * (d[1] + d[3]));
        wchar_t note[200], key[32], b[96];
        if (!ok) {
            memcpy(r, was, sizeof was);
            swprintf(note, 200, L"%ls on monitor %d: no further", g_m5PartName[p], mon);
            noteShow(note, 3);
            Beep(300, 100);
            return;
        }
        swprintf(key, 32, L"screen_%d", mon);
        swprintf(b, 96, L"%.3f %.3f %.3f %.3f", r[0], r[1], r[2], r[3]);
        mw5CockpitPutStr(key, b);
        swprintf(note, 200, L"%ls on monitor %d: shows %.2f..%.2f across, %.2f..%.2f down", g_m5PartName[p], mon, r[0],
                 r[2], r[1], r[3]);
        noteShow(note, 3);
        Beep(k < 4 ? 1000 : k < 6 ? 1400 : 800, 30);
        return;
    }
    float *g = mw5G(p);
    if (!(g[2] > 0.5f)) g[2] = mw5DefW(p); // it was off the glass
    if (k == 0) g[1] += 1;
    if (k == 1) g[1] -= 1;
    if (k == 2) g[0] += 1;
    if (k == 3) g[0] -= 1;
    if (k == 4) g[2] = min(120.0f, g[2] * 1.05f);
    if (k == 5) g[2] = max(2.0f, g[2] / 1.05f);
    if (k == 6) g[3] = min(20.0f, g[3] * 1.05f);
    if (k == 7) g[3] = max(0.3f, g[3] / 1.05f);
    mw5GlassPut(p);
    mw5GlassFit(); // (the others placed automatically keep clear of it)
    wchar_t note[200];
    swprintf(note, 200, L"%ls: %+.0f right, %+.0f up, %.1f wide, %.2f m away", g_m5PartName[p], g[0], g[1], g[2], g[3]);
    noteShow(note, 3);
    Beep(k < 4 ? 1000 : k < 6 ? 1400 : 800, 30);
}

// hot keys, once a frame
void mw5OnPresent() {
    if (!g_mw5IniRead) mw5ReadIni();
    mw5ForMech();
    g_mechMw5 = g_mw5On && g_mw5State == 1; // (the seat kept for a cockpit of ours, mech.cpp)
    bool ctrl = (m5Key(VK_CONTROL) & 0x8000) != 0, alt = (m5Key(VK_MENU) & 0x8000) != 0;
    bool shift = (m5Key(VK_SHIFT) & 0x8000) != 0;
    {
        static bool was;
        bool down = ctrl && alt && (m5Key(VK_F11) & 0x8000);
        if (down && !was) mw5Next((m5Key(VK_SHIFT) & 0x8000) ? -1 : 1);
        was = down;
    }
    {
        static bool was;
        bool down = ctrl && !alt && (m5Key(VK_F11) & 0x8000);
        if (down && !was) {
            mw5ReadIni();
            if (!g_mw5Name[0] || g_mw5State < 0) {
                logf("mw5: no usable cockpit ([vr] mw5_cockpit)");
                Beep(300, 200);
            } else {
                g_mw5On = !g_mw5On;
                logf("mw5: cockpit '%ls' %s", g_mw5Name, g_mw5On ? "on" : "off");
                wchar_t note[160];
                swprintf(note, 160, g_mw5On ? L"Cockpit: %ls" : L"Cockpit off (%ls)", g_mw5Name);
                noteShow(note, 3);
                Beep(g_mw5On ? 1200 : 600, 60);
            }
        }
        was = down;
    }
    if (!g_mw5On && !mw5Plain()) return;
    if (g_mw5On) { // the seat, the eye in the mesh, the mesh itself or the HUD picture's shape changed: the automatic
                   // places on the glass are found anew
        static float last[9];
        float now[9] = {g_vr.seatUp, g_vr.seatFwd, g_vr.cockpitScale,     g_mw5Eye[0],   g_mw5Eye[1],
                        g_mw5Eye[2], g_mw5Scale,   (float)g_m5Tri.size(), mw5HudAspect()};
        if (g_mw5State == 1 && memcmp(last, now, sizeof now) != 0) {
            memcpy(last, now, sizeof now);
            mw5GlassFit();
        }
    }
    {
        static bool wasN[10];
        for (int k = 0; k < 10; ++k) {
            bool down = ctrl && alt && (m5Key('0' + k) & 0x8000);
            if (down && !wasN[k]) mw5Assign(k, shift);
            wasN[k] = down;
        }
    }
    {
        static bool wasT[2];
        const int turn[2] = {VK_HOME, VK_END};
        for (int k = 0; k < 2; ++k) {
            bool down = ctrl && alt && shift && (m5Key(turn[k]) & 0x8000);
            if (down && !wasT[k]) mw5MonitorTurn(k ? 5.0f : -5.0f);
            wasT[k] = down;
        }
    }
    static bool was[8];
    const int keys[8] = {VK_UP, VK_DOWN, VK_RIGHT, VK_LEFT, VK_PRIOR, VK_NEXT, VK_INSERT, VK_DELETE};
    for (int k = 0; k < 8; ++k) {
        bool down = ctrl && alt && (m5Key(keys[k]) & 0x8000);
        if (down && !was[k] && shift) {
            mw5GlassAdjust(k);
        } else if (down && !was[k] && k < 6 && g_mw5On) {
            if (k == 0) g_mw5Eye[2] += 0.02f;
            if (k == 1) g_mw5Eye[2] -= 0.02f;
            if (k == 2) g_mw5Eye[1] += 0.02f;
            if (k == 3) g_mw5Eye[1] -= 0.02f;
            if (k == 4) g_mw5Scale *= 1.02f;
            if (k == 5) g_mw5Scale /= 1.02f;
            mw5CockpitPutF(L"eye_up_m", g_mw5Eye[1]);
            mw5CockpitPutF(L"eye_forward_m", g_mw5Eye[2]);
            mw5CockpitPutF(L"scale", g_mw5Scale);
            logf("mw5: eye %.2f m up, %.2f m forward, size %.3f (saved)", g_mw5Eye[1], g_mw5Eye[2], g_mw5Scale);
            wchar_t note[160];
            swprintf(note, 160, L"%ls: eye %+.2f m up, %+.2f m forward, size %.2f", g_mw5Name, g_mw5Eye[1], g_mw5Eye[2],
                     g_mw5Scale);
            noteShow(note, 3);
            Beep(k < 2 ? 800 : k < 4 ? 1000 : 1400, 30);
        }
        was[k] = down;
    }
}
