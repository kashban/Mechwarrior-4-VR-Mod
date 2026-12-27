// MW4VR's arithmetic without Windows, Direct3D or the game: plain functions of numbers, so that
// tests/core_test.cpp can test them outside the game (tests/mutate.py plants errors into this file).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// ---- 3x4 matrices (rows: axis x, y, z; the fourth column the translation) ----
static const float MC_STEP_MAX = 0.03125f; // a step of the cockpit against the camera: under 3 cm, 0.03 rad a frame

// out = a o b; out must not be a or b
static inline void mcMul34(const float *a, const float *b, float *out) {
    for (int i = 0; i < 3; ++i) {
        const float *r = a + i * 4;
        for (int j = 0; j < 4; ++j) out[i * 4 + j] = r[0] * b[j] + r[1] * b[4 + j] + r[2] * b[8 + j];
        out[i * 4 + 3] += r[3];
    }
}

// view axis k (0 right, 1 up, 2 forward) of the element matrix m, in the world; A: the view's axes in the
// element's own coordinates (3x3, an axis per column)
static inline void mcViewAxis(const float *m, const float *A, int k, float *v) {
    for (int i = 0; i < 3; ++i) v[i] = m[i * 4] * A[k] + m[i * 4 + 1] * A[3 + k] + m[i * 4 + 2] * A[6 + k];
}

static inline float mcDot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// ---- the cockpit's sway from its place in the world (sway.cpp) ----
// A rigid 3x4 (rows: axes, the fourth column the translation) the other way round: out must not be m
static inline void mcInv34(const float *m, float *out) {
    for (int i = 0; i < 3; ++i) {
        out[i * 4 + 3] = -(m[i] * m[3] + m[4 + i] * m[7] + m[8 + i] * m[11]);
        for (int j = 0; j < 3; ++j) out[i * 4 + j] = m[j * 4 + i];
    }
}
// The cockpit's pose against the camera, in view space (x right, y up, z forward): base is the camera's matrix
// (camera -> world), shape the cockpit's (cockpit -> world), A the view's axes in the camera's own coordinates
// (3x3, an axis per column). rel: 3x4, view <- cockpit.
static inline void mcShapeInView(const float *base, const float *A, const float *shape, float *rel) {
    float inv[12], loc[12];
    mcInv34(base, inv);
    mcMul34(inv, shape, loc);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j) rel[i * 4 + j] = A[i] * loc[j] + A[3 + i] * loc[4 + j] + A[6 + i] * loc[8 + j];
}
// From a point fixed to the cockpit as the eye has it now to where the eye had it a frame ago: now and was are the
// cockpit's mesh -> view space (3x4, the mesh's scale in their axes; view space is the same size in both). out: 3x4,
// view a frame ago <- view now. false: no scale to go by.
static inline bool mcSeatStep(const float *was, const float *now, float *out) {
    float a[12], b[12], inv[12];
    const float *from[2] = {was, now};
    float *to[2] = {a, b};
    for (int k = 0; k < 2; ++k) {
        const float *m = from[k];
        const float s = sqrtf(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]);
        if (!(s > 1e-6f)) return false;
        for (int i = 0; i < 12; ++i) to[k][i] = i % 4 == 3 ? m[i] : m[i] / s;
    }
    mcInv34(b, inv);
    mcMul34(a, inv, out);
    return true;
}
// The small movement from one such pose to the next: a point p of the camera's space that goes with the
// cockpit moves to p + d + w x p (about the camera). false: no small movement - a cut to another view.
static inline bool mcShapeStep(const float *prev, const float *cur, float *w, float *d) {
    float inv[12], m[12];
    mcInv34(prev, inv);
    mcMul34(cur, inv, m);
    w[0] = 0.5f * (m[9] - m[6]), w[1] = 0.5f * (m[2] - m[8]), w[2] = 0.5f * (m[4] - m[1]);
    d[0] = m[3], d[1] = m[7], d[2] = m[11];
    return mcDot3(w, w) < MC_STEP_MAX * MC_STEP_MAX && mcDot3(d, d) < MC_STEP_MAX * MC_STEP_MAX;
}

// ---- the right eye's view from the left eye's (replay.cpp) ----
// 4x4 matrices of doubles, row-major, on column vectors: the world's coordinates are large against an eye's 6 cm.
struct McM4 {
    double m[16];
};
static inline McM4 mcM4Mul(const McM4 &a, const McM4 &b) {
    McM4 r;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            r.m[i * 4 + j] = a.m[i * 4] * b.m[j] + a.m[i * 4 + 1] * b.m[4 + j] + a.m[i * 4 + 2] * b.m[8 + j] +
                             a.m[i * 4 + 3] * b.m[12 + j];
    return r;
}
// a 3x4 (rows: axes, the fourth column the translation) as a 4x4
static inline McM4 mcM4From34(const float *c) {
    McM4 r = {{c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10], c[11], 0, 0, 0, 1}};
    return r;
}
// (limits as powers of two)
static const double MC_DET_MIN = 1.0 / 1099511627776.0; // a determinant under 2^-40: no inverse
static const double MC_PROJ_UNIT = 1.0 / 64;            // how far the w row may be from a unit vector
static const double MC_PROJ_MIN = 1.0 / 16;             // the smallest scale of a projection
static const double MC_PROJ_NEAR = 1.0 / 8192;          // its smallest near term
// the inverse of a matrix whose last row is 0 0 0 1; false: it has none
static inline bool mcM4InvAffine(const McM4 &a, McM4 *out) {
    const double *m = a.m;
    double c0 = m[5] * m[10] - m[6] * m[9], c1 = m[6] * m[8] - m[4] * m[10], c2 = m[4] * m[9] - m[5] * m[8];
    double det = m[0] * c0 + m[1] * c1 + m[2] * c2;
    if (fabs(det) < MC_DET_MIN) return false;
    const double r[] = {c0 / det, (m[2] * m[9] - m[1] * m[10]) / det, (m[1] * m[6] - m[2] * m[5]) / det,
                        c1 / det, (m[0] * m[10] - m[2] * m[8]) / det, (m[2] * m[4] - m[0] * m[6]) / det,
                        c2 / det, (m[1] * m[8] - m[0] * m[9]) / det,  (m[0] * m[5] - m[1] * m[4]) / det};
    McM4 o = {{r[0], r[1], r[2], -(r[0] * m[3] + r[1] * m[7] + r[2] * m[11]), r[3], r[4], r[5],
               -(r[3] * m[3] + r[4] * m[7] + r[5] * m[11]), r[6], r[7], r[8],
               -(r[6] * m[3] + r[7] * m[7] + r[8] * m[11]), 0, 0, 0, 1}};
    *out = o;
    return true;
}
// The projection, read from a world -> clip matrix W = P V (rows of W: x, y, depth, w; the w row is the view's
// unit forward axis):  P = [p00 0 j0 0 | 0 p11 j1 0 | 0 0 a b | 0 0 1 0]  on a view-space point (x right, y up,
// z forward, 1). ok: W is such a matrix.
struct McProj {
    double p00, p11, j0, j1, a, b;
    bool ok;
};
static inline double mcDot3d(const float *a, const float *b) {
    return (double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2];
}
static inline McProj mcProjFrom(const float *w) {
    McProj p = {};
    const float *f = w + 12;
    if (fabs(sqrt(mcDot3d(f, f)) - 1) > MC_PROJ_UNIT) return p;
    p.j0 = mcDot3d(w, f);
    p.j1 = mcDot3d(w + 4, f);
    p.p00 = sqrt(mcDot3d(w, w) - p.j0 * p.j0);
    p.p11 = sqrt(mcDot3d(w + 4, w + 4) - p.j1 * p.j1);
    p.a = mcDot3d(w + 8, f);
    p.b = w[11] - p.a * w[15];
    p.ok = p.p00 > MC_PROJ_MIN && p.p11 > MC_PROJ_MIN && fabs(p.b) > MC_PROJ_NEAR;
    return p;
}
static inline McM4 mcProjM(const McProj &p) {
    McM4 r = {{p.p00, 0, p.j0, 0, 0, p.p11, p.j1, 0, 0, 0, p.a, p.b, 0, 0, 1, 0}};
    return r;
}
static inline McM4 mcProjInv(const McProj &p) {
    McM4 r = {{1 / p.p00, 0, 0, -p.j0 / p.p00, 0, 1 / p.p11, 0, -p.j1 / p.p11, 0, 0, 0, 1, 0, 0, 1 / p.b, -p.a / p.b}};
    return r;
}
// The step from the left eye's view space to the right eye's. An eye's pose: R (3x3, columns = the eye's axes)
// and t, both in the game camera's view space - a point x of the eye's own space is R x + t there. So a point x
// of the left eye's space is R1^T (R0 x + t0 - t1) in the right eye's.
static inline McM4 mcEyeStep(const float *R0, const float *t0, const float *R1, const float *t1) {
    McM4 h = {};
    for (int i = 0; i < 3; ++i) {
        h.m[i * 4 + 3] =
            R1[i] * ((double)t0[0] - t1[0]) + R1[3 + i] * ((double)t0[1] - t1[1]) + R1[6 + i] * ((double)t0[2] - t1[2]);
        for (int j = 0; j < 3; ++j)
            h.m[i * 4 + j] = (double)R1[i] * R0[j] + (double)R1[3 + i] * R0[3 + j] + (double)R1[6 + i] * R0[6 + j];
    }
    h.m[15] = 1;
    return h;
}
// The right eye's matrices from the left eye's. With the projection P (the eyes share it) and the step Hv:
// a matrix M into the left eye's clip space is kc M for the right eye, one out of it M kcInv; for a thing that
// goes with the eye (the sky) kcTurn M - the eyes' turn against each other without the step between them.
// With the eyes' camera matrices c0, c1 (3x4, camera -> world): a place p in the world that is fixed to the
// camera is kwInv p for the right eye; kw is its inverse (a matrix W from the world into something fixed to the
// camera becomes W kw - and kc W = W kw for the world -> clip matrix: the check of all this).
struct McStereo {
    McM4 kc, kcInv, kcTurn, kw, kwInv;
};
static inline bool mcStereo(const McProj &p, const McM4 &hv, const float *c0, const float *c1, McStereo *s) {
    McM4 hvInv, c0i, c1i, C0 = mcM4From34(c0), C1 = mcM4From34(c1);
    if (!p.ok || !mcM4InvAffine(hv, &hvInv) || !mcM4InvAffine(C0, &c0i) || !mcM4InvAffine(C1, &c1i)) return false;
    McM4 P = mcProjM(p), Pi = mcProjInv(p), turn = hv;
    turn.m[3] = turn.m[7] = turn.m[11] = 0;
    s->kc = mcM4Mul(mcM4Mul(P, hv), Pi);
    s->kcInv = mcM4Mul(mcM4Mul(P, hvInv), Pi);
    s->kcTurn = mcM4Mul(mcM4Mul(P, turn), Pi);
    s->kw = mcM4Mul(C0, c1i);
    s->kwInv = mcM4Mul(C1, c0i);
    return true;
}
// the largest difference of an element
static inline double mcM4Apart(const McM4 &a, const McM4 &b) {
    double e = 0;
    for (int i = 0; i < 16; ++i) e = fmax(e, fabs(a.m[i] - b.m[i]));
    return e;
}
// a 4x4 of floats (a shader's constant) times a 4x4 of doubles, either way round, back into the floats
static inline McM4 mcM4OfFloats(const float *f) {
    McM4 m = {{f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9], f[10], f[11], f[12], f[13], f[14], f[15]}};
    return m;
}
static inline void mcM4ToFloats(const McM4 &m, float *f) {
    for (int i = 0; i < 16; ++i) f[i] = (float)m.m[i];
}
static inline void mcM4Left(const McM4 &k, float *f) { mcM4ToFloats(mcM4Mul(k, mcM4OfFloats(f)), f); }
static inline void mcM4Right(const McM4 &k, float *f) { mcM4ToFloats(mcM4Mul(mcM4OfFloats(f), k), f); }
// The inverse of a world -> clip matrix W = P V (mcProjFrom): V^-1 P^-1. false: W is no such matrix.
static inline bool mcM4InvView(const float *w, McM4 *out) {
    const McProj p = mcProjFrom(w);
    if (!p.ok) return false;
    const McM4 Pi = mcProjInv(p);
    const McM4 V = mcM4Mul(Pi, mcM4OfFloats(w)); // (its last row is 0 0 0 1 but for the rounding: not read below)
    McM4 Vi;
    if (!mcM4InvAffine(V, &Vi)) return false;
    *out = mcM4Mul(Vi, Pi);
    return true;
}
// Has an object moved in the world from the last frame to this one? The game hands a rigid object's shader its
// matrix into clip space for both frames (toClip, prevToClip: 16 floats, row-major, on column vectors). For an
// object that stands, the last frame's is k times this frame's, k = Wprev Wnow^-1 of the camera's world -> clip
// matrices. Told: how far the object's origin lay in the last frame's picture from where it would have lain had
// it stood - in clip units over its distance (0.001 is a pixel or so).
static inline double mcObjMoved(const McM4 &k, const float *toClip, const float *prevToClip) {
    const double c[4] = {toClip[3], toClip[7], toClip[11], toClip[15]};
    const double qx = prevToClip[3], qy = prevToClip[7], qw = prevToClip[15];
    double p[4];
    for (int i = 0; i < 4; ++i)
        p[i] = k.m[i * 4] * c[0] + k.m[i * 4 + 1] * c[1] + k.m[i * 4 + 2] * c[2] + k.m[i * 4 + 3] * c[3];
    const double s = fmax(fabs(qw), 1.0);
    return fmax(fmax(fabs(p[0] - qx), fabs(p[1] - qy)), fabs(p[3] - qw)) / s;
}
// the same in floats alone (many matrices a frame: the instances): out = k f; out must not be k or f
static inline void mcM4MulF(const float *k, const float *f, float *out) {
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            out[i * 4 + j] =
                k[i * 4] * f[j] + k[i * 4 + 1] * f[4 + j] + k[i * 4 + 2] * f[8 + j] + k[i * 4 + 3] * f[12 + j];
}
// a place (3 floats) through an affine matrix
static inline void mcM4Point(const McM4 &k, float *f) {
    double x = f[0], y = f[1], z = f[2];
    for (int i = 0; i < 3; ++i)
        f[i] = (float)(k.m[i * 4] * x + k.m[i * 4 + 1] * y + k.m[i * 4 + 2] * z + k.m[i * 4 + 3]);
}

