// The shaders that find the box on a target in the HUD's picture and move it into the eyes' pictures (cross.cpp,
// crossMarkFind; what the box looks like and how it is told is written there).
#ifndef MW4VR_MARK_HLSL_H
#define MW4VR_MARK_HLSL_H

static const char g_mkHlsl[] = R"HLSL(
cbuffer Mark : register(b0) {
    float4 at0, atU, atV; // the HUD picture's corner in the target (clip space); from there to the right one, the lower one
    float4 part;          // the cross-hair's part of the picture, pixels: emptied of the cross-hair already
    int4 size;            // the picture's width and height; how wide an edge may be drawn; the box's side
    int4 way;             // x: 0 columns, 1 rows
};
Texture2D t : register(t0);
float red(int2 p) { // (outside the picture: nothing)
    float4 c = t.Load(int3(p, 0));
    return max(max(c.r, c.b) - c.g, 0);
}
RWStructuredBuffer<uint> count : register(u0); // an edge that begins here (lower 16 bits), one that ends here
RWStructuredBuffer<uint> best : register(u1);  // 0: columns, 1: rows - pairs | further apart | place
int first(uint b) { return 8191 - int(b & 8191); }
int last(uint b) { return first(b) + size.w - 6 + 15 - int((b >> 13) & 15); }
int pairs(uint b) { return int(b >> 17); }
[numthreads(64, 1, 1)] void cs_edges(uint3 id : SV_DispatchThreadID) {
    int n = int(id.x);
    if (n >= (way.x ? size.y : size.x)) return;
    int a = int(0.08 * size.y), b = int(0.8 * size.y), step = 4;
    if (way.x) a = first(best[0]), b = last(best[0]) + 1, step = 2;
    int2 k = way.x ? int2(0, size.z) : int2(size.z, 0);
    uint up = 0, down = 0;
    for (int i = a; i < b; i += step) {
        int2 p = way.x ? int2(i, n) : int2(n, i);
        float v = red(p);
        if (v <= 0.02) continue;
        float l = red(p - k), r = red(p + k);
        if (l < 0.6 * v && v >= 0.5 * r) ++up;
        if (r < 0.6 * v && v >= 0.5 * l) ++down;
    }
    count[n] = up | (down << 16);
}
[numthreads(64, 1, 1)] void cs_pair(uint3 id : SV_DispatchThreadID) {
    int n = int(id.x), end = way.x ? size.y : size.x;
    if (n >= end || (way.x && (n < 0.08 * size.y || n > 0.8 * size.y))) return;
    uint up = count[n] & 0xffff, most = 0;
    if (!up) return;
    for (int d = 0; d < 13; ++d) {
        int m = n + size.w - 6 + d;
        if (m >= end) break;
        uint s = min(min(up, count[m] >> 16), 1023);
        if (s) most = max(most, (s << 17) | uint(15 - d) << 13 | uint(8191 - n));
    }
    InterlockedMax(best[way.x], most);
}
StructuredBuffer<uint> found : register(t1);
struct V { float4 p : SV_Position; float2 at : TEXCOORD0; nointerpolation int4 box : TEXCOORD1; };
// a quarter of each pair of edges at the least (every fourth row was looked at, every second column)
bool there(uint x, uint y) { return pairs(x) * 16 >= size.w && pairs(y) * 8 >= size.w; }
V vs_mark(uint id : SV_VertexID) {
    static const uint corner[6] = {0, 1, 2, 2, 1, 3};
    uint k = corner[id % 6], x = found[0], y = found[1];
    V o;
    o.box = int4(first(x), first(y), last(x), last(y));
    int rim = size.z + 1; // (its edges are soft: they were found where they are half as dense as inside)
    o.at = float2((k & 1) ? o.box.z + 1 + rim : o.box.x - rim, (k & 2) ? o.box.w + 1 + rim : o.box.y - rim);
    o.p = there(x, y) ? at0 + o.at.x / size.x * atU + o.at.y / size.y * atV : float4(0, 0, -1, 1);
    return o;
}
bool beyond(int2 p, int4 box) { return any(p < box.xy - size.z) || any(p > box.zw + size.z); }
bool other(float4 c) { return c.g > 0.3 * max(c.r, c.b); } // (the cross-hair's green over it)
// Something red that lies over the box: clearly denser than the box's mirror image is there (left and right are the
// same) - and than what lies beside that, as the middle between the two edges is known to a few pixels only: at the
// sharp outer edge the box itself was taken for something foreign, and a thin line of it stayed in the HUD's image.
// (Not in the columns of its two upright edges: the left one is denser halfway up than the right one, and was left
// standing in the HUD's image as a thin line.)
bool foreign(float4 a, int2 m, int4 box) {
    if (m.x < box.x + 3 * size.z || m.x > box.z - 3 * size.z) return false;
    float b = 0;
    for (int k = -1; k <= 1; ++k) {
        float4 c = t.Load(int3(m.x + k * size.z, m.y, 0));
        if (!other(c)) b = max(b, max(c.r, c.b));
    }
    return max(a.r, a.b) > b + 0.12;
}
int2 mirror(int2 p, int4 box) { return int2(box.x + box.z - p.x, p.y); }
// the box's own pixel: where something else lies over it, its mirror image's
float4 own(int2 p, int4 box) {
    if (beyond(p, box)) return float4(0, 0, 0, 0);
    int2 m = mirror(p, box);
    float4 a = t.Load(int3(p, 0)), b = t.Load(int3(m, 0));
    if (!other(a) && !foreign(a, m, box)) return a;
    return other(b) || foreign(b, p, box) ? float4(0, 0, 0, 0) : b;
}
float4 ps_mark(V i) : SV_Target {
    float2 f = i.at - 0.5;
    int2 p = int2(floor(f));
    f -= floor(f);
    float4 c = lerp(lerp(own(p, i.box), own(p + int2(1, 0), i.box), f.x),
                    lerp(own(p + int2(0, 1), i.box), own(p + int2(1, 1), i.box), f.x), f.y);
    // (the target's view encodes what is written, and blends in linear light as the runtime does a layer)
    return float4(lerp(pow(abs((c.rgb + 0.055) / 1.055), 2.4), c.rgb / 12.92, step(c.rgb, 0.04045)), c.a);
}
// how much of the image's pixel goes (alpha): all of it - but not something red that lies over the box, and the green
// over it only where the image has no green any more (crossSplit filled the box's colour in there)
float4 ps_out(V i) : SV_Target {
    int2 p = int2(i.at);
    if (beyond(p, i.box)) return float4(0, 0, 0, 0);
    float4 c = t.Load(int3(p, 0));
    bool gone = other(c) ? all(p >= int2(part.xy)) && all(p < int2(part.zw)) : !foreign(c, mirror(p, i.box), i.box);
    return float4(0, 0, 0, gone ? 1 : 0);
}
// The box alone, for a picture of its own (world_turn's thread lays it over the eyes' pictures). The first row: where
// in the HUD's picture its first pixel lies (x, y), and z 1 if there is a box; the rows below it: the box.
V vs_patch(uint id : SV_VertexID) {
    uint x = found[0], y = found[1];
    V o;
    o.box = int4(first(x), first(y), last(x), last(y));
    o.at = there(x, y) ? 1 : 0;
    o.p = float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float4 ps_patch(V i) : SV_Target {
    int2 p = int2(i.p.xy), from = i.box.xy - size.z - 1;
    if (p.y == 0) return float4(from, i.at.x, 0);
    return i.at.x > 0.5 ? own(from + p - int2(0, 1), i.box) : float4(0, 0, 0, 0);
}
)HLSL";

#endif // MW4VR_MARK_HLSL_H