// ---- which way the right eye is made (replay.cpp, [vr] replay_right=2) ----
// Two ways: the game draws both eyes, or it draws the left one and the mod repeats its draws for the right one
// ("replay"). Replay saves the processor a pass and costs the graphics card a little; which is faster depends
// on which of the two the frame waits for. That is told by how long the system's Present waits: long - for the
// graphics card; hardly - the processor is the limit (or neither: the headset's rate is reached).
// The frames of a battle are watched a window at a time. When they are slower than the headset's and the limit
// is the one the other way would ease, the other way is tried for some frames, and kept if it is faster by a
// sixteenth; if not, it is not tried again for a while, each time twice as long.
// A battle begins with replay: on most maps it is the faster way, and a battle's first seconds are not spent
// finding that out. And the game's own way is tried only where it can win at all: it costs the processor a
// second pass of the camera, about MC_AUTO_SECOND of the first - with that added to the processor's part of a
// frame (the frame less the wait for the graphics card) it must still come out faster.
// A rest ends early when the frames have become much longer than they were at the last trial (MC_AUTO_CHANGE):
// the scene is another one, and what that trial found does not hold for it. (A trial lost in the easy flight
// around the mech kept the slower way for the heavy scene after it, 900 frames long - 20 pictures a second.)
struct McAuto {
    bool replay;    // the way in use
    bool trying;    // the other way is being tried
    unsigned n;     // frames of the window or the trial so far
    double sum;     // their lengths (ms)
    double waits;   // their waits in Present (ms)
    double passes;  // their passes of the main camera (ms)
    double before;  // the mean length before the trial
    double after;   // the mean length in the last trial
    unsigned rest;  // frames until a trial may begin again
    unsigned pause; // the rest after the last trial that brought nothing
    double seen;    // the mean length the last trial was decided at (0: none yet)
    unsigned rn;    // while resting: frames of the window so far
    double rsum;    // ... and their lengths
};
// Counted in frames: the rest when a battle begins (it loads still); the frames watched at a time; the frames of
// a trial that do not count (new textures, histories) and all its frames; the rest after a trial that was kept,
// after a first one that brought nothing, and the longest.
enum { MC_AUTO_START = 120, MC_AUTO_WINDOW = 45, MC_AUTO_SETTLE = 25, MC_AUTO_TRIAL = 70 };
enum { MC_AUTO_KEPT_REST = 225, MC_AUTO_PAUSE = 900, MC_AUTO_PAUSE_MAX = 7200 };
enum { MC_AUTO_NONE, MC_AUTO_TRY, MC_AUTO_KEEP, MC_AUTO_BACK };
static const double MC_AUTO_SLOW = 11.625; // a mean frame longer than this (ms) is slower than 90 a second
static const double MC_AUTO_GPU = 2.0;     // a mean wait in Present above this: the graphics card is the limit
static const double MC_AUTO_CPU = 0.75;    // one under this: it is not
static const double MC_AUTO_GAIN = 0.9375; // a trial is kept when its frames are this much of the ones before
static const double MC_AUTO_SECOND = 0.75; // the game's pass for the second eye, against the first one's
static const double MC_AUTO_CHANGE = 1.5;  // frames this much longer than at the last trial: another scene
// a battle begins: with replay, or (a mission of MC_GAME_DRAWS) with the game drawing both eyes
static inline McAuto mcAutoStart(bool replay = true) {
    McAuto a = {};
    a.replay = replay;
    a.rest = MC_AUTO_START;
    return a;
}
// The missions a battle begins without replay on: measured on 2026-11-20 on all 54 instant-action missions
// (docs/PERFORMANCE.md), these were faster by more than a thirtieth with the game drawing both eyes - the
// graphics card is their limit, and replay costs it a change of the render targets for every draw. What a
// battle begins with is not what it stays with: mcAutoStep goes on watching.
static const char *const MC_GAME_DRAWS[] = {
    "avalon01_spaceport",   "colsm02_medium",       "colsm04_assault",       "concourse pro",
    "exford01_junglerecon", "exford02_stormpatrol", "exford03_beachfight",   "exford04_backstab",
    "fact01_light",         "fact03_heavy",         "fact05_championship",   "hallor02_checkpoint",
    "hesp03_assault",       "hesp04_stealth",       "jungle01_light",        "jungle02_medium",
    "jungle03_heavy",       "jungle04_assault",     "jungle05_championship", "styk01_reinforce",
    "styk02_peace_talks",   "styk04_assassination", "talon04_countrylife",
};
static inline bool mcGameDraws(const char *mission) {
    for (const char *m : MC_GAME_DRAWS)
        if (strcmp(m, mission) == 0) return true;
    return false;
}
// The mission a text of n bytes names last, as "<mark><name>\\" (mw4hook's log: "...|missions\\<name>\\..."), in
// small letters. The last mark in the text decides. false: there is none, or what follows it is no name - not
// ended yet (the line is being written), not on one line, or too long for out (cap bytes); out is not to be used
static inline bool mcMissionOf(const char *text, size_t n, const char *mark, char *out, size_t cap) {
    size_t ml = strlen(mark);
    bool found = false;
    for (size_t at = 0; at + ml <= n; ++at) {
        if (memcmp(text + at, mark, ml) != 0) continue;
        const char *s = text + at + ml, *q = (const char *)memchr(s, '\\', n - at - ml);
        size_t len = q ? (size_t)(q - s) : 0;
        found = len > 0 && len < cap && !memchr(s, '\n', len);
        if (!found) continue;
        out[len] = 0;
        for (size_t i = 0; i < len; ++i) out[i] = s[i] >= 'A' && s[i] <= 'Z' ? (char)(s[i] + 32) : s[i];
    }
    return found;
}
// one frame of a battle: its length, the time the system's Present waited in it and the time the main camera's
// pass took (ms). What happened: nothing, a trial began (a.replay is the other way now), a trial was kept, or
// it was not (a.replay is back)
static inline int mcAutoStep(McAuto &a, double frame, double wait, double pass) {
    if (!a.trying) {
        if (a.rest) {
            --a.rest;
            a.rsum += frame;
            if (++a.rn < MC_AUTO_WINDOW) return MC_AUTO_NONE;
            if (a.seen > 0 && a.rsum / MC_AUTO_WINDOW > a.seen * MC_AUTO_CHANGE) a.rest = 0;
            a.rn = 0, a.rsum = 0;
            return MC_AUTO_NONE;
        }
        a.sum += frame, a.waits += wait, a.passes += pass;
        if (++a.n < MC_AUTO_WINDOW) return MC_AUTO_NONE;
        double mean = a.sum / MC_AUTO_WINDOW, w = a.waits / MC_AUTO_WINDOW, p = a.passes / MC_AUTO_WINDOW;
        a.n = 0, a.sum = 0, a.waits = 0, a.passes = 0;
        bool other =
            a.replay ? w > MC_AUTO_GPU && mean - w + MC_AUTO_SECOND * p < mean * MC_AUTO_GAIN : w < MC_AUTO_CPU;
        if (!(mean > MC_AUTO_SLOW && other)) return MC_AUTO_NONE;
        a.before = mean, a.replay = !a.replay, a.trying = true;
        return MC_AUTO_TRY;
    }
    if (++a.n > MC_AUTO_SETTLE) a.sum += frame;
    if (a.n < MC_AUTO_TRIAL) return MC_AUTO_NONE;
    double mean = a.sum / (MC_AUTO_TRIAL - MC_AUTO_SETTLE);
    a.n = 0, a.sum = 0, a.trying = false, a.after = mean;
    a.rn = 0, a.rsum = 0;
    if (mean < a.before * MC_AUTO_GAIN) {
        a.pause = 0, a.rest = MC_AUTO_KEPT_REST, a.seen = mean;
        return MC_AUTO_KEEP;
    }
    a.replay = !a.replay, a.seen = a.before;
    a.pause = a.pause ? (unsigned)fmin(a.pause * 2.0, (double)MC_AUTO_PAUSE_MAX) : MC_AUTO_PAUSE;
    a.rest = a.pause;
    return MC_AUTO_BACK;
}

// ---- the camera's frustum planes (cam.cpp) ----
// Six planes (normal, d: inside is n.p <= d): far, near, right, left, bottom, top.
struct McFrustum {
    float planes[24];
    float d0, d1;      // how the game's planes 0 and 1 lie to the mech's view (1 and -1 when the layout is as known)
    float farD, nearD; // the game's far and near distance
    float t;           // the side planes' tangent used
};

// The game's planes pl (made from the mech's own view, matrix base) made anew for the view out, the side
// planes at the tangent given but never narrower than 1.6 (58 degrees: the headset's widest side is 55).
// The near plane comes half as near (the head moves in the cockpit). false: pl is not laid out as known.
static inline bool mcFrustumPlanes(const float *pl, const float *base, const float *out, const float *A, float tangent,
                                   McFrustum *res) {
    float fb[3], pb[3] = {base[3], base[7], base[11]};
    mcViewAxis(base, A, 2, fb);
    res->d0 = mcDot3(pl, fb);
    res->d1 = mcDot3(pl + 4, fb);
    if (!(res->d0 > 0.98f && res->d1 < -0.98f)) return false;
    float farD = pl[3] - mcDot3(fb, pb), nearD = -pl[7] - mcDot3(fb, pb);
    float r[3], u[3], f[3], p[3] = {out[3], out[7], out[11]};
    mcViewAxis(out, A, 0, r), mcViewAxis(out, A, 1, u), mcViewAxis(out, A, 2, f);
    float t = fabsf(tangent);
    t = t < 20.0f ? fmaxf(t, 1.6f) : 1.6f;
    float fp = mcDot3(f, p);
    float *n = res->planes;
    n[0] = f[0], n[1] = f[1], n[2] = f[2];
    n[4] = -f[0], n[5] = -f[1], n[6] = -f[2];
    n[3] = fp + farD, n[7] = -fp - (nearD > 0.05f ? nearD * 0.5f : nearD);
    const float *side[4] = {r, r, u, u};
    const float sg[4] = {1, -1, -1, 1};
    for (int k = 0; k < 4; ++k) {
        float v[3], l = 0;
        for (int i = 0; i < 3; ++i) v[i] = sg[k] * side[k][i] - t * f[i], l += v[i] * v[i];
        l = sqrtf(l);
        float *o = n + 8 + 4 * k;
        o[0] = v[0] / l, o[1] = v[1] / l, o[2] = v[2] / l;
        o[3] = mcDot3(o, p);
    }
    res->farD = farD, res->nearD = nearD, res->t = t;
    return true;
}

// How far the camera's far plane - the one the game culls with - is pulled in (cam.cpp): to where the map's fog
// is whole, and a little beyond. What lies farther is drawn in the fog's colour alone, and mw4hook draws far
// (far_scale: four times the game's kilometre) - with nothing to see of it, three quarters of the processor's
// time for a frame went into what the fog hides (Tharkad: 53 pictures a second, 89 without). 0: not pulled in -
// no fog, values that are none, or the fog ends no nearer than the far plane.
static const float MC_FOG_BEYOND = 1.0625f; // the plane lies this much of the fog's end away
static const float MC_FOG_LEAST = 64;       // a fog's end nearer than this (m) is not believed
static inline float mcFogCut(float fogStart, float fogEnd, float farD) {
    if (!(fogStart >= 0 && fogEnd > fogStart && fogEnd >= MC_FOG_LEAST)) return 0;
    const float cut = fogEnd * MC_FOG_BEYOND;
    return cut < farD ? cut : 0;
}

// ---- the wide HUD (hud.cpp) ----

// [vr] hud_extra_width as read: 1 (not wider) for anything outside 1..1.3
static inline float mcWideFactor(float k) { return k <= 1.3f ? fmaxf(k, 1.0f) : 1.0f; }
// the layer texture's width for a picture w wide: a multiple of 8
static inline unsigned mcWideWidth(unsigned w, float k) {
    return k > 1.001f ? ((unsigned)(w * k + 0.5f) + 7) & ~7u : w;
}

// ---- the parts of the HUD image shown as quads (vr.cpp) ----
// u, v: 0..1 over the game's picture (u beyond 1 with the wide HUD), v down.

enum { MC_RECTS = 32, MC_SPANS = 8, MC_CAMS = 4 };
enum { MC_NEAR = 0, MC_FAR = 1, MC_NEAR_OPAQUE = 2, MC_FAR_OPAQUE = 3, MC_FAR_UP = 4, MC_FADE = 5, MC_FAR_SMALL = 6 };
enum { MC_FAR_AIMED = 7 }; // a far part where a glance of the game's looks (mcTurnedRects)
enum {
    MC_SHOWN = 15
}; // as many parts every runtime shows beside the world's layer (a runtime may show more: mcHudRects' shown)
// a part on the cockpit's glass: MC_GLASS + its number; a camera's window in it, opaque: MC_GLASS_OPAQUE + its number
enum { MC_GLASSES = 8, MC_GLASS = 8, MC_GLASS_OPAQUE = 16 };
struct McRects {
    float rc[MC_RECTS][5]; // u0 v0 u1 v1 kind
    int n;
};

// slivers are left out
static inline void mcAdd(McRects &q, float u0, float v0, float u1, float v1, float kind) {
    if (q.n < MC_RECTS && u1 - u0 > 0.005f && v1 - v0 > 0.005f) {
        float *r = q.rc[q.n++];
        r[0] = u0, r[1] = v0, r[2] = u1, r[3] = v1, r[4] = kind;
    }
}

static inline bool mcMeet(const float *c, float u0, float v0, float u1, float v1) {
    return c[0] < u1 && c[2] > u0 && c[1] < v1 && c[3] > v0;
}

// a rectangle without what the rectangle c covers of it (c null: all of it): above, below, left, right
static inline void mcAddCut(McRects &q, const float *c, float u0, float v0, float u1, float v1, float kind) {
    if (!(c && mcMeet(c, u0, v0, u1, v1))) {
        mcAdd(q, u0, v0, u1, v1, kind);
        return;
    }
    float a0 = fmaxf(c[0], u0), a1 = fmaxf(c[1], v0), a2 = fminf(c[2], u1), a3 = fminf(c[3], v1); // what the two share
    mcAdd(q, u0, v0, u1, a1, kind);
    mcAdd(q, u0, a3, u1, v1, kind);
    mcAdd(q, u0, a1, a0, a3, kind);
    mcAdd(q, a2, a1, u1, a3, kind);
}

// the rectangle c cut out of every far part there is, and added by its own as kind
static inline void mcMoveOut(McRects &q, const float *c, float kind) {
    int n0 = q.n;
    for (int i = 0; i < n0; ++i) {
        float *r = q.rc[i];
        if (r[4] != MC_FAR) continue;
        float u0 = r[0], v0 = r[1], u1 = r[2], v1 = r[3];
        if (!mcMeet(c, u0, v0, u1, v1)) continue;
        float a0 = fmaxf(c[0], u0), a1 = fmaxf(c[1], v0), a2 = fminf(c[2], u1),
              a3 = fminf(c[3], v1); // what the two share
        r[3] = a1;                  // what lies above it; then below, left, right
        mcAdd(q, u0, a3, u1, v1, MC_FAR);
        mcAdd(q, u0, a1, a0, a3, MC_FAR);
        mcAdd(q, a2, a1, u1, a3, MC_FAR);
    }
    mcAdd(q, c[0], c[1], c[2], c[3], kind);
}

// A point p before an eye (its axes: x right, y up, z back) in the eye's picture, whose edges are the tangents tan
// (left, right, up, down): x, y, z, w for the rasterizer, which leaves out what lies behind the eye. Linear in p: a
// plane's points lie between its corners', wherever these are. false: no view.
static inline bool mcMarkPoint(const float *p, const float *tan, float *clip) {
    const float w = -p[2], dx = tan[1] - tan[0], dy = tan[2] - tan[3];
    if (!(dx > 0) || !(dy > 0)) return false;
    clip[0] = (2 * p[0] - (tan[1] + tan[0]) * w) / dx;
    clip[1] = (2 * p[1] - (tan[2] + tan[3]) * w) / dy;
    clip[2] = 0.5f * w, clip[3] = w;
    return true;
}

// The other way round: which pixel of the HUD picture (w x h) an eye's ray d meets. The picture stands D before the
// reference, W wide and H high about straight ahead; R: the eye's axes in the reference's (3x3, row-major), o: the
// eye's place there. rows (3 of 4): the pixel is rows0 * d over rows2 * d, rows1 * d over rows2 * d; where rows2 * d
// is not below 0 the ray does not go there.
static inline void mcMarkRows(const float *R, const float *o, float D, float W, float H, float w, float h, float *rows) {
    const float far_ = -D - o[2];
    rows[3] = rows[7] = rows[11] = 0;
    for (int i = 0; i < 3; ++i) {
        rows[i] = w * ((0.5f + o[0] / W) * R[6 + i] + far_ / W * R[i]);
        rows[4 + i] = h * ((0.5f - o[1] / H) * R[6 + i] - far_ / H * R[3 + i]);
        rows[8 + i] = R[6 + i];
    }
}

// a monitor's part r (u0 v0 u1 v1) of the HUD image: if it reaches into the top strip (above v = T), its span
// of u goes into iv, kept in rising order of u0
static inline void mcTopSpan(float (*iv)[2], int &n, const float *r, float T) {
    if (n >= MC_SPANS || !(r[2] > r[0] && r[3] > r[1]) || r[1] >= T) return;
    int k = n++;
    for (; k > 0 && iv[k - 1][0] > r[0]; --k) iv[k][0] = iv[k - 1][0], iv[k][1] = iv[k - 1][1];
    iv[k][0] = r[0], iv[k][1] = r[2];
}

// a monitor's second part a in the left side column (u < L): how far down it reaches, if further than v
static inline float mcLeftAlt(const float *a, float L, float v) {
    return a[2] > a[0] && a[3] > a[1] && a[0] < L ? fmaxf(a[3], v) : v;
}

// the same for a part a in the right side column (u > R)
static inline float mcRightAlt(const float *a, float R, float v) {
    return a[2] > a[0] && a[3] > a[1] && a[2] > R ? fmaxf(a[3], v) : v;
}

struct McHud {
    float T, B, L, R; // the far middle: marks stay on their targets there
    float UR;         // the image's right edge (beyond 1: the wide HUD)
    int nCam; // the small cameras' windows this frame (at most MC_CAMS); one about the middle is the zoom window
    float cam[MC_CAMS][4];
    float margin; // cut away around the zoom window (the game's frame of it)
    bool screens; // the cockpit's monitors show the near frame
    int nSpan;    // what they show of the top strip (mcTopSpan; at most MC_SPANS)
    float span[MC_SPANS][2];
    float leftAlt;  // and of the left column (mcLeftAlt)
    float rightAlt; // and of the right one (mcRightAlt)
    float twist[4]; // the torso mark, shown higher
    float twistDv;
    int nGlass; // parts shown on the cockpit's glass (at most MC_GLASSES)
    float glass[MC_GLASSES][4];
    float cross[4]; // the cross-hair with what belongs to it, shown smaller about its middle (empty: as it is)
    float wide[2];  // v from..to: a band right across the picture, shown in one piece (empty: none; mcWideBand)
};

// the point u v lies in the rectangle r (not on its edge)
static inline bool mcHolds(const float *r, float u, float v) { return r[0] < u && u < r[2] && r[1] < v && v < r[3]; }

// A monitor's second part a (the lance list with its open orders menu) that shows the point u v (the list's
// middle): how far down it reaches while the menu reaches down to `down` - the part grows with it, and the monitor
// shows the whole of it, smaller. Any other part: as far as it is set.
static inline float mcAltBottom(const float *a, float u, float v, float down) {
    return mcHolds(a, u, v) ? fmaxf(a[3], down) : a[3];
}

// A list opened over a menu, found in the menu's picture (blue, green, red, one more; w x h, `pitch` bytes a row).
// The game draws every such list alike: black inside, with white or grey texts and one line marked blue, a thin
// light line along its left side - from its field's top down - that meets one along its bottom in a corner.
// Nothing else on the screens does: a field is one line high, the frames of texts have round corners or coloured
// ones.
static inline bool mcGrey(const unsigned char *p) { // as good as no colour
    return abs(p[0] - p[1]) <= 24 && abs(p[1] - p[2]) <= 24 && abs(p[0] - p[2]) <= 24;
}
static inline bool mcListLight(const unsigned char *p, int least) { // a piece of those lines
    return p[0] >= least && p[1] >= least && p[2] >= least && mcGrey(p);
}
static inline bool mcListInside(const unsigned char *p) { // black, or the marked line's blue
    return (p[0] <= 24 && p[1] <= 24 && p[2] <= 24) || (p[0] >= p[1] + 40 && p[0] >= p[2] + 60);
}
// Is all of this box (left, top, right, bottom, pixels) a list's: black or blue by half at least, and the rest
// without colour - but for a twentieth (the pointer's rim)?
static inline bool mcListIn(const unsigned char *px, int w, int h, int pitch, const int *box) {
    if (box[0] < 0 || box[1] < 0 || box[2] > w || box[3] > h) return false;
    int n = 0, in = 0, odd = 0;
    for (int y = box[1]; y < box[3]; y += 2)
        for (int x = box[0]; x < box[2]; x += 2) {
            const unsigned char *p = px + (size_t)y * pitch + x * 4;
            ++n;
            if (mcListInside(p))
                ++in;
            else if (!mcGrey(p))
                ++odd;
        }
    return n > 0 && in * 2 >= n && odd * 20 <= n;
}
// The largest such list; box: without its field, the line above the list's first line is its top. false: none.
// (The line along the left is nearly white, the one along the bottom a middle grey. What lies beside a list may
// cut into a line for some pixels, and the left one may lie a pixel to the side in some rows; the pointer over
// one is as light as it is.)
static inline bool mcListBox(const unsigned char *px, int w, int h, int pitch, int *box) {
    const int low = h * 9 / 200, high = h * 35 / 100, wide = w * 4 / 100, widest = w * 55 / 100, cut = 4;
    int most = 0;
    for (int x = 1; x + wide < w; ++x) { // (a list further right is too narrow)
        int top, last;
        int rows = 0, own = 0; // the line's rows so far (0: no line), and those that have it in this very column
        for (int y = 0; y <= h; ++y) {
            if (y < h) {
                const unsigned char *p = px + (size_t)y * pitch + x * 4;
                const bool here = mcListLight(p, 75);
                if (mcListInside(p + 12) && (here || mcListLight(p - 4, 75) || mcListLight(p + 4, 75))) {
                    if (!rows) top = y;
                    last = y, rows = y + 1 - top;
                    if (here) ++own;
                }
                if (!rows || y - last <= cut) continue;
            }
            const bool line = rows >= low && rows <= high && own * 2 >= rows;
            rows = own = 0;
            if (!line) continue;
            int right = x, end = last; // the line along the bottom: where the left one ends
            for (int by = last - cut; by <= last + cut && by < h; ++by) {
                const unsigned char *q = px + (size_t)by * pitch;
                int to = x;
                for (int i = x; i < w && i - to <= cut; ++i)
                    if (mcListLight(q + i * 4, 50)) to = i;
                if (to >= right) right = to, end = by;
            }
            if (right - x < wide || right - x > widest) continue; // (wider: the box of the screen's help text)
            int b[4] = {x, top, right + 1, end + 1};
            for (int t = top + h * 3 / 200; t < top + h * 7 / 200; ++t) { // (the line under its field)
                int n = 0;
                for (int i = x; i < right; ++i)
                    if (mcListLight(px + (size_t)t * pitch + i * 4, 50)) ++n;
                if (n * 5 >= (right - x) * 4) b[1] = t;
            }
            const int area = (b[2] - b[0]) * (b[3] - b[1]);
            if (b[3] - b[1] >= h * 4 / 100 && area > most && // (two fields, one above the other, are lower)
                mcListIn(px, w, h, pitch, b))
                most = area, memcpy(box, b, sizeof b);
        }
    }
    return most != 0;
}
// A monitor's part r that shows the weapon list as it comes (def: the part as it is given to a monitor - nobody
// changed it by hand): it ends where the list drawn ends (found; a mech has more weapons or fewer), no further
// down than `most` and not above the part's own middle (by that a part is known). The monitor shows the whole of
// it, as large as it fits. A part set by hand stays as set; so does every part while no list was found (found 0).
static inline bool mcRectIs(const float *r, const float *def) {
    for (int i = 0; i < 4; ++i)
        if (!(fabsf(r[i] - def[i]) < 0.002f)) return false;
    return true;
}
static inline float mcListBottom(const float *r, const float *def, float found, float most) {
    if (!mcRectIs(r, def) || !(found > 0)) return r[3];
    return fminf(fmaxf(found, 0.5f * (def[1] + def[3]) + 0.01f), most);
}
// The radar's strip of the HUD image (u0 v0 u1 v1; the picture is `aspect` times as wide as high): heat and coolant
// left of the radar, the speed right of it. The radar itself is round, as high as the strip, in the picture's
// middle. A monitor that shows the whole strip shows the radar small (in a screen's wide picture at a third of its
// width): the strip is three parts - the radar alone (u0..u1 of it, the square about u = 0.5), and what is left of
// the strip on either side. false: one thing (u0, u1: the strip's) - no picture yet, or one much higher than wide.
static const float MC_RADAR_WIDE = 1.4f, MC_RADAR_MIN = 0.9f;
static inline bool mcRadarAlone(const float *strip, float aspect, float *u0, float *u1) {
    *u0 = strip[0], *u1 = strip[2];
    if (!(aspect >= MC_RADAR_MIN) || !(strip[3] > strip[1])) return false;
    const float half = 0.5f * (strip[3] - strip[1]) / aspect;
    if (!(0.5f - half > strip[0] + 0.01f && 0.5f + half < strip[2] - 0.01f)) return false; // (nothing left beside it)
    *u0 = 0.5f - half, *u1 = 0.5f + half;
    return true;
}
// Where the bars' parts end beside the radar's square u0..u1. In a wide picture (a screen's, from MC_RADAR_WIDE on)
// the bars stand far out: heat and coolant end where the square begins, the speed begins where it ends. In a
// picture about as wide as high (the headset's) the bars stand on the radar's rim, inside the square: their parts
// reach into it - by 0.036 and 0.010 of a square picture's width, as measured there - and the radar's monitor
// shows the bars on its rim as well. The bars are lower than the radar: there the parts leave out the strip's top
// (cut: so much of its height), where they showed the radar's upper rim and its numbers.
static inline void mcRadarBars(float u0, float u1, float aspect, float *heatTo, float *speedFrom, float *cut) {
    const bool wide = aspect >= MC_RADAR_WIDE;
    *heatTo = wide ? u0 : u0 + 0.036f / aspect;
    *speedFrom = wide ? u1 : u1 - 0.010f / aspect;
    *cut = wide ? 0.0f : 0.265f;
}

// The eye's turn in the mech's torso (radians about its upright axis) without what the steps add: a glance of the
// game's is a quarter turn to a side (or none), panned into quickly (some 145 degrees a second), and with every
// step the eye turns a degree to and fro about that, slowly (below 10 degrees a second). The two are told apart by
// their speed: a change faster than MC_GLANCE_PAN is the glance's and is taken as it comes; a slower one is the
// steps' and is left out. What the steps added while the glance panned stays in it - two degrees at most: standing
// within MC_GLANCE_NEAR of a quarter turn's multiple, the glance goes to that multiple, MC_GLANCE_EASE a second
// (too slowly to be seen). (Told apart by their size - a glance from a degree and a half on - the picture jerked
// as a glance began and ended: the pan's first step is as large as that.)
// A hit throws the eye aside as fast as a glance pans, and the eye comes back slowly: the throw was taken, the way
// back was not, and what was left over stayed for the rest of the mission - hit after hit the cross-hair wandered
// off the middle (recording of 2026-12-24). So where the eye itself stands near a quarter turn's multiple and does
// not pan, the glance goes to that one from any distance, most of the way in MC_GLANCE_BACK seconds.
// s: kept between the calls (zeroed: nothing known yet). el: the eye's turn now. dt: seconds since the call before.
struct McGlance {
    float g, prev;
    bool has;
};
static const float MC_GLANCE_PAN = 0.7f, MC_GLANCE_EASE = 0.035f, MC_GLANCE_NEAR = 0.0524f,
                   MC_GLANCE_BACK = 0.5f;
static inline float mcGlanceStep(McGlance &s, float el, float dt) {
    const float quarter = 1.5707963f;
    if (!s.has) { // the first: at a quarter turn's multiple, or panning
        const float whole = roundf(el / quarter) * quarter;
        s.has = true, s.prev = el;
        s.g = fabsf(el - whole) < MC_GLANCE_NEAR ? whole : el;
        return s.g;
    }
    const float d = el - s.prev;
    s.prev = el;
    if (fabsf(d) > MC_GLANCE_PAN * dt) return s.g += d;
    const float stands = roundf(el / quarter) * quarter, left = stands - s.g;
    if (fabsf(el - stands) < MC_GLANCE_NEAR && fabsf(left) >= MC_GLANCE_NEAR)
        return s.g += left * fminf(dt / MC_GLANCE_BACK, 1.0f);
    const float off = roundf(s.g / quarter) * quarter - s.g, step = MC_GLANCE_EASE * dt;
    if (fabsf(off) < MC_GLANCE_NEAR) s.g += fminf(fmaxf(off, -step), step);
    return s.g;
}

// How much of a box lies in another: the share of a's volume that is inside b, 0 to 1. A box: its lowest corner,
// its highest (6 numbers). A box without a volume: 0.
// What it is for (arms.cpp): the weapons put on a mech are no elements of its scene - a Behemoth's long barrels are
// not, the block of the arm they stick in is. A part that is no element's goes with the arm's part it sticks in,
// from MC_ARM_STUCK of its volume on.
static const float MC_ARM_STUCK = 0.25f;
static inline float mcBoxShare(const float *a, const float *b) {
    float in = 1, all = 1;
    for (int k = 0; k < 3; ++k) {
        const float len = a[k + 3] - a[k];
        if (!(len > 0)) return 0;
        in *= fmaxf(fminf(a[k + 3], b[k + 3]) - fmaxf(a[k], b[k]), 0.0f);
        all *= len;
    }
    return in / all;
}

// The list's end as shown, from its end as found picture by picture: longer at once (nothing of it is cut off),
// shorter only after the same shorter end was found `frames` times running (a row that blinks does not make the
// picture jump). cand, count: what is kept between the calls. found 0 (no list in the picture): as it was.
static inline float mcListSettle(float shown, float found, float *cand, int *count, int frames) {
    const float eps = 0.004f;
    if (!(found > 0)) return shown;
    if (found > shown + eps || !(shown > 0)) return *count = 0, found;
    if (!(found < shown - eps)) return *count = 0, shown;
    if (fabsf(found - *cand) < eps)
        ++*count;
    else
        *cand = found, *count = 1;
    if (*count < frames) return shown;
    return *count = 0, found;
}

// degrees as -180 < d <= 180 (a whole turn is none; what is no number: 0)
static inline float mcTurnNorm(float d) {
    if (!(d > -1e6f && d < 1e6f)) return 0;
    d = fmodf(d, 360.0f);
    if (d > 180)
        d -= 360;
    else if (d <= -180)
        d += 360;
    return d;
}

// A monitor (width / height: mon) shows a part of the HUD image (width / height: part) whole, undistorted and as
// large as it fits, turned deg clockwise. m[0..1], m[2..3]: the rows that take the monitor's uv about its middle
// (u to the right, v down) to the part's about its middle (inside: both within -0.5..0.5)
static inline void mcTurnFit(float mon, float part, float deg, float *m) {
    const float c = cosf(deg * 0.01745329252f), s = sinf(deg * 0.01745329252f);
    const float ac = fabsf(c), as = fabsf(s);
    const float kw = mon / (part * ac + as), kh = 1 / (part * as + ac);
    const float k = fminf(kw, kh); // the part's height in monitor heights
    m[0] = mon * c / (part * k), m[1] = s / (part * k);
    m[2] = -mon * s / k, m[3] = c / k;
}

// A part fitted by mcTurnFit (m) that is to hang at the top of its own picture rather than in the middle: how far
// the part's v (about its middle) is moved - the picture's upper edge lies on the monitor's edge it looks to, what
// is left free lies below it. A picture turned by other than quarter turns stays in the middle (0).
static inline float mcTurnTop(const float *m) {
    if (fabsf(m[2]) > 1e-4f && fabsf(m[3]) > 1e-4f) return 0;
    return fmaxf(0.5f * (fabsf(m[2]) + fabsf(m[3])) - 0.5f, 0.0f);
}

// The eye's place in a mesh drawn with m (3 rows of 4, mesh -> view: a rotation times the size s, then a shift)
static inline void mcEyeInMesh(const float *m, float s, float *eye) {
    for (int j = 0; j < 3; ++j) eye[j] = -(m[j] * m[3] + m[4 + j] * m[7] + m[8 + j] * m[11]) / (s * s);
}

// true and zr: the zoom window (the last window whose centre lies in the middle of the picture)
static inline bool mcZoomWindow(const McHud &h, float *zr) {
    bool zoom = false;
    for (int i = 0; i < h.nCam; ++i) {
        float cu = 0.5f * (h.cam[i][0] + h.cam[i][2]);
        if (cu > 0.3f && cu < 0.7f) {
            memcpy(zr, h.cam[i], sizeof h.cam[i]);
            zoom = true;
        }
    }
    return zoom;
}

// The list, in the order drawn: the far middle around the zoom window; with monitors what none of them shows
// (top strip, side columns) far and the torso mark moved up, without monitors the near frame; the cross-hair
// (small: a part of its own, while no zoom window is open); the zoom window far and opaque; without monitors the
// other windows near and opaque.
static inline void mcHudRectsWith(const McHud &h, McRects &q, bool shrink) {
    q.n = 0;
    float zr[4], zc[4]; // the zoom window, and with its frame: what is cut out of the rest
    const float *cut = nullptr;
    if (mcZoomWindow(h, zr)) {
        zc[0] = zr[0] - h.margin, zc[1] = zr[1] - h.margin, zc[2] = zr[2] + h.margin, zc[3] = zr[3] + h.margin;
        cut = zc;
    }
    float T = h.T, B = h.B, L = h.L, R = h.R, UR = h.UR;
    if (h.screens) {
        // the middle and the side columns (messages), each column from where the part above it ends, in as few
        // rectangles as there can be (the runtime shows 16 layers): the middle alone down to the higher column's
        // top, with that column down to the other's top, then the whole width
        float a = fminf(fmaxf(h.leftAlt, T), B), b = fminf(fmaxf(h.rightAlt, T), B), lo = fminf(a, b), hi = fmaxf(a, b);
        mcAddCut(q, cut, L, T, R, lo, MC_FAR);
        mcAddCut(q, cut, 0, a, R, hi, MC_FAR);
        mcAddCut(q, cut, L, b, UR, hi, MC_FAR);
        mcAddCut(q, cut, 0, hi, UR, B, MC_FAR);
        float u = 0; // the top strip between the monitors' parts (the compass, mission texts)
        for (int i = 0; i < h.nSpan; ++i) {
            mcAddCut(q, cut, u, 0, h.span[i][0], T, MC_FAR); // (nothing where the spans overlap: mcAdd leaves it out)
            u = fmaxf(u, h.span[i][1]);
        }
        mcAddCut(q, cut, u, 0, UR, T, MC_FAR);
        const float *tw = h.twist;
        if (!cut && tw[2] > tw[0] && tw[3] > tw[1] && h.twistDv != 0) mcMoveOut(q, tw, MC_FAR_UP);
    } else {
        mcAddCut(q, cut, L, T, R, B, MC_FAR);
        const float nearRc[4][4] = {{0, 0, UR, T}, {0, B, UR, 1}, {0, T, L, B}, {R, T, UR, B}};
        for (const auto &nr : nearRc) {
            float u0 = nr[0], v0 = nr[1], u1 = nr[2], v1 = nr[3];
            if (cut && mcMeet(zc, u0, v0, u1, v1)) { // left and right of the window only
                mcAdd(q, u0, v0, zc[0], v1, MC_NEAR);
                mcAdd(q, zc[2], v0, u1, v1, MC_NEAR);
            } else {
                mcAdd(q, u0, v0, u1, v1, MC_NEAR);
            }
        }
    }
    const float *cr = h.cross;
    if (shrink && !cut && cr[2] > cr[0] && cr[3] > cr[1]) mcMoveOut(q, cr, MC_FAR_SMALL);
    if (cut) mcAdd(q, zr[0], zr[1], zr[2], zr[3], MC_FAR_OPAQUE);
    for (int i = 0; i < h.nCam && !h.screens; ++i) { // the other windows (the target's view), over the frame
        float cu = 0.5f * (h.cam[i][0] + h.cam[i][2]);
        if (cu > 0.3f && cu < 0.7f) continue;
        mcAdd(q, h.cam[i][0], h.cam[i][1], h.cam[i][2], h.cam[i][3], MC_NEAR_OPAQUE);
    }
    for (int g = 0; g < h.nGlass;
         ++g) { // the parts on the glass, each with the windows in it (the target's view) over it
        const float *r = h.glass[g];
        // (without the zoom window: it opens over the middle and reaches into the lists beside it - a corner of
        // the zoomed picture stood on their panes. A part that holds the window's middle keeps it.)
        const bool own = cut && mcHolds(r, 0.5f * (zr[0] + zr[2]), 0.5f * (zr[1] + zr[3]));
        mcAddCut(q, own ? nullptr : cut, r[0], r[1], r[2], r[3], (float)(MC_GLASS + g));
        for (int i = 0; i < h.nCam; ++i) {
            const float *c = h.cam[i];
            if (mcHolds(r, 0.5f * (c[0] + c[2]), 0.5f * (c[1] + c[3])))
                mcAdd(q, c[0], c[1], c[2], c[3], (float)(MC_GLASS_OPAQUE + g));
        }
    }
}

// The game writes a hint now and then - white on a dark box, right across the picture: wider than the far
// middle, its ends lay in the near frame's columns (or on the monitors), the box cut in three. Such a band is
// found in the HUD image (vr.cpp reads three columns of it: at the middle's two edges and between them) and shown
// in one piece, far: the rows where all three columns hold something, the longest run of them. Not a sliver
// (below a 256th of the rows), and nothing that lies over much of the picture (above a fifth: a sheet).
enum { MC_WIDE_ALPHA = 8 };
static inline bool mcWideBand(const unsigned char *l, const unsigned char *m, const unsigned char *r, int n, int *r0,
                              int *r1) {
    int best, at, run;
    best = at = run = 0;
    for (int i = 0; i < n; ++i) {
        const bool on = l[i] >= MC_WIDE_ALPHA && m[i] >= MC_WIDE_ALPHA && r[i] >= MC_WIDE_ALPHA;
        run = on ? run + 1 : 0;
        if (run > best) best = run, at = i - run + 1;
    }
    if (best * 256 < n || best * 5 > n) return false;
    *r0 = at, *r1 = at + best;
    return true;
}
// What hangs below a part of the HUD image (the lance orders' menu below the lance list): one column of the image
// through the part, its alpha by rows. From the row `from` on (the part's lower edge) the rows that hold something,
// gaps of up to `gap` rows passed over (between a text's lines). The row after the last of them; `from`: nothing
// hangs there (nor where the edge lies above the column).
static inline int mcHangsTo(const unsigned char *col, int n, int from, int gap) {
    if (from < 0) return from;
    int last = from;
    for (int i = last; i < n && i - last <= gap; ++i)
        if (col[i] >= MC_WIDE_ALPHA) last = i + 1;
    return last;
}
// true: one of the column's rows from..to-1 holds something (what stands below the menu, and is not a part of it)
static inline bool mcColumnHolds(const unsigned char *col, int n, int from, int to) {
    if (from < 0) return false;
    for (int i = from; i < to && i < n; ++i)
        if (col[i] >= MC_WIDE_ALPHA) return true;
    return false;
}
// a part put into the list at a place (what stood there and after it moves on); false: a sliver, or no room
static inline bool mcInsert(McRects &q, int at, float u0, float v0, float u1, float v1, float kind) {
    if (!(q.n < MC_RECTS && u1 - u0 > 0.005f && v1 - v0 > 0.005f)) return false;
    memmove(q.rc[at + 1], q.rc[at], sizeof *q.rc * (size_t)(q.n - at));
    float *r = q.rc[at];
    r[0] = u0, r[1] = v0, r[2] = u1, r[3] = v1, r[4] = kind;
    ++q.n;
    return true;
}
// the band v0..v1 taken out of the near frame's and the far parts and of the parts on the glass (what they have
// above and below it stays), and added as one far part 0..UR wide. Windows and the moved parts are left as they
// are. A part on the glass keeps its place in the list - what is left of it below the band comes right after it,
// before the windows that lie over it. (Until v11.86 the parts on the glass kept the band's rows: a piece of the
// hint stood on the lance list's pane as well.)
// glass false: the parts on the glass keep the band's rows (fewer parts: mcHudRects). false: no band.
static inline bool mcWideOut(McRects &q, float v0, float v1, float UR, bool glass = true) {
    if (!(v1 > v0)) return false;
    const float band[4] = {-HUGE_VALF, v0, HUGE_VALF, v1};
    const int n0 = q.n;
    for (int i = 0; i < n0; ++i) {
        float *r = q.rc[i];
        if (r[4] != MC_NEAR && r[4] != MC_FAR) continue;
        const float u0 = r[0], u1 = r[2], bottom = r[3], kind = r[4];
        if (!mcMeet(band, u0, r[1], u1, bottom)) continue;
        r[3] = fmaxf(v0, r[1]); // (nothing above the band: a part without height, which is not shown)
        mcAdd(q, u0, v1, u1, bottom, kind);
    }
    for (int i = 0; glass && i < q.n; ++i) {
        float *r = q.rc[i];
        if (!(r[4] >= MC_GLASS && r[4] < MC_GLASS_OPAQUE && r[1] < v1)) continue;
        const float bottom = r[3];
        r[3] = fminf(bottom, fmaxf(v0, r[1]));            // (a part that ends above the band stays as it is)
        mcInsert(q, i + 1, r[0], v1, r[2], bottom, r[4]); // (the rest begins below the band: not met again)
    }
    mcAdd(q, 0, v0, UR, v1, MC_FAR);
    return true;
}
// the list's last part becomes its first (the others move on)
static inline void mcToFront(McRects &q) {
    float last[5];
    memcpy(last, q.rc[q.n - 1], sizeof last);
    memmove(q.rc[1], q.rc[0], sizeof *q.rc * (size_t)(q.n - 1));
    memcpy(q.rc[0], last, sizeof last);
}

// The band is shown in one piece while no window lies in its rows (the zoom window has its own cuts, and a
// window is opaque: the band would lie under or over it). A window elsewhere - the target's view in its corner -
// does not matter. (Until v11.86 any window kept the band cut up: with a target's view open, always.)
static inline bool mcWideFree(const McHud &h) {
    for (int i = 0; i < h.nCam; ++i)
        if (h.cam[i][1] < h.wide[1] && h.cam[i][3] > h.wide[0]) return false;
    return true;
}
// Where the runtime would not show all the parts, there are made fewer: first the cross-hair is left as it is
// (its own part costs up to four more), then the parts on the glass keep the band's rows (a piece of the hint
// stands on them as well - but nothing is missing). The band is the list's first part: what a runtime leaves out
// is the list's end, and that must not be the hint. (v11.87 had it last: with six parts on the glass it was the
// one left out.)
static inline void mcHudRectsStep(const McHud &h, McRects &q, bool wide, bool shrink, bool glass) {
    mcHudRectsWith(h, q, shrink);
    if (wide && mcWideOut(q, h.wide[0], h.wide[1], h.UR, glass)) mcToFront(q);
}
static inline void mcHudRects(const McHud &h, McRects &q, int shown = MC_SHOWN) {
    const bool wide = mcWideFree(h);
    mcHudRectsStep(h, q, wide, true, true);
    if (q.n > shown) mcHudRectsStep(h, q, wide, false, true);
    if (q.n > shown) mcHudRectsStep(h, q, wide, false, false);
}

// The list as it is shown with a glance of the game's taken out of the eyes (vr.cpp, vrApiHud): the far middle lies
// where the game's camera looks (mcAimed), what is read rather than aimed with stays ahead - so a far part that
// reaches out of the middle (mid; no glance: empty) is cut in up to five. band (v from..to): the hint's band is left
// whole and ahead. Never more than `room` parts: the runtime shows no more, and what was over fell off the list's
// end - the parts on the glass, the compass among them, gone for as long as a glance's remainder was left after a
// hit (recording of 2026-12-24). Where there are too many, parts are left whole and go with the glance, first the
// one that saves the most; then the smallest far parts are left out, then the others from the first on: those on the
// glass last. Returned: how many are left out.
static inline float mcArea(const float *r) { return (r[2] - r[0]) * (r[3] - r[1]); }
static inline bool mcAimed(float kind) { return kind >= MC_FAR_OPAQUE && kind < MC_GLASS; }
static inline void mcTurnedWith(const McRects &in, const float *mid, const float *band, unsigned whole, McRects &q) {
    q.n = 0;
    for (int i = 0; i < in.n; ++i) {
        const float *r = in.rc[i];
        if (r[4] != MC_FAR || (r[1] == band[0] && r[3] == band[1])) {
            mcAdd(q, r[0], r[1], r[2], r[3], r[4]);
        } else if (whole >> i & 1u) {
            mcAdd(q, r[0], r[1], r[2], r[3], MC_FAR_AIMED);
        } else { // (outside the middle: whole, and nothing of it is aimed)
            mcAddCut(q, mid, r[0], r[1], r[2], r[3], MC_FAR);
            mcAdd(q, fmaxf(r[0], mid[0]), fmaxf(r[1], mid[1]), fminf(r[2], mid[2]), fminf(r[3], mid[3]), MC_FAR_AIMED);
        }
    }
}
static inline int mcTurnedRects(const McRects &in, const float *mid, const float *band, int room, McRects &q) {
    unsigned whole = 0;
    mcTurnedWith(in, mid, band, whole, q);
    while (q.n > room) { // one part more left whole
        unsigned next = whole;
        int least = q.n;
        for (unsigned part = 1; part; part <<= 1) {
            mcTurnedWith(in, mid, band, whole | part, q);
            if (q.n < least) next = whole | part, least = q.n;
        }
        mcTurnedWith(in, mid, band, next, q);
        if (next == whole) break;
        whole = next;
    }
    int lost = 0;
    for (; q.n > room; ++lost) {
        int out = 0;
        for (int i = 1; i < q.n; ++i)
            if (q.rc[i][4] == MC_FAR && (q.rc[out][4] != MC_FAR || mcArea(q.rc[i]) < mcArea(q.rc[out]))) out = i;
        --q.n;
        for (int i = out; i < q.n; ++i) memcpy(q.rc[i], q.rc[i + 1], sizeof q.rc[i]);
    }
    return lost;
}

// ---- where a part on the glass lies (vr.cpp, mw5.cpp) ----
// Seen from the seat: degrees to the right and up from straight ahead, at the distance D. The runtime's axes:
// x right, y up, z back.

static const float MC_RAD = 0.01745329252f;

// the middle of the part (pos) and its turn towards the seat (q: x y z w)
static inline void mcGlassPose(float right, float up, float D, float *pos, float *q) {
    float a = right * MC_RAD, b = up * MC_RAD;
    pos[0] = D * sinf(a) * cosf(b), pos[1] = D * sinf(b), pos[2] = -D * cosf(a) * cosf(b);
    float sy = -sinf(0.5f * a), cy = cosf(0.5f * a), sx = sinf(0.5f * b), cx = cosf(0.5f * b); // about y, then about x
    q[0] = cy * sx, q[1] = sy * cx, q[2] = -sy * sx, q[3] = cy * cx;
}

// metres for one unit of u, for a part du wide in the HUD image shown width degrees wide
// An eye's picture on mw4hook's interface spans the headset's own view, which reaches further to one side than to
// the other (lo < 0 < hi: an axis' tangents). The mod's own way draws the wider side to both: a picture of `side`
// pixels there is as sharp as one of this many here. Even; never more than `side`, never less than half of it.
static inline unsigned mcEyeSide(unsigned side, float lo, float hi) {
    if (!(hi > lo)) return side; // no view told
    const float k = fmaxf((hi - lo) / (2 * fmaxf(-lo, hi)), 0.5f); // (at most 1: neither side is wider than the wider)
    return ((unsigned)((float)side * k + 1.5f)) & ~1u;
}
// The finer middle of an eye's view (inset.cpp). Whole: how many pixels the whole view has when a middle of *px
// pixels spans this share of it; even, 4096 at most (*px is made smaller then, and even).
static inline unsigned mcInsetWhole(unsigned *px, float share) {
    unsigned out = ((unsigned)((float)*px / share + 1.0f)) & ~1u;
    if (out > 4096) out = 4096, *px = ((unsigned)(4096 * share)) & ~1u;
    return out;
}
// At: the pixel of the whole the middle begins at on an axis from lo to hi (tangents, lo < 0 < hi): about the
// place straight ahead (tangent 0), and nowhere over the edge.
static inline unsigned mcInsetAt(float lo, float hi, unsigned px, unsigned whole) {
    if (!(hi > lo) || px >= whole) return 0;
    const float at = (float)whole * -lo / (hi - lo) - 0.5f * (float)px;
    const unsigned room = whole - px;
    return at <= 0 ? 0 : at >= (float)room ? room : (unsigned)(at + 0.5f);
}
// The middle made smaller while the graphics chip cannot keep up, and larger again after ([vr] inset_auto). The
// steps: a side of the middle's picture, parts of what is asked for. Fed with every frame: how long it took and how
// long the mod waited for the chip at its end, ms. Looked at a second at a time:
//   down: two seconds in a row over the wanted time by a tenth, and it was the chip that was waited for (twice over
//         by half: two steps)
//   up:   four seconds in a row with room - no wait for the chip at all, or the frame short enough for the next
//         step's pixels too. An attempt that has to be taken back within ten seconds doubles the time to the next.
enum { MC_INSET_STEPS = 4 };
static inline float mcInsetScale(int step) {
    static const float k[MC_INSET_STEPS] = {1.0f, 0.8f, 0.64f, 0.5f};
    return k[step < 0 ? 0 : step >= MC_INSET_STEPS ? MC_INSET_STEPS - 1 : step];
}
struct McInsetAuto {
    int step = 0;
    int last = MC_INSET_STEPS - 1;     // the smallest it may become
    float ms = 0, frames = 0, gpu = 0; // the second now running: its time, frames, waits
    int slow = 0, room = 0;            // seconds in a row
    float since = 1000;                // seconds since the last step up
    float hold = 0, pause = 5;         // no step up for so long; the next such time
};
// want: ms a frame. true: the step changed
static inline bool mcInsetPace(McInsetAuto &a, float ms, float gpu, float want) {
    if (!(ms > 0) || ms > 150 || !(want > 0)) return false; // (loading, a jerk: it tells nothing)
    a.ms += ms, a.gpu += gpu, a.frames += 1;
    if (a.ms < 1000) return false;
    const float t = a.ms / a.frames, w = a.gpu / a.frames, s = a.ms / 1000;
    a.ms = a.gpu = a.frames = 0;
    a.since += s, a.hold -= s;
    a.slow = t > 1.1f * want && w > 2 ? a.slow + 1 : 0;
    // (the next step's pixels cost at most as much as the whole frame grows with them)
    const float k0 = mcInsetScale(a.step), k1 = mcInsetScale(a.step - 1);
    a.room = w < 1.5f || t * (k1 * k1) / (k0 * k0) < want ? a.room + 1 : 0;
    if (a.slow >= 2 && a.step < a.last) {
        if (a.since < 10) a.pause = a.pause < 40 ? 2 * a.pause : 80, a.hold = a.pause;
        a.step += t > 1.5f * want && a.step < a.last - 1 ? 2 : 1;
        a.slow = a.room = 0;
        return true;
    }
    if (a.room >= 4 && a.step > 0 && a.hold <= 0) {
        if (a.since > 60) a.pause = 5;
        --a.step, a.since = 0, a.slow = a.room = 0;
        return true;
    }
    return false;
}
// the last step whose middle still has so many per cent of its lines (the first one always has)
static inline int mcInsetLast(int percent) {
    int n = MC_INSET_STEPS - 1;
    while (n > 0 && mcInsetScale(n) * 100 < (float)percent - 0.5f) --n;
    return n;
}
// A stick's throw as an aim's speed, -1 to 1 on each axis. Past the dead zone it counts from zero again.
// power 0: each axis for itself, squared. Above: the throw as a whole raised to that power, its direction kept - the
// higher, the finer near the middle.
static inline void mcStickAim(float x, float y, float dead, float power, float *ox, float *oy) {
    if (!(power > 0)) {
        auto one = [&](float v) {
            float a = fabsf(v);
            if (a <= dead) return 0.0f;
            a = (a - dead) / (1.0f - dead);
            return (v < 0 ? -1.0f : 1.0f) * a * a;
        };
        *ox = one(x), *oy = one(y);
        return;
    }
    const float r = sqrtf(x * x + y * y);
    *ox = *oy = 0;
    if (r <= dead) return;
    const float k = powf(fminf((r - dead) / (1.0f - dead), 1.0f), power) / r;
    *ox = x * k, *oy = y * k;
}
// One axis of a stick as one of the game's joystick's: the throw past the dead zone raised to power. It is at its end
// from full on: not every stick reaches 1, and a steep curve loses much there.
static inline float mcStickAxis(float v, float dead, float power, float full = 1) {
    const float a = fabsf(v);
    if (a <= dead) return 0;
    return (v < 0 ? -1.0f : 1.0f) * powf(fminf((a - dead) / (full - dead), 1.0f), power);
}
// What the game is told for it: it begins at start (the game has a dead zone of its own) and ends at most.
static inline float mcAxisSpan(float v, float start, float most) {
    if (v == 0) return 0;
    const float a = start + (most - start) * fminf(fabsf(v), 1.0f);
    return v < 0 ? -a : a;
}
// A throttle that stays where it was put, moved by a stick that springs back: y is the stick's throw (-1 to 1), rate
// how much of the way from standing to full speed it goes in a second at the full throw. It stops at zero, until the
// stick was let go: nobody walks backwards who wanted to stand.
struct McLever {
    float at = 0;        // -1 full astern, 1 full ahead
    bool stopped = false; // it came to zero under way: the stick is to be let go first
};
static inline float mcLeverStep(McLever &l, float y, float rate, float dt) {
    if (y == 0) l.stopped = false;
    if (l.stopped) return l.at;
    const float was = l.at;
    l.at = fmaxf(-1.0f, fminf(1.0f, was + y * rate * dt));
    if (was * l.at < 0) l.at = 0;
    if (l.at == 0 && was != 0) l.stopped = true;
    return l.at;
}
// The throttle as the game's joystick axis has it (measured, 2026-12-20, options.ini as it comes: bithrottlecenter 0.3):
// -1 full ahead, the mech stands around 0.3 to 0.5, 1 full astern.
static inline float mcThrottleAxis(float v) {
    if (v > 0) return 0.3f - 1.3f * fminf(v, 1.0f);
    return 0.5f + 0.5f * fminf(-v, 1.0f);
}
// A clock read from a fast counter, set by a slow exact one ([vr] fast_clock, fast.cpp). The counter's pace is measured
// against the clock over 50 ms and more; from then on the counter answers, for 2 ms at a time. Never backwards. Where
// the two part by more than half a millisecond the pace is measured anew, and after 20 times the counter is given up -
// 20 without a hundred good ones in a row between them: a thread put aside between the two readings looks the same.
struct McClock {
    unsigned long long firstT = 0, baseT = 0; // the counter where the pace's measuring began; as it was last set
    long long firstQ = 0, baseQ = 0, last = 0; // the clock at both; the last answer
    double pace = 0;                           // the clock's ticks for one of the counter's; 0: not known yet
    int state = 0, bad = 0, good = 0;          // 0: never set, 1: set, -1: given up
};
// false: the clock is to be asked, and mcClockSet told
static inline bool mcClockRead(McClock &c, unsigned long long t, long long freq, long long *q) {
    if (c.state != 1 || !(c.pace > 0) || t < c.baseT) return false;
    const double on = (double)(t - c.baseT) * c.pace;
    if (on * 500 > (double)freq) return false;
    const long long at = c.baseQ + (long long)on;
    if (at > c.last) c.last = at;
    *q = c.last;
    return true;
}
// the clock says q where the counter says t: what to answer
static inline long long mcClockSet(McClock &c, unsigned long long t, long long q, long long freq) {
    if (c.state < 0) return q > c.last ? c.last = q : c.last;
    bool anew = c.state == 0 || t <= c.baseT || q < c.baseQ;
    // (long not asked: the counter may have stood still meanwhile, that is no fault of its pace)
    if (!anew && c.pace > 0 && q - c.baseQ < freq / 10) {
        const double off = (double)(t - c.baseT) * c.pace - (double)(q - c.baseQ);
        anew = off * 2000 > (double)freq || off * -2000 > (double)freq;
        c.good = anew ? 0 : c.good + 1;
        if (c.good >= 100) c.bad = c.good = 0;
    } else if (!anew && c.pace > 0)
        anew = true;
    if (anew) {
        if (c.state == 1 && q - c.baseQ < freq / 10 && ++c.bad >= 20) c.state = -1;
        else c.state = 1;
        c.firstT = t, c.firstQ = q, c.pace = 0;
    } else if (q - c.firstQ >= freq / 20)
        c.pace = (double)(q - c.firstQ) / (double)(t - c.firstT);
    c.baseT = t, c.baseQ = q;
    return q > c.last ? c.last = q : c.last;
}
static inline float mcGlassScale(float width, float D, float du) { return 2 * D * tanf(0.5f * width * MC_RAD) / du; }

// where the pilot looks at the glass: from the head p along f (a unit vector) to the sphere of radius D about the
// seat (a head outside it: the nearest point of the line of sight)
static inline void mcGlassAim(const float *p, const float *f, float D, float *right, float *up) {
    float pf = mcDot3(p, f);
    float t = sqrtf(fmaxf(pf * pf - mcDot3(p, p) + D * D, 0.0f)) - pf;
    float x = p[0] + t * f[0], y = p[1] + t * f[1], z = p[2] + t * f[2];
    *right = atan2f(x, -z) / MC_RAD;
    *up = atan2f(y, sqrtf(x * x + z * z)) / MC_RAD;
}

// ---- the cockpit as seen from the seat: where its windows are (mw5.cpp) ----
// A grid of directions, 2 degrees a cell, 80 degrees to each side and 50 up and down: the nearest mesh in each
// (metres), 0 where the view is open. A cell stands for the direction of its lower left corner.

enum { MC_GW = 80, MC_GH = 50 };
static const float MC_GSTEP = 2.0f, MC_GAZ0 = -80.0f, MC_GEL0 = -50.0f;
struct McGrid {
    float d[MC_GW * MC_GH];
};

static inline void mcGridMark(McGrid &g, int c, int r, float d) {
    if (c < 0 || c >= MC_GW || r < 0 || r >= MC_GH) return;
    float &o = g.d[r * MC_GW + c];
    o = o > 0 ? fminf(o, d) : d;
}

// a point (metres right, up, ahead of the seat) in cells: across, up
static inline float mcGridX(const float *v) { return (atan2f(v[0], v[2]) / MC_RAD - MC_GAZ0) / MC_GSTEP; }
static inline float mcGridY(const float *v) {
    return (atan2f(v[1], sqrtf(v[0] * v[0] + v[2] * v[2])) / MC_RAD - MC_GEL0) / MC_GSTEP;
}
// which side of the line from a to b the point p lies on (0: on it)
static inline float mcGridSide(float ax, float ay, float bx, float by, float px, float py) {
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}

// a triangle of the mesh: the cells its corners lie in and those whose direction it covers. One reaching beside or
// behind the seat is left out.
static inline void mcGridTri(McGrid &g, const float *a, const float *b, const float *c) {
    if (!(a[2] > 0.05f && b[2] > 0.05f && c[2] > 0.05f)) return;
    float xa = mcGridX(a), ya = mcGridY(a), xb = mcGridX(b), yb = mcGridY(b), xc = mcGridX(c), yc = mcGridY(c);
    float d = (sqrtf(mcDot3(a, a)) + sqrtf(mcDot3(b, b)) + sqrtf(mcDot3(c, c))) / 3;
    mcGridMark(g, (int)floorf(xa), (int)floorf(ya), d);
    mcGridMark(g, (int)floorf(xb), (int)floorf(yb), d);
    mcGridMark(g, (int)floorf(xc), (int)floorf(yc), d);
    int cEnd = (int)floorf(fmaxf(xa, fmaxf(xb, xc))), rEnd = (int)floorf(fmaxf(ya, fmaxf(yb, yc)));
    for (int r = (int)ceilf(fminf(ya, fminf(yb, yc))); r <= rEnd; ++r)
        for (int cc = (int)ceilf(fminf(xa, fminf(xb, xc))); cc <= cEnd; ++cc) {
            float e0 = mcGridSide(xa, ya, xb, yb, (float)cc, (float)r),
                  e1 = mcGridSide(xb, yb, xc, yc, (float)cc, (float)r);
            float e2 = mcGridSide(xc, yc, xa, ya, (float)cc, (float)r);
            if (fminf(e0, fminf(e1, e2)) * fmaxf(e0, fmaxf(e1, e2)) >= 0)
                mcGridMark(g, cc, r, d); // on one side of all three
        }
}

// the cells a rectangle w x h degrees about right / up reaches into: c0 r0 c1 r1
static inline void mcGridCells(float right, float up, float w, float h, int *q) {
    q[0] = (int)floorf((right - 0.5f * w - MC_GAZ0) / MC_GSTEP),
    q[1] = (int)floorf((up - 0.5f * h - MC_GEL0) / MC_GSTEP);
    q[2] = (int)floorf((right + 0.5f * w - MC_GAZ0) / MC_GSTEP),
    q[3] = (int)floorf((up + 0.5f * h - MC_GEL0) / MC_GSTEP);
}

// the view is open all over that rectangle (and the grid covers it)
static inline bool mcGridFree(const McGrid &g, float right, float up, float w, float h) {
    int q[4];
    mcGridCells(right, up, w, h, q);
    if (q[0] < 0 || q[1] < 0 || q[2] >= MC_GW || q[3] >= MC_GH) return false;
    for (int r = q[1]; r <= q[3]; ++r)
        for (int c = q[0]; c <= q[2]; ++c)
            if (g.d[r * MC_GW + c] > 0) return false;
    return true;
}

// how far the mesh around that rectangle is (its window's frame): the mean over the cells in it and up to three
// cells around it that hold mesh; 0: none
static inline float mcGridRim(const McGrid &g, float right, float up, float w, float h) {
    int q[4], n = 0;
    mcGridCells(right, up, w, h, q);
    float sum = 0;
    for (int r = q[1] - 3; r <= q[3] + 3; ++r)
        for (int c = q[0] - 3; c <= q[2] + 3; ++c)
            if (c >= 0 && c < MC_GW && r >= 0 && r < MC_GH && g.d[r * MC_GW + c] > 0) sum += g.d[r * MC_GW + c], ++n;
    return n ? sum / n : 0;
}

// The open place for a part w x h degrees nearest to wantR / wantU, less than reach degrees from there, that keeps
// clear of the rectangles taken (right0 up0 right1 up1 each). false: there is none. (No place is about the grid's
// first row or column.)
static inline bool mcGridFit(const McGrid &g, float w, float h, float wantR, float wantU, float reach,
                             const float (*taken)[4], int nTaken, float *right, float *up) {
    bool found = false;
    float best = reach * reach;
    for (int r = 1; r != MC_GH; ++r)
        for (int c = 1; c != MC_GW; ++c) {
            float az = MC_GAZ0 + c * MC_GSTEP, el = MC_GEL0 + r * MC_GSTEP;
            float cost = (az - wantR) * (az - wantR) + (el - wantU) * (el - wantU);
            if (cost >= best || !mcGridFree(g, az, el, w, h)) continue;
            bool clear = true;
            for (int i = 0; i < nTaken; ++i)
                if (mcMeet(taken[i], az - 0.5f * w, el - 0.5f * h, az + 0.5f * w, el + 0.5f * h)) clear = false;
            if (!clear) continue;
            best = cost, found = true, *right = az, *up = el;
        }
    return found;
}

// ---- is the camera in the mech? ------------------------------------------------------------------------------------
// The game draws its cockpit only while the camera sits in the mech; seen from outside (the third-person view) it
// draws none, and ours must not be drawn either. But the game draws none as well while the pilot looks far to the
// side or back (its cockpit is then outside the picture), and there ours has to stay. So a frame counts against
// "inside" only while the head looks ahead, where the game's cockpit cannot be missed: some such frames in a row
// mean outside, one frame with the game's cockpit means inside again.
// A frame with a little of the cockpit (the pilot leans far forward, the seat is set near the window: most of the
// game's cockpit lies behind the eye) says nothing either way - counted as "none", it made ours flicker.
// Two frames in a row, no more: for as long ours is not drawn anyway where the game's cockpit is missed (mw5Draw
// waits for it for two frames). With five, ours came back for three frames over the picture seen from outside
// before it went for good - the switch to the outside view flickered.
// (Three triangles count as a little, not six as until v11.93: of the Marauder II's small cockpit five were left
// in some frames, and it was taken for the view from outside. Seen from outside there are none.)
enum { MC_COCKPIT_TRIS = 30, MC_NO_COCKPIT_TRIS = 3, MC_FEW_COCKPIT_TRIS = 3, MC_OUTSIDE_FRAMES = 2 };
struct McSeat {
    int misses;   // frames in a row, looking ahead, without the game's cockpit
    bool outside; // the camera is not in the mech
};
// The game handed its cockpit's shape, at the camera, to its renderer in this frame (sway.cpp): the camera sits in
// the mech, however little of the cockpit is in the picture - that counts as the whole cockpit. (Until v11.97 only
// with three triangles or more of it: the Raven's cockpit is a low dashboard, a look up leaves two triangles of it
// or none, and that was taken for the view from outside - ours went for as long as the pilot looked up.)
static inline int mcSeatTris(int tris, bool shape) {
    return shape && tris < MC_COCKPIT_TRIS ? (int)MC_COCKPIT_TRIS : tris;
}
// A draw of the game's cockpit, by its triangles: ten make one. A few do while its cockpit was seen in the frames
// before (expected), and any at all in a frame the game handed its cockpit's shape on in.
static inline bool mcCockpitDraw(int tris, bool expected, bool shape) {
    return tris >= (shape ? 1 : expected ? (int)MC_FEW_COCKPIT_TRIS : 10);
}
// once for every frame of a battle. tris: triangles of the game's cockpit in the frame; ahead: the head looks ahead
static inline void mcSeatStep(McSeat &s, int tris, bool ahead) {
    if (tris >= MC_COCKPIT_TRIS) {
        s.misses = 0, s.outside = false;
        return;
    }
    if (!ahead || tris >= MC_NO_COCKPIT_TRIS) return;
    if (s.misses < MC_OUTSIDE_FRAMES) ++s.misses;
    if (s.misses >= MC_OUTSIDE_FRAMES) s.outside = true;
}

// ---- a sheet over the whole HUD image ------------------------------------------------------------------------------
// The game lays a sheet over its whole picture, drawn with the HUD: a black one fades a scene in and out, a blue one
// lies behind the menu of a paused battle. Some points of the HUD image that are empty otherwise are read back; the
// one with the least alpha shows the sheet alone. Blue alone: the menu's - from its first trace, while it still
// fades in (told only once it was well there, the menu showed in the HUD's parts first and jumped). A black sheet
// hardly there yet is none: taken for a fade, it switched the HUD off for a moment. Black: every colour below a
// sixteenth of the alpha.
// The menu's sheet is blue only on some maps: it has the colour of the map's haze (grey-green in the jungle,
// orange on New Avalon - there the menu stood in the HUD's parts, taken apart, until v11.80). Any other colour
// is told as such, and is the menu's when Esc brought it (mcSheetIsMenu); without Esc it is something else - light
// amplification - and stays with the HUD as it is.
enum { MC_SHEET_NONE, MC_SHEET_FADE, MC_SHEET_MENU, MC_SHEET_COLOUR };
enum { MC_SHEET_MIN = 2, MC_SHEET_ALPHA = 16 };
// a: the point's alpha, r g b: its colour (all 0..255)
static inline int mcSheet(int a, int r, int g, int b) {
    if (a < MC_SHEET_MIN) return MC_SHEET_NONE;
    if (b * 16 > a && r * 4 <= b && g * 4 <= b) return MC_SHEET_MENU;
    bool coloured = r * 16 > a || g * 16 > a || b * 16 > a;
    if (coloured) return MC_SHEET_COLOUR;
    if (a < MC_SHEET_ALPHA) return MC_SHEET_NONE;
    return MC_SHEET_FADE;
}
// Is the sheet a paused battle's menu's? was: it was taken for one in the frame before. escOpens: at the last
// press of Esc no menu was up (it opens one; otherwise it closes one). escLately: that press is not long ago.
// A blue sheet is the menu's as ever. A coloured one: after an opening Esc, and from then on for as long as it
// lasts; after a closing Esc only while the menu's sheet fades out - what is there afterwards is not the menu's.
static inline bool mcSheetIsMenu(int kind, bool was, bool escOpens, bool escLately) {
    if (kind == MC_SHEET_MENU) return true;
    if (kind != MC_SHEET_COLOUR) return false;
    return escOpens ? was || escLately : was && escLately;
}

// ---- what a cockpit file and a cockpit's name may hold --------------------------------------------------------------
// A cockpit file may come from a stranger (somebody passes a converted cockpit on), and a cockpit's name comes from
// settings anybody can write: neither is trusted.

// The monitor a part named "SCREEN:<n>" is (digits: the text after the colon): n + 1, or 0 when it is none of the
// cockpit's - no number, a sign before it, or a number from `screens` on. (A number below zero read before the
// monitors' table.)
static inline int mcScreen(const char *digits, int screens) {
    int n = 0, len = 0;
    for (; len < 3 && digits[len] >= '0' && digits[len] <= '9'; ++len) n = n * 10 + (digits[len] - '0');
    if (len == 0) return 0;
    return n < screens ? n + 1 : 0;
}

// A cockpit's name as it goes between "mw4vr_cockpits\" and ".mwc": a file's name alone - nothing that leaves the
// folder (a separator, a drive's colon, two dots), nothing a file's name cannot hold, no control character, not
// empty and at most 63 letters.
static inline bool mcNameOk(const wchar_t *s) {
    int n = 0;
    wchar_t before = L' ';
    for (; s[n]; ++n) {
        wchar_t c = s[n];
        if (n >= 63 || c < 32 || c == L'\\' || c == L'/' || c == L':' || c == L'*' || c == L'?' || c == L'"' ||
            c == L'<' || c == L'>' || c == L'|')
            return false;
        if (c == L'.' && before == L'.') return false;
        before = c;
    }
    return n > 0;
}

// A part of a cockpit file by its header: the bytes it takes here (vertices of 32 bytes, indices of 4, two square
// pictures with their smaller copies - six bytes a pixel is above what those take), or 0 when it is not one this
// loader reads. The largest real cockpit has some 13,000 vertices in a part and pictures of 1024.
enum { MC_GROUP_VERTS = 500000, MC_GROUP_INDICES = 3000000, MC_GROUP_TEX = 4096 };
static inline unsigned mcGroupBytes(unsigned nv, unsigned ni, unsigned cs, unsigned es) {
    if (nv < 1 || nv > MC_GROUP_VERTS || ni < 3 || ni > MC_GROUP_INDICES || cs < 1 || cs > MC_GROUP_TEX ||
        es > MC_GROUP_TEX)
        return 0;
    return nv * 32 + ni * 4 + cs * cs * 6 + es * es * 6;
}

// ---------------------------------------------------------------------------------------------
// A battle's first pictures are held back until the world is complete (vr.cpp). mw4hook builds its own terrain
// and what it plants on it - grass, bushes, trees - while the battle already runs: for two or three seconds the
// game's old terrain was seen, bare, and then the rest came in. Until the complete world has been drawn
// MC_HOLD_SETTLE frames in a row the headset stays dark, then the picture comes up in MC_HOLD_FADE ms. A world
// that never says it is complete (a map without that terrain) is shown after MC_HOLD_MAX ms; one that is complete
// from the battle's first frame (back from the options' screen) is shown at once, without the fade.
enum { MC_HOLD_IDLE, MC_HOLD_DARK, MC_HOLD_FADING, MC_HOLD_SHOWN };
enum { MC_HOLD_SETTLE = 3 };
static const double MC_HOLD_MAX = 4000, MC_HOLD_FADE = 500;
struct McHold {
    int state;
    int n;     // the battle's frames so far (while dark)
    int ok;    // of them the last ones with the complete world, in a row
    double t0; // the state's begin (ms)
};
// one frame: is it a battle's, was the complete world drawn in it, the clock (ms). How dark the picture is to be:
// 1 wholly, 0 not at all
static inline float mcHoldStep(McHold &h, bool battle, bool complete, double now, double maxMs = MC_HOLD_MAX) {
    if (!battle) {
        h = {};
        return 0;
    }
    if (h.state == MC_HOLD_IDLE) h.state = MC_HOLD_DARK, h.n = 0, h.ok = 0, h.t0 = now;
    if (h.state == MC_HOLD_DARK) {
        ++h.n;
        h.ok = complete ? h.ok + 1 : 0;
        if (h.ok >= MC_HOLD_SETTLE) {
            h.state = h.n == h.ok ? MC_HOLD_SHOWN : MC_HOLD_FADING;
            h.t0 = now;
            return h.state == MC_HOLD_SHOWN ? 0.0f : 1.0f;
        }
        if (now - h.t0 >= maxMs) h.state = MC_HOLD_FADING, h.t0 = now;
        return 1;
    }
    if (h.state == MC_HOLD_FADING) {
        double a = 1 - (now - h.t0) / MC_HOLD_FADE;
        if (a > 0) return (float)a;
        h.state = MC_HOLD_SHOWN;
    }
    return 0;
}
// mw4hook's interface (api.cpp): "complete" as the renderer tells it is its terrain and what it plants there. The
// rest it adds to a map - models in place of the game's, water, what stands about - is made while the first
// pictures are drawn already, and the interface does not tell when that is over. The mod's own hooks on the
// renderer's device tell (hooks.cpp): every piece of geometry and every picture made there. No more is being
// loaded once nothing was made for MC_HOLD_QUIET ms. now, last: a clock of 32 bits (ms) that wraps; any: something
// was made at all. (Another thread may have made something since the frame read its clock: last is the later one
// then, and that is not "long ago".)
enum { MC_HOLD_QUIET = 300 };
static inline bool mcLoadQuiet(unsigned now, unsigned last, bool any) {
    return !any || (int)(now - last) >= (int)MC_HOLD_QUIET;
}
// How long the picture stays dark at most: while the renderer is still loading, MC_HOLD_LOADING ms (a picture
// that stays dark for ever is worse than one that is not whole); with nothing loading any more and the world still
// not said to be complete - a map without that terrain - MC_HOLD_MAX as on the mod's own way.
static const double MC_HOLD_LOADING = 20000;
static inline double mcHoldMax(bool quiet) { return quiet ? MC_HOLD_MAX : MC_HOLD_LOADING; }

// ---- the methods the mod has put a hook into, and what stood there before (base.cpp) ----
// One table of an object's methods: for each place the hook the mod put there, and the method it took the place of.
enum { MC_VT_SLOTS = 256 };
struct McVt {
    void **vt;
    void *o[MC_VT_SLOTS]; // what stood in the place as the hook went in (null: the mod has no hook there)
    void *h[MC_VT_SLOTS]; // the hook
};
// The object's own method at place idx of its table vt: what the mod's hook there took the place of - or, with no
// hook of the mod's in the place now, what stands there. t: the n tables the mod has hooks in.
// A table the mod knows nothing of may be a copy the runtime made of one, with the mod's hook in it: that hook's
// own original then. Told by the hook standing in the place, and by nothing less: the tables of other kinds of
// object have other methods at the same number. (With mw4hook's interface and the menus in depth the device has
// hooks and the context has none; place 44 is CreateDeferredContext1 in the one and RSSetViewports in the other.
// Asked for the context's RSSetViewports, the device's method was given: none of the mod's own passes had its
// viewport - the cockpit's mask and the cross-hair's own image were not drawn.)
static inline void *mcOrigOf(const McVt *t, long n, void *const *vt, int idx) {
    void *const now = vt[idx];
    for (long i = 0; i < n; ++i)
        if (t[i].vt == vt) return t[i].o[idx] && t[i].h[idx] == now ? t[i].o[idx] : now;
    for (long i = 0; i < n; ++i)
        if (t[i].o[idx] && t[i].h[idx] == now) return t[i].o[idx];
    return now;
}

// ---- the video of both eyes (rec.cpp) ----
// Which picture of a video of fps pictures a second the time t belongs to (seconds since the video began); a time
// before its beginning: none, -1
static inline long long mcRecTick(double t, double fps) { return t < 0 ? -1 : (long long)floor(t * fps); }

// v turned by the quaternion q (x y z w, of length 1); out must not be v
static inline void mcQuatTurn(const float *q, const float *v, float *out) {
    const float tx = 2 * (q[1] * v[2] - q[2] * v[1]), ty = 2 * (q[2] * v[0] - q[0] * v[2]);
    const float tz = 2 * (q[0] * v[1] - q[1] * v[0]);
    out[0] = v[0] + q[3] * tx + (q[1] * tz - q[2] * ty);
    out[1] = v[1] + q[3] * ty + (q[2] * tx - q[0] * tz);
    out[2] = v[2] + q[3] * tz + (q[0] * ty - q[1] * tx);
}

// Where the tangent t lies in a picture that spans the tangents a .. b: -1 at a, 1 at b
static inline float mcTanPlace(float t, float a, float b) { return (2 * t - (a + b)) / (b - a); }

// A point p of the headset's space as an eye sees it: the eye stands at pos, turned by q (x y z w; it looks along
// its own -z), and its picture spans the tangents tn: left, right, up, down (left and down are negative). out: the
// point's place in the picture times its distance (x to the right, y up, each -1 .. 1 between the picture's edges),
// and that distance ahead of the eye (not positive: the point is behind it).
static inline void mcEyeClip(const float *p, const float *pos, const float *q, const float *tn, float *out) {
    const float d[3] = {p[0] - pos[0], p[1] - pos[1], p[2] - pos[2]}, back[4] = {-q[0], -q[1], -q[2], q[3]};
    float v[3];
    mcQuatTurn(back, d, v);
    out[2] = -v[2];
    out[0] = (2 * v[0] - (tn[1] + tn[0]) * out[2]) / (tn[1] - tn[0]);
    out[1] = (2 * v[1] - (tn[2] + tn[3]) * out[2]) / (tn[2] - tn[3]);
}

// Where a ray meets a screen: from p along -z of the turn q (x y z w; a controller's aim), onto a screen w x h about at,
// turned by sq (it is seen from its +z). uv: the place on it, 0 .. 1 from the left and from the top, beyond that beside
// it. false: the ray does not go there.
static inline bool mcRayScreen(const float *p, const float *q, const float *at, const float *sq, float w, float h,
                               float *uv) {
    const float ahead[3] = {0, 0, -1}, from[3] = {p[0] - at[0], p[1] - at[1], p[2] - at[2]};
    const float back[4] = {-sq[0], -sq[1], -sq[2], sq[3]};
    float d[3], o[3], v[3];
    mcQuatTurn(q, ahead, d), mcQuatTurn(back, d, v), mcQuatTurn(back, from, o);
    if (!(o[2] > 0.01f) || !(v[2] < -0.05f) || !(w > 0) || !(h > 0)) return false;
    const float t = -o[2] / v[2];
    uv[0] = 0.5f + (o[0] + t * v[0]) / w, uv[1] = 0.5f - (o[1] + t * v[1]) / h;
    return true;
}
// A menu's pointer led by a controller's ray and by a stick. The ray's place is calmed (a hand is never still); the
// stick takes the pointer over until the ray has moved on by MC_POINT_BACK; and while the trigger is pulled the pointer
// stays, so the pull does not move it off what is to be pressed - moved on by MC_POINT_DRAG it is dragged.
struct McPoint {
    bool have = false, stick = false, held = false, drag = false;
    float ray[2] = {}, from[2] = {}; // the calmed place; where the stick or the trigger took over
};
static const float MC_POINT_BACK = 0.04f, MC_POINT_DRAG = 0.03f;
// hit: the ray's place this frame (null: none), at: the pointer, moved here; true: the ray leads it
static inline bool mcPointStep(McPoint &s, const float *hit, bool stick, bool pull, float *at) {
    if (!hit) {
        s.have = s.held = s.drag = false; // (whether the stick has it stays)
        return false;
    }
    auto far_ = [&](float d) {
        const float x = s.ray[0] - s.from[0], y = s.ray[1] - s.from[1];
        return x * x + y * y > d * d;
    };
    if (!s.have) {
        s.have = true, s.ray[0] = hit[0], s.ray[1] = hit[1];
        if (s.stick) s.from[0] = hit[0], s.from[1] = hit[1];
    } else {
        const float x = hit[0] - s.ray[0], y = hit[1] - s.ray[1];
        const float k = fminf(fmaxf(sqrtf(x * x + y * y) / 0.03f, 0.15f), 1.0f);
        s.ray[0] += k * x, s.ray[1] += k * y;
    }
    if (stick) s.stick = true, s.from[0] = s.ray[0], s.from[1] = s.ray[1];
    if (s.stick) {
        if (!far_(MC_POINT_BACK)) return false;
        s.stick = false;
    }
    if (pull && !s.held) s.drag = false, s.from[0] = s.ray[0], s.from[1] = s.ray[1];
    s.held = pull;
    if (pull && !s.drag) {
        if (!far_(MC_POINT_DRAG)) return true;
        s.drag = true;
    }
    at[0] = fminf(fmaxf(s.ray[0], 0.0f), 0.999f), at[1] = fminf(fmaxf(s.ray[1], 0.0f), 0.999f);
    return true;
}

// ---- frame pacing (vr.cpp) ----
// How many of the headset's display periods a frame stood: the time between its display time and the next
// submitted frame's, in periods (rounded; the runtime's times jitter by a little). 0: no time between them.
static inline int mcPaceStand(long long dt, long long period) {
    if (period <= 0 || dt <= 0) return 0;
    return (int)((dt + period / 2) / period);
}
// Half rate, when the next frame may be ended (in ticks of any clock): two periods after the last one, less the
// mod's own work between the wait and xrEndFrame (own: the last frame's; at most half a period counted). A runtime
// that streams its frames (Virtual Desktop) does not keep the app to its display's periods by xrWaitFrame - its
// display times follow the frames as they come - so the mod keeps the time itself.
static inline long long mcPaceDue(long long lastEnd, long long period, long long own) {
    if (own < 0) own = 0;
    if (own > period / 2) own = period / 2;
    return lastEnd + 2 * period - own;
}
// Half rate: while the game cannot bring a frame every display period, the runtime shows its frames one,
// sometimes two periods - unevenly, and the world jerks as the mech turns. At half rate every frame stands two
// periods exactly. It begins when a second had MC_PACE_LATE or more late frames - more than MC_PACE_LATE_AT
// periods after the frame before (the times jitter by a little); it ends when the game's work has stayed under
// MC_PACE_FAST of a period for MC_PACE_BACK_MS (a margin, so it does not go back and forth).
static const int MC_PACE_LATE = 3;
static const double MC_PACE_LATE_AT = 1.25, MC_PACE_FAST = 0.8, MC_PACE_BACK_MS = 2000;
struct McPace {
    bool half;     // the frames go at half rate
    double winMs;  // the window's time so far (full rate)
    int late;      // late frames in the window (full rate)
    double fastMs; // how long the game's frames have taken under MC_PACE_FAST of a period (half rate)
};
// One submitted frame: gapMs, the time since the frame before was submitted; workMs, the game's and the mod's
// work for this frame (the waits not counted); periodMs, the display period. Returns whether the next frame goes
// at half rate.
static inline bool mcPaceStep(McPace &p, double gapMs, double workMs, double periodMs) {
    if (periodMs <= 0 || gapMs < 0) return p.half;
    if (!p.half) {
        p.winMs += gapMs;
        if (gapMs > MC_PACE_LATE_AT * periodMs) ++p.late;
        if (p.winMs >= 1000) {
            if (p.late >= MC_PACE_LATE) p.half = true, p.fastMs = 0;
            p.winMs = 0, p.late = 0;
        }
    } else {
        p.fastMs = workMs < MC_PACE_FAST * periodMs ? p.fastMs + gapMs : 0;
        if (p.fastMs >= MC_PACE_BACK_MS) p.half = false, p.winMs = 0, p.late = 0;
    }
    return p.half;
}

// ---- the world turned on between two of the game's frames (vr.cpp) ----
// A rotation matrix (3x3, row-major, on column vectors) as a quaternion x y z w
static inline void mcQuatFromM(const float *m, float *q) {
    float tr = m[0] + m[4] + m[8];
    if (tr > 0) {
        float s = sqrtf(tr + 1) * 2;
        q[0] = (m[7] - m[5]) / s, q[1] = (m[2] - m[6]) / s, q[2] = (m[3] - m[1]) / s, q[3] = 0.25f * s;
    } else if (m[0] > m[4] && m[0] > m[8]) {
        float s = sqrtf(1 + m[0] - m[4] - m[8]) * 2;
        q[0] = 0.25f * s, q[1] = (m[1] + m[3]) / s, q[2] = (m[2] + m[6]) / s, q[3] = (m[7] - m[5]) / s;
    } else if (m[4] > m[8]) {
        float s = sqrtf(1 + m[4] - m[0] - m[8]) * 2;
        q[0] = (m[1] + m[3]) / s, q[1] = 0.25f * s, q[2] = (m[5] + m[7]) / s, q[3] = (m[2] - m[6]) / s;
    } else {
        float s = sqrtf(1 + m[8] - m[0] - m[4]) * 2;
        q[0] = (m[2] + m[6]) / s, q[1] = (m[5] + m[7]) / s, q[2] = 0.25f * s, q[3] = (m[3] - m[1]) / s;
    }
    float l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (l > 1e-6f)
        q[0] /= l, q[1] /= l, q[2] /= l, q[3] /= l;
    else
        q[0] = q[1] = q[2] = 0, q[3] = 1;
}
// The turn of the game's camera from the frame with the matrix Be to the one with Bn (3x4, camera -> world), as
// the quaternion a picture drawn at Be is turned by to lie where the world is at Bn - in the runtime's view axes
// (x right, y up, z back). A: the view's axes in the camera's own coordinates (3x3, an axis per column).
static inline void mcTurnQuat(const float *Bn, const float *Be, const float *A, float *q) {
    float Dl[9], T1[9], Dx[9];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) Dl[i * 3 + j] = Bn[i] * Be[j] + Bn[4 + i] * Be[4 + j] + Bn[8 + i] * Be[8 + j];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) T1[i * 3 + j] = A[i] * Dl[j] + A[3 + i] * Dl[3 + j] + A[6 + i] * Dl[6 + j];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            float v = T1[i * 3] * A[j] + T1[i * 3 + 1] * A[3 + j] + T1[i * 3 + 2] * A[6 + j];
            Dx[i * 3 + j] = ((i == 2) != (j == 2)) ? -v : v; // z forward -> z back
        }
    mcQuatFromM(Dx, q);
}
// The same turn f times as far (f = 0.5: half of it, 2: twice, below 0: back)
static inline void mcQuatPow(const float *q, float f, float *out) {
    float s = q[3] < 0 ? -1.0f : 1.0f; // the short way round
    float v = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
    if (v < 1e-9f) {
        out[0] = out[1] = out[2] = 0, out[3] = 1;
        return;
    }
    float half = atan2f(v, s * q[3]) * f, k = s * sinf(half) / v;
    out[0] = q[0] * k, out[1] = q[1] * k, out[2] = q[2] * k, out[3] = cosf(half);
}
// How far the world is turned on for a picture shown aheadMs after the time its frame stands for: in parts of
// the turn between the last two frames, dtMs apart. 0 where the game's rate tells nothing (a hitch, a pause);
// at most MC_TURN_MAX frames on and MC_TURN_BACK back.
static const double MC_TURN_DT_MIN = 2, MC_TURN_DT_MAX = 100;
static const float MC_TURN_MAX = 2.0f, MC_TURN_BACK = -0.5f;
static inline float mcTurnFactor(double dtMs, double aheadMs) {
    if (!(dtMs >= MC_TURN_DT_MIN && dtMs <= MC_TURN_DT_MAX)) return 0;
    double f = aheadMs / dtMs;
    return f > MC_TURN_MAX ? MC_TURN_MAX : f < MC_TURN_BACK ? MC_TURN_BACK : (float)f;
}
// A turn as a vector: its axis, as long as its angle in degrees (the short way round). Small turns add up as
// their vectors do - how far a picture shown lies from where the world was is reckoned so (vr.cpp, turnJudge).
static inline void mcQuatRotVec(const float *q, float *v) {
    float s = q[3] < 0 ? -1.0f : 1.0f;
    float l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
    if (l < 1e-9f) {
        v[0] = v[1] = v[2] = 0;
        return;
    }
    float k = s * 2 * atan2f(l, s * q[3]) * 57.29578f / l;
    v[0] = q[0] * k, v[1] = q[1] * k, v[2] = q[2] * k;
}
// The way of the game's camera from the frame with the matrix Be to the one with Bn (3x4, camera -> world; the
// fourth column the camera's place), in the view axes of Bn as the runtime has them (x right, y up, z back) and
// in the world's units. A: the view's axes in the camera's own coordinates (3x3, an axis per column).
static inline void mcCamWay(const float *Bn, const float *Be, const float *A, float *out) {
    const float dw[3] = {Bn[3] - Be[3], Bn[7] - Be[7], Bn[11] - Be[11]};
    float loc[3];
    for (int i = 0; i < 3; ++i) loc[i] = Bn[i] * dw[0] + Bn[4 + i] * dw[1] + Bn[8 + i] * dw[2];
    for (int k = 0; k < 3; ++k) out[k] = A[k] * loc[0] + A[3 + k] * loc[1] + A[6 + k] * loc[2];
    out[2] = -out[2];
}
// Where a sound is, in bytes, ms after it was at `from`, at perSec bytes a second (sound.cpp: a sound that plays on
// without a device). At the start of a sample (align bytes). A sound that does not loop ends: then 0.
static inline uint32_t mcSoundAt(uint32_t from, double ms, uint32_t perSec, uint32_t size, uint32_t align, bool loop,
                                 bool *ended) {
    *ended = false;
    if (!size || !align) return 0;
    const double at = from + ms * perSec / 1000;
    if (!loop && at >= size) {
        *ended = true;
        return 0;
    }
    const uint32_t p = (uint32_t)fmod(at, size);
    return p - p % align;
}

// ---- what a setting costs (cost.cpp: the measuring run) ----
// The place of a key's value in an ini file's text: its line begins with "key=" (blanks around the key are the
// file's own business). false: there is no such line
static inline bool mcIniFind(const std::string &text, const std::string &key, size_t *from, size_t *to) {
    for (size_t at = 0;;) {
        const size_t end = text.find('\n', at);
        const std::string line = text.substr(at, end == std::string::npos ? end : end - at);
        const size_t eq = line.find('=');
        if (eq != std::string::npos) { // (so there is something in the line, and a value may be missing only behind it)
            const size_t a = line.find_first_not_of(" \t");
            if (line.compare(a, key.size(), key) == 0 && line.find_first_not_of(" \t", a + key.size()) == eq) {
                const size_t first = line.find_first_not_of(" \t\r", eq + 1), last = line.find_last_not_of(" \t\r");
                *from = at + (first == std::string::npos ? eq + 1 : first);
                *to = at + last + 1;
                return true;
            }
        }
        if (end == std::string::npos) return false;
        at = end + 1;
    }
}
// The settings of `list` ("key=value key=value") put into the text. from: each one's value is the one it has in that
// text, not the list's. false: a key is missing in one of them (the text is then as it was)
static inline bool mcIniApply(std::string &text, const char *list, const std::string *from = nullptr) {
    std::string out = text;
    const std::string l = list;
    for (size_t at = 0; at < l.size();) {
        const size_t end = l.find(' ', at);
        const std::string item = l.substr(at, end == std::string::npos ? end : end - at);
        const size_t eq = item.find('=');
        if (eq == std::string::npos) return false;
        const std::string key = item.substr(0, eq);
        std::string value = item.substr(eq + 1);
        size_t a, b;
        if (from) {
            if (!mcIniFind(*from, key, &a, &b)) return false;
            value = from->substr(a, b - a);
        }
        if (!mcIniFind(out, key, &a, &b)) return false;
        out.replace(a, b - a, value);
        at += item.size() + 1;
    }
    text = out;
    return true;
}
// The settings of `list` with the values the text has: "key=value key=value". "": one of them is missing
static inline std::string mcIniValues(const std::string &text, const char *list) {
    std::string out;
    const std::string l = list;
    for (size_t at = 0; at < l.size();) {
        const std::string key = l.substr(at, l.find('=', at) - at);
        size_t a, b;
        if (!mcIniFind(text, key, &a, &b)) return "";
        out += (at ? " " : "") + key + "=" + text.substr(a, b - a);
        const size_t end = l.find(' ', at);
        at = end == std::string::npos ? l.size() : end + 1;
    }
    return out;
}
// Does the text have the settings of `list`? As numbers: 1 is 1.0
static inline bool mcIniSame(const std::string &text, const char *list) {
    const std::string l = list, have = mcIniValues(text, list);
    size_t a{}, b{};
    for (;;) {
        a = l.find('=', a), b = have.find('=', b);
        if (a == std::string::npos || b == std::string::npos) return a == b;
        if (strtod(l.c_str() + ++a, nullptr) != strtod(have.c_str() + ++b, nullptr)) return false;
    }
}

// ---- the quality's steps (quality.cpp) ----
// By what each setting costs (docs/PERFORMANCE.md): what costs next to nothing - shadows, bloom, the waves - is in
// none of them. Every step names the same settings.
struct McQuality {
    const char *name, *set;
};
enum { MC_QUALITIES = 4 };
static const McQuality MC_QUALITY[MC_QUALITIES] = {
    {"Max", "ssgi=1 water_reflection=1.0 water_reflection_scale=1.0 ssao=1 clutter=1 clutter_density=1.0"},
    {"High", "ssgi=0 water_reflection=1.0 water_reflection_scale=0.5 ssao=1 clutter=1 clutter_density=1.0"},
    {"Medium", "ssgi=0 water_reflection=1.0 water_reflection_scale=0.5 ssao=0 clutter=1 clutter_density=0.5"},
    {"Low", "ssgi=0 water_reflection=0 water_reflection_scale=0.5 ssao=0 clutter=0 clutter_density=0.5"},
};
// A headset of its own ([quality] steps=quest in mw4vr.ini): there all of the above is off for good, and what counts is
// the size of the eyes' pictures (inset.cpp) - these are settings of mw4vr.ini. The dearer steps let the middle become
// smaller only at a lower rate, or not at all: who chooses them wants them.
static const McQuality MC_QUALITY_QUEST[MC_QUALITIES] = {
    {"Max", "inset_wide=650 inset_height=1120 inset_auto=0"},
    {"High", "inset_wide=500 inset_height=960 inset_auto=30"},
    {"Medium", "inset_wide=500 inset_height=800 inset_auto=36"},
    {"Low", "inset_wide=400 inset_height=640 inset_auto=36"},
};
// the step the text's settings are; MC_QUALITIES: none of them, the player's own
static inline int mcQualityOf(const std::string &text, const McQuality *steps = MC_QUALITY) {
    int q = 0;
    while (q < MC_QUALITIES && !mcIniSame(text, steps[q].set)) ++q;
    return q;
}
// the step after q: Max, High, Medium, Low, the player's own if there are any, Max
static inline int mcQualityNext(int q, bool own) { return (q + 1) % (own ? MC_QUALITIES + 1 : MC_QUALITIES); }

// ---- the benchmark (cost.cpp): each step twice, there and back, so that a battle that grows heavier counts for none ----
static const int MC_BENCH[] = {0, 1, 2, 3, 3, 2, 1, 0};
enum { MC_BENCHES = sizeof MC_BENCH / sizeof MC_BENCH[0] };
// The frames a second a step has to reach: half the headset's rate - the pictures between are the mod's or the
// runtime's - and 15 per cent more, for a battle heavier than the one measured. Without a headset (0): 60.
// wanted ([quality] fps): this many, whatever the headset's rate is; 0: as above
static inline float mcBenchTarget(float hz, int wanted = 0) {
    if (wanted > 0) return (float)wanted;
    return hz > 0 ? hz * 0.575f : 60;
}
// The first step that reaches the target. Where none does, the first that is as good as the fastest one, less 5 per
// cent: with the processor as the limit all are equally fast, and a lower quality would be given away for nothing.
static inline int mcBenchPick(const float *fps, float target) {
    const float most = *std::max_element(fps, fps + MC_QUALITIES) * 0.95f;
    int q = 0;
    while (fps[q] < target && fps[q] < most) ++q;
    return q;
}

// The mean of the middle four fifths: a single jerk (a file read, a mech that falls) does not count. 0: no values
static inline float mcMiddleMean(std::vector<float> v) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    const size_t cut = v.size() / 10;
    double sum = 0;
    for (size_t i = cut; i < v.size() - cut; ++i) sum += v[i];
    return (float)(sum / (double)(v.size() - 2 * cut));
}
