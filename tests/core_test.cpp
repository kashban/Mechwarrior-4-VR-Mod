// Tests of mod/src/core.h (the mod's arithmetic), a console program: exit code 0 when all pass.
//   tests\core_test.bat [folder holding core.h]
#include "core.h"
#include <cstdio>
#include <cstring>
#include <limits>

static int g_fail, g_checks;
static const char *g_test = "";
static void check(bool ok, const char *what, int line) {
    ++g_checks;
    if (!ok) ++g_fail, printf("FAIL %s, line %d: %s\n", g_test, line, what);
}
#define CHECK(c) check((c), #c, __LINE__)
static bool nearly(float a, float b, float eps = 1e-4f) { return fabsf(a - b) <= eps; }
#define NEAR(a, b) CHECK(nearly((a), (b)))

// ---------------------------------------------------------------- matrices
static void testMul34() {
    g_test = "mul34";
    const float a[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, b[12] = {2, 0, 1, 3, 1, 3, 0, -2, 0, 1, 2, 5};
    const float want[12] = {4, 9, 7, 18, 16, 25, 19, 46, 28, 41, 31, 74};
    float o[13];
    o[12] = -77; // nothing is written past the twelve
    mcMul34(a, b, o);
    for (int i = 0; i < 12; ++i) CHECK(o[i] == want[i]);
    CHECK(o[12] == -77);
    const float id[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    mcMul34(a, id, o);
    CHECK(memcmp(o, a, 48) == 0);
    mcMul34(id, b, o);
    CHECK(memcmp(o, b, 48) == 0);
}

static void testViewAxis() {
    g_test = "viewAxis";
    const float m[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, A[9] = {1, 2, 3, 4, 5, 6, 7, 8, 10};
    float v[3];
    mcViewAxis(m, A, 1, v);
    CHECK(v[0] == 36 && v[1] == 96 && v[2] == 156);
    const float x[3] = {1, 2, 3}, y[3] = {4, -5, 6};
    CHECK(mcDot3(x, y) == 12);
}

// ---------------------------------------------------------------- frustum
// the view's axes in the element's own coordinates: right = x, up = z, forward = y
static const float kA[9] = {1, 0, 0, 0, 0, 1, 0, 1, 0};

// the game's six planes for an element at pb looking along fb, the sides left as zeros
static void gamePlanes(float *pl, const float *fb, const float *pb, float farD, float nearD) {
    memset(pl, 0, 24 * sizeof(float));
    for (int i = 0; i < 3; ++i) pl[i] = fb[i], pl[4 + i] = -fb[i];
    pl[3] = mcDot3(fb, pb) + farD;
    pl[7] = -mcDot3(fb, pb) - nearD;
}
static const float kY[3] = {0, 1, 0};
static bool inside(const float *pl, const float *x) { return mcDot3(pl, x) <= pl[3]; }
static void at(const float *p, const float *f, float df, const float *s, float ds, float *x) {
    for (int i = 0; i < 3; ++i) x[i] = p[i] + f[i] * df + s[i] * ds;
}

static void testFrustum() {
    g_test = "frustum";
    // the mech: its view (the element's y) along 1 2 2, at 10 20 30
    const float t3 = 1.0f / 3, base[12] = {2 * t3, t3, 2 * t3, 10, t3, 2 * t3, -2 * t3, 20, -2 * t3, 2 * t3, t3, 30};
    const float pb[3] = {10, 20, 30}, fb[3] = {t3, 2 * t3, 2 * t3};
    // the head: turned so that forward is world x, right is world -y, up stays z; at 11 22 33
    const float out[12] = {0, 1, 0, 11, -1, 0, 0, 22, 0, 0, 1, 33};
    const float p[3] = {11, 22, 33}, f[3] = {1, 0, 0}, r[3] = {0, -1, 0}, u[3] = {0, 0, 1};
    float pl[24];
    gamePlanes(pl, fb, pb, 1000, 0.2f);
    McFrustum fr;
    memset(&fr, 0xee, sizeof fr);
    CHECK(mcFrustumPlanes(pl, base, out, kA, 1.2063f, &fr));
    NEAR(fr.d0, 1), NEAR(fr.d1, -1), CHECK(nearly(fr.farD, 1000, 1e-3f)), CHECK(nearly(fr.nearD, 0.2f, 1e-3f));
    CHECK(fr.t == 1.6f); // the game's narrower tangent is widened
    const float *n = fr.planes;
    for (int k = 0; k < 6; ++k) NEAR(mcDot3(n + 4 * k, n + 4 * k), 1);    // unit normals
    for (int k = 2; k < 6; ++k) NEAR(mcDot3(n + 4 * k, p), n[4 * k + 3]); // the sides pass through the eye
    float x[3];
    const float zero[3] = {0, 0, 0};
    // far and near: along the head's view from the eye, the near plane at half the game's distance
    at(p, f, 999.5f, zero, 0, x), CHECK(inside(n, x));
    at(p, f, 1000.5f, zero, 0, x), CHECK(!inside(n, x));
    at(p, f, 0.11f, zero, 0, x), CHECK(inside(n + 4, x));
    at(p, f, 0.09f, zero, 0, x), CHECK(!inside(n + 4, x));
    // the sides in the order right, left, bottom, top: 10 ahead the frustum is 16 wide to each side
    const float *side[4] = {r, r, u, u};
    const float sg[4] = {1, -1, -1, 1};
    for (int k = 0; k < 4; ++k) {
        at(p, f, 10, side[k], sg[k] * 15.9f, x);
        for (int j = 0; j < 6; ++j) CHECK(inside(n + 4 * j, x));
        at(p, f, 10, side[k], sg[k] * 16.1f, x);
        for (int j = 0; j < 6; ++j) CHECK(inside(n + 4 * j, x) == (j != 2 + k));
    }
}

static void testFrustumSameView() {
    g_test = "frustum same view";
    // the head looks where the mech looks: far and near keep their normals
    const float t3 = 1.0f / 3, base[12] = {2 * t3, t3, 2 * t3, 10, t3, 2 * t3, -2 * t3, 20, -2 * t3, 2 * t3, t3, 30};
    const float pb[3] = {10, 20, 30}, fb[3] = {t3, 2 * t3, 2 * t3};
    float pl[24];
    gamePlanes(pl, fb, pb, 800, 0.04f);
    McFrustum fr;
    CHECK(mcFrustumPlanes(pl, base, base, kA, 2, &fr));
    for (int i = 0; i < 3; ++i) CHECK(fr.planes[i] == fb[i] && fr.planes[4 + i] == -fb[i]);
    CHECK(nearly(fr.planes[3], pl[3], 1e-3f) && nearly(fr.planes[7], pl[7], 1e-3f));
}

static void testFrustumTangent() {
    g_test = "frustum tangent";
    const float id[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, origin[3] = {0, 0, 0};
    float pl[24];
    gamePlanes(pl, kY, origin, 500, 0.2f);
    McFrustum fr;
    const float give[] = {3.0f, -3.0f, 1.6f, 0.5f, 19.5f, 20.0f, 25.0f, std::numeric_limits<float>::quiet_NaN()};
    const float want[] = {3.0f, 3.0f, 1.6f, 1.6f, 19.5f, 1.6f, 1.6f, 1.6f};
    for (int i = 0; i < 8; ++i) {
        CHECK(mcFrustumPlanes(pl, id, id, kA, give[i], &fr));
        CHECK(fr.t == want[i]);
    }
    // a tangent of 3: at 10 ahead, 30 to the right
    mcFrustumPlanes(pl, id, id, kA, 3.0f, &fr);
    const float in[3] = {29.9f, 10, 0}, outp[3] = {30.1f, 10, 0};
    CHECK(inside(fr.planes + 8, in) && !inside(fr.planes + 8, outp));
}

static void testFrustumNear() {
    g_test = "frustum near";
    const float id[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, origin[3] = {0, 0, 0};
    float pl[24];
    McFrustum fr;
    // a near plane closer than 5 cm stays; at 5 cm exactly too
    const float give[] = {0.2f, 0.04f, 0.05f, 1.0f}, want[] = {-0.1f, -0.04f, -0.05f, -0.5f};
    for (int i = 0; i < 4; ++i) {
        gamePlanes(pl, kY, origin, 500, give[i]);
        CHECK(mcFrustumPlanes(pl, id, id, kA, 2, &fr));
        CHECK(fr.planes[7] == want[i]);
        CHECK(fr.planes[3] == 500 && fr.nearD == give[i] && fr.farD == 500);
        CHECK(fr.planes[0] == 0 && fr.planes[1] == 1 && fr.planes[2] == 0 && fr.planes[4] == 0 && fr.planes[5] == -1 &&
              fr.planes[6] == 0);
    }
}

static void testFrustumLayout() {
    g_test = "frustum layout";
    const float id[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, origin[3] = {0, 0, 0};
    float pl[24], sw[24];
    McFrustum fr;
    gamePlanes(pl, kY, origin, 500, 0.2f);
    memcpy(sw, pl, sizeof sw); // far and near the other way round: not the layout known
    memcpy(sw, pl + 4, 16), memcpy(sw + 4, pl, 16);
    CHECK(!mcFrustumPlanes(sw, id, id, kA, 2, &fr));
    NEAR(fr.d0, -1), NEAR(fr.d1, 1);
    // each plane has to lie within about 11 degrees of the view
    memcpy(sw, pl, sizeof sw), sw[1] = 0.98f;
    CHECK(!mcFrustumPlanes(sw, id, id, kA, 2, &fr));
    sw[1] = 0.99f;
    CHECK(mcFrustumPlanes(sw, id, id, kA, 2, &fr));
    memcpy(sw, pl, sizeof sw), sw[5] = -0.98f;
    CHECK(!mcFrustumPlanes(sw, id, id, kA, 2, &fr));
    sw[5] = -0.99f;
    CHECK(mcFrustumPlanes(sw, id, id, kA, 2, &fr));
    memcpy(sw, pl, sizeof sw), sw[5] = 1; // both along the view
    CHECK(!mcFrustumPlanes(sw, id, id, kA, 2, &fr));
    memcpy(sw, pl, sizeof sw), sw[1] = -1; // both against it
    CHECK(!mcFrustumPlanes(sw, id, id, kA, 2, &fr));
}

// ---------------------------------------------------------------- wide HUD
static void testWide() {
    g_test = "wide";
    CHECK(mcWideFactor(1.0f) == 1.0f && mcWideFactor(1.02f) == 1.02f && mcWideFactor(1.3f) == 1.3f);
    CHECK(mcWideFactor(1.31f) == 1.0f && mcWideFactor(0.99f) == 1.0f && mcWideFactor(-2.0f) == 1.0f &&
          mcWideFactor(5.0f) == 1.0f);
    CHECK(mcWideFactor(std::numeric_limits<float>::quiet_NaN()) == 1.0f);
    CHECK(mcWideWidth(2000, 1.0f) == 2000 && mcWideWidth(2001, 1.0005f) == 2001 && mcWideWidth(2000, 1.001f) == 2000);
    CHECK(mcWideWidth(2000, 1.02f) == 2040); // already a multiple of 8
    CHECK(mcWideWidth(1001, 1.08f) == 1088); // 1081 up to the next
    CHECK(mcWideWidth(100, 1.044f) == 104);  // 104.4 rounds down first
    CHECK(mcWideWidth(100, 1.046f) == 112);  // 104.6 rounds up first
    CHECK(mcWideWidth(1000, 1.002f) == 1008);
}

// ---------------------------------------------------------------- rectangles
static bool same(const McRects &q, const float (*want)[5], int n) {
    if (q.n != n) {
        printf("   %d rectangles, wanted %d\n", q.n, n);
        for (int i = 0; i < q.n && i < MC_RECTS; ++i)
            printf("   got %.4f %.4f %.4f %.4f kind %g\n", q.rc[i][0], q.rc[i][1], q.rc[i][2], q.rc[i][3], q.rc[i][4]);
        return false;
    }
    for (int i = 0; i < n; ++i)
        for (int k = 0; k < 5; ++k)
            if (!nearly(q.rc[i][k], want[i][k], 1e-5f)) {
                printf("   rectangle %d: %.4f %.4f %.4f %.4f kind %g, wanted %.4f %.4f %.4f %.4f kind %g\n", i,
                       q.rc[i][0], q.rc[i][1], q.rc[i][2], q.rc[i][3], q.rc[i][4], want[i][0], want[i][1], want[i][2],
                       want[i][3], want[i][4]);
                return false;
            }
    return true;
}

static void testAdd() {
    g_test = "add";
    McRects q = {};
    mcAdd(q, 0.1f, 0.2f, 0.3f, 0.4f, 3);
    mcAdd(q, 0, 0, 0.004f, 1, 1); // too narrow
    mcAdd(q, 0, 0, 1, 0.004f, 1); // too low
    mcAdd(q, 0, 0, 0.005f, 1, 1); // at the limit: still out
    mcAdd(q, 0, 0, 1, 0.005f, 1);
    mcAdd(q, 0, 0, 0.006f, 0.006f, 2);
    mcAdd(q, 0.5f, 0.5f, 0.4f, 0.9f, 1); // inside out
    const float want[][5] = {{0.1f, 0.2f, 0.3f, 0.4f, 3}, {0, 0, 0.006f, 0.006f, 2}};
    CHECK(same(q, want, 2));
    struct {
        McRects q;
        float guard[5];
    } s = {};
    for (int i = 0; i < MC_RECTS + 3; ++i) mcAdd(s.q, 0, 0, 1, 1, (float)i);
    CHECK(s.q.n == MC_RECTS && s.q.rc[MC_RECTS - 1][4] == MC_RECTS - 1);
    for (int k = 0; k < 5; ++k) CHECK(s.guard[k] == 0); // nothing written past the list
}

static void testMeet() {
    g_test = "meet";
    const float c[4] = {0.2f, 0.3f, 0.6f, 0.7f};
    CHECK(mcMeet(c, 0.5f, 0.6f, 0.9f, 0.9f) && mcMeet(c, 0, 0, 0.3f, 0.4f) && mcMeet(c, 0.3f, 0.4f, 0.4f, 0.5f) &&
          mcMeet(c, 0, 0, 1, 1));
    CHECK(!mcMeet(c, 0.6f, 0.3f, 0.9f, 0.7f)); // touching on each side is not meeting
    CHECK(!mcMeet(c, 0, 0.3f, 0.2f, 0.7f));
    CHECK(!mcMeet(c, 0.2f, 0.7f, 0.6f, 0.9f));
    CHECK(!mcMeet(c, 0.2f, 0, 0.6f, 0.3f));
    CHECK(mcMeet(c, 0.59f, 0.3f, 0.9f, 0.7f) && mcMeet(c, 0, 0.3f, 0.21f, 0.7f) && mcMeet(c, 0.2f, 0.69f, 0.6f, 0.9f) &&
          mcMeet(c, 0.2f, 0, 0.6f, 0.31f));
}

static void testAddCut() {
    g_test = "addCut";
    McRects q = {};
    const float c[4] = {0.4f, 0.3f, 0.6f, 0.5f};
    mcAddCut(q, nullptr, 0, 0, 1, 1, 1);
    mcAddCut(q, c, 0.7f, 0, 1, 1, 0); // apart: whole
    const float whole[][5] = {{0, 0, 1, 1, 1}, {0.7f, 0, 1, 1, 0}};
    CHECK(same(q, whole, 2));
    q.n = 0;
    mcAddCut(q, c, 0.1f, 0.1f, 0.9f, 0.8f, 2); // the cut inside: above, below, left, right
    const float ring[][5] = {{0.1f, 0.1f, 0.9f, 0.3f, 2},
                             {0.1f, 0.5f, 0.9f, 0.8f, 2},
                             {0.1f, 0.3f, 0.4f, 0.5f, 2},
                             {0.6f, 0.3f, 0.9f, 0.5f, 2}};
    CHECK(same(q, ring, 4));
    q.n = 0;
    mcAddCut(q, c, 0.5f, 0.4f, 0.9f, 0.8f, 1); // the cut over the top left corner: below and right only
    const float corner[][5] = {{0.5f, 0.5f, 0.9f, 0.8f, 1}, {0.6f, 0.4f, 0.9f, 0.5f, 1}};
    CHECK(same(q, corner, 2));
    q.n = 0;
    mcAddCut(q, c, 0.1f, 0.1f, 0.5f, 0.4f, 1); // over the bottom right corner: above and left only
    const float corner2[][5] = {{0.1f, 0.1f, 0.5f, 0.3f, 1}, {0.1f, 0.3f, 0.4f, 0.4f, 1}};
    CHECK(same(q, corner2, 2));
    q.n = 0;
    mcAddCut(q, c, 0.45f, 0.35f, 0.55f, 0.45f, 1); // all of it covered
    CHECK(q.n == 0);
}

static void testMoveOut() {
    g_test = "moveOut";
    McRects q = {};
    mcAdd(q, 0.2f, 0.1f, 0.8f, 0.9f, MC_FAR);
    mcAdd(q, 0, 0, 1, 0.1f, MC_NEAR);          // not far: stays, though it meets
    mcAdd(q, 0.85f, 0.1f, 1, 0.9f, MC_FAR);    // far, apart: stays
    mcAdd(q, 0.3f, 0.2f, 0.9f, 0.45f, MC_FAR); // far, met at its bottom left
    const float c[4] = {0.4f, 0.05f, 0.6f, 0.5f};
    mcMoveOut(q, c, MC_FAR_UP);
    const float want[][5] = {
        {0.2f, 0.1f, 0.8f, 0.1f, MC_FAR}, // nothing left above (a sliver, kept in place)
        {0, 0, 1, 0.1f, MC_NEAR},          {0.85f, 0.1f, 1, 0.9f, MC_FAR},    {0.3f, 0.2f, 0.9f, 0.2f, MC_FAR},
        {0.2f, 0.5f, 0.8f, 0.9f, MC_FAR},  {0.2f, 0.1f, 0.4f, 0.5f, MC_FAR},  {0.6f, 0.1f, 0.8f, 0.5f, MC_FAR},
        {0.3f, 0.2f, 0.4f, 0.45f, MC_FAR}, {0.6f, 0.2f, 0.9f, 0.45f, MC_FAR}, {0.4f, 0.05f, 0.6f, 0.5f, MC_FAR_UP}};
    CHECK(same(q, want, 10));
    // what lies behind the list's end is not part of it
    q.n = 0;
    mcAdd(q, 0, 0, 1, 0.1f, MC_NEAR);
    const float stale[5] = {0.2f, 0.1f, 0.8f, 0.9f, MC_FAR};
    memcpy(q.rc[1], stale, sizeof stale);
    mcMoveOut(q, c, MC_FAR_UP);
    const float two[][5] = {{0, 0, 1, 0.1f, MC_NEAR}, {0.4f, 0.05f, 0.6f, 0.5f, MC_FAR_UP}};
    CHECK(same(q, two, 2));
    q.n = 0;
    mcAdd(q, 0.2f, 0.1f, 0.8f, 0.9f, MC_FAR);
    const float in[4] = {0.4f, 0.3f, 0.6f, 0.5f};
    mcMoveOut(q, in, MC_FAR_UP);
    const float ring[][5] = {{0.2f, 0.1f, 0.8f, 0.3f, MC_FAR},
                             {0.2f, 0.5f, 0.8f, 0.9f, MC_FAR},
                             {0.2f, 0.3f, 0.4f, 0.5f, MC_FAR},
                             {0.6f, 0.3f, 0.8f, 0.5f, MC_FAR},
                             {0.4f, 0.3f, 0.6f, 0.5f, MC_FAR_UP}};
    CHECK(same(q, ring, 5));
}

// where a point of the HUD's plane lies in an eye's picture
static void testMark() {
    g_test = "mark";
    const float tan[4] = {-1.5f, 0.5f, 0.8f, -1.2f}; // left, right, up, down
    float c[4];
    const float mid[3] = {-0.5f * 4, -0.2f * 4, -4}; // the view's middle, 4 m ahead
    CHECK(mcMarkPoint(mid, tan, c));
    NEAR(c[0], 0), NEAR(c[1], 0), NEAR(c[2], 2), NEAR(c[3], 4);
    const float corner[3] = {0.5f * 4, 0.8f * 4, -4}, other[3] = {-1.5f * 2, -1.2f * 2, -2};
    CHECK(mcMarkPoint(corner, tan, c)); // right, up
    NEAR(c[0], 4), NEAR(c[1], 4);
    CHECK(mcMarkPoint(other, tan, c)); // left, down
    NEAR(c[0], -2), NEAR(c[1], -2), NEAR(c[2], 1), NEAR(c[3], 2);
    const float ahead[3] = {0, 0, -1}; // (straight ahead is not the middle of a view wider to one side)
    CHECK(mcMarkPoint(ahead, tan, c));
    NEAR(c[0], 0.5f), NEAR(c[1], 0.2f);
    const float behind[3] = {1, 0, 2}; // (behind the eye: told by w, for the rasterizer)
    CHECK(mcMarkPoint(behind, tan, c));
    NEAR(c[0], 0), NEAR(c[1], -0.4f), NEAR(c[2], -1), NEAR(c[3], -2);
    // no view: false, and nothing written
    c[0] = c[1] = c[2] = c[3] = 9;
    const float flat[4] = {0.5f, 0.5f, 0.8f, -1.2f}, low[4] = {-1.5f, 0.5f, -1.2f, -1.2f};
    CHECK(!mcMarkPoint(ahead, flat, c) && !mcMarkPoint(ahead, low, c));
    CHECK(c[0] == 9 && c[1] == 9 && c[2] == 9 && c[3] == 9);
    const float narrow[4] = {-0.25f, 0.25f, 0.5f, 0.25f}; // (a view less than a tangent of 1 wide and high)
    const float up[3] = {0.25f, 0.5f, -1};
    CHECK(mcMarkPoint(up, narrow, c));
    NEAR(c[0], 1), NEAR(c[1], 1);

    // the pixel a ray meets: for an eye turned by 30 degrees about the upright axis and 10 about its own across,
    // away from the reference - the ray to a known pixel's place leads back to that pixel
    const float s1 = 0.5f, c1 = 0.8660254f, s2 = 0.1736482f, c2 = 0.9848078f;
    const float R[9] = {c1, s1 * s2, s1 * c2, 0, c2, -s2, -s1, c1 * s2, c1 * c2}, o[3] = {0.3f, -0.2f, 0.7f};
    const float D = 50, W = 120, H = 100, w = 4266, h = 3200;
    float rows[12];
    for (float &r : rows) r = 9;
    mcMarkRows(R, o, D, W, H, w, h, rows);
    CHECK(rows[3] == 0 && rows[7] == 0 && rows[11] == 0);
    const float px[4][2] = {{2133, 1600}, {100, 3000}, {3000, 250}, {1000, 1000}};
    for (const auto &q : px) {
        const float to[3] = {W * (q[0] / w - 0.5f) - o[0], H * (0.5f - q[1] / h) - o[1], -D - o[2]};
        float d[3]; // in the eye's axes, of any length
        for (int i = 0; i < 3; ++i) d[i] = 0.1f * (R[i] * to[0] + R[3 + i] * to[1] + R[6 + i] * to[2]);
        const float n = mcDot3(rows + 8, d);
        CHECK(n < 0);
        CHECK(nearly(mcDot3(rows, d) / n, q[0], 0.02f) && nearly(mcDot3(rows + 4, d) / n, q[1], 0.02f));
    }
}

static void testSpans() {
    g_test = "spans";
    float iv[MC_SPANS + 1][2] = {};
    int n = 0;
    const float T = 0.12f;
    const float a[4] = {0.7f, 0, 1.0f, 0.1f}, b[4] = {0.1f, 0.05f, 0.3f, 0.5f}, c[4] = {0.4f, 0, 0.6f, 0.2f};
    const float below[4] = {0, 0.12f, 0.2f, 0.5f}, justIn[4] = {0.4f, 0.119f, 0.5f, 0.5f},
                flat[4] = {0.2f, 0, 0.2f, 0.1f}, low[4] = {0.2f, 0.1f, 0.3f, 0.1f};
    const float unset[4] = {0, 0, 0, 0}, sameStart[4] = {0.4f, 0, 0.45f, 0.1f};
    mcTopSpan(iv, n, a, T), mcTopSpan(iv, n, below, T), mcTopSpan(iv, n, b, T), mcTopSpan(iv, n, flat, T),
        mcTopSpan(iv, n, low, T);
    mcTopSpan(iv, n, unset, T), mcTopSpan(iv, n, c, T);
    CHECK(n == 3);
    CHECK(iv[0][0] == 0.1f && iv[0][1] == 0.3f && iv[1][0] == 0.4f && iv[1][1] == 0.6f && iv[2][0] == 0.7f &&
          iv[2][1] == 1.0f);
    mcTopSpan(iv, n, sameStart, T); // the same start: behind the one there
    CHECK(n == 4 && iv[1][1] == 0.6f && iv[2][0] == 0.4f && iv[2][1] == 0.45f && iv[3][0] == 0.7f && iv[3][1] == 1.0f);
    mcTopSpan(iv, n, justIn, T);
    CHECK(n == 5 && iv[3][0] == 0.4f && iv[3][1] == 0.5f);
    const float first[4] = {0.05f, 0, 0.08f, 0.1f};
    mcTopSpan(iv, n, first, T); // before all
    CHECK(n == 6 && iv[0][0] == 0.05f && iv[0][1] == 0.08f && iv[1][0] == 0.1f && iv[5][1] == 1.0f);
    for (int i = 0; i < 5; ++i) mcTopSpan(iv, n, a, T);
    CHECK(n == MC_SPANS && iv[MC_SPANS][0] == 0 && iv[MC_SPANS][1] == 0); // full: no more, nothing written past it
}

static void testLeftAlt() {
    g_test = "leftAlt";
    // (a fifth number behind each: not part of the rectangle)
    const float a[5] = {0, 0, 0.24f, 0.43f, 9}, right[5] = {0.25f, 0, 0.5f, 0.6f, 9},
                edge[5] = {0.249f, 0, 0.5f, 0.6f, 9};
    const float unset[5] = {0, 0, 0, 0, 9}, flat[5] = {0, 0.5f, 0.2f, 0.5f, 9}, thin[5] = {0.1f, 0, 0.1f, 0.9f, 9};
    CHECK(mcLeftAlt(a, 0.25f, 0) == 0.43f);
    CHECK(mcLeftAlt(a, 0.25f, 0.5f) == 0.5f); // another reached further already
    CHECK(mcLeftAlt(a, 0.25f, 0.43f) == 0.43f);
    CHECK(mcLeftAlt(right, 0.25f, 0.1f) == 0.1f); // begins at the column's edge: not in it
    CHECK(mcLeftAlt(edge, 0.25f, 0.1f) == 0.6f);
    CHECK(mcLeftAlt(unset, 0.25f, 0.1f) == 0.1f && mcLeftAlt(flat, 0.25f, 0.1f) == 0.1f &&
          mcLeftAlt(thin, 0.25f, 0.1f) == 0.1f);
}

// ---------------------------------------------------------------- the HUD's parts
static McHud hud() {
    McHud h = {};
    h.T = 0.12f, h.B = 0.78f, h.L = 0.25f, h.R = 0.72f, h.UR = 1.02f;
    h.margin = 0.02f;
    h.twist[0] = 0.42f, h.twist[1] = 0.585f, h.twist[2] = 0.58f, h.twist[3] = 0.665f;
    h.twistDv = -0.045f;
    // what a frame before left behind the lists' ends: a window about the middle, a span of the top strip
    const float stale[4] = {0.4f, 0.3f, 0.6f, 0.5f};
    for (int i = 0; i < MC_CAMS; ++i) memcpy(h.cam[i], stale, sizeof stale);
    for (int i = 0; i < MC_SPANS; ++i) h.span[i][0] = 0.4f, h.span[i][1] = 0.6f;
    for (int i = 0; i < MC_GLASSES; ++i) memcpy(h.glass[i], stale, sizeof stale);
    return h;
}
static void setCam(McHud &h, float u0, float v0, float u1, float v1) {
    float *c = h.cam[h.nCam++];
    c[0] = u0, c[1] = v0, c[2] = u1, c[3] = v1;
}

static void testHudPlain() {
    g_test = "hud plain";
    McHud h = hud();
    McRects q;
    q.n = 7; // whatever was there is gone
    mcHudRects(h, q);
    const float want[][5] = {{0.25f, 0.12f, 0.72f, 0.78f, MC_FAR},
                             {0, 0, 1.02f, 0.12f, MC_NEAR},
                             {0, 0.78f, 1.02f, 1, MC_NEAR},
                             {0, 0.12f, 0.25f, 0.78f, MC_NEAR},
                             {0.72f, 0.12f, 1.02f, 0.78f, MC_NEAR}};
    CHECK(same(q, want, 5));
    const float stale[4] = {0.80f, 0.60f, 0.98f, 0.76f}; // a window at the side behind the list's end
    memcpy(h.cam[0], stale, sizeof stale);
    mcHudRects(h, q);
    CHECK(same(q, want, 5));
}

static bool isRect(const float *r, float u0, float v0, float u1, float v1, float kind) {
    return nearly(r[0], u0) && nearly(r[1], v0) && nearly(r[2], u1) && nearly(r[3], v1) && r[4] == kind;
}

static void testHudCross() {
    g_test = "HUD cross-hair";
    CHECK(MC_FAR_SMALL == 6 && MC_SHOWN == 15);
    McHud h = {};
    McRects q;
    h.T = 0.12f, h.B = 0.77f, h.L = 0.25f, h.R = 0.72f, h.UR = 1;
    const float cr[4] = {0.39f, 0.415f, 0.61f, 0.585f};
    memcpy(h.cross, cr, sizeof cr);
    mcHudRects(h, q); // the middle around it (above, below, left, right), the near frame, then the cross-hair
    CHECK(q.n == 9);
    CHECK(isRect(q.rc[0], 0.25f, 0.12f, 0.72f, 0.415f, MC_FAR));
    for (int i = 1; i <= 4; ++i) CHECK(q.rc[i][4] == MC_NEAR);
    CHECK(isRect(q.rc[5], 0.25f, 0.585f, 0.72f, 0.77f, MC_FAR));
    CHECK(isRect(q.rc[6], 0.25f, 0.415f, 0.39f, 0.585f, MC_FAR));
    CHECK(isRect(q.rc[7], 0.61f, 0.415f, 0.72f, 0.585f, MC_FAR));
    CHECK(isRect(q.rc[8], 0.39f, 0.415f, 0.61f, 0.585f, MC_FAR_SMALL));
    McRects w;
    mcHudRectsWith(h, w, false); // not wanted
    CHECK(w.n == 5);
    for (int i = 0; i < w.n; ++i) CHECK(w.rc[i][4] != MC_FAR_SMALL);
    h.cross[2] = h.cross[0]; // no width, no height: none
    mcHudRects(h, q);
    CHECK(q.n == 5);
    h.cross[0] = 0.6f, h.cross[2] = 0.5f; // its right edge left of its left one
    mcHudRects(h, q);
    CHECK(q.n == 5);
    memcpy(h.cross, cr, sizeof cr);
    h.cross[3] = h.cross[1];
    mcHudRects(h, q);
    CHECK(q.n == 5);
    memcpy(h.cross, cr, sizeof cr);
    h.nCam = 1; // a zoom window open: the cross-hair is in it, as it is
    h.cam[0][0] = 0.4f, h.cam[0][1] = 0.4f, h.cam[0][2] = 0.6f, h.cam[0][3] = 0.6f;
    mcHudRects(h, q);
    for (int i = 0; i < q.n; ++i) CHECK(q.rc[i][4] != MC_FAR_SMALL);
    h.nCam = 0;
    // with monitors: cut out of the far parts, after the torso mark (that one keeps its place)
    h.screens = true;
    h.twist[0] = 0.42f, h.twist[1] = 0.585f, h.twist[2] = 0.58f, h.twist[3] = 0.665f, h.twistDv = -0.045f;
    mcHudRects(h, q);
    int small = 0, up = 0;
    float area = 0;
    for (int i = 0; i < q.n; ++i) {
        const float *r = q.rc[i];
        small += r[4] == MC_FAR_SMALL, up += r[4] == MC_FAR_UP;
        area += (r[2] - r[0]) * (r[3] - r[1]);
        if (r[4] == MC_FAR) CHECK(!mcMeet(cr, r[0], r[1], r[2], r[3]) && !mcMeet(h.twist, r[0], r[1], r[2], r[3]));
    }
    CHECK(small == 1 && up == 1 && q.rc[q.n - 1][4] == MC_FAR_SMALL);
    CHECK(nearly(area, 0.77f, 1e-3f)); // all of the picture above the bottom strip, each piece once
    // more parts than the runtime shows: the cross-hair stays in the middle
    h.nGlass = 8;
    for (int g = 0; g < 8; ++g)
        h.glass[g][0] = 0.1f * g, h.glass[g][1] = 0.8f, h.glass[g][2] = 0.1f * g + 0.08f, h.glass[g][3] = 0.9f;
    mcHudRects(h, q);
    CHECK(q.n == 14);
    for (int i = 0; i < q.n; ++i) CHECK(q.rc[i][4] != MC_FAR_SMALL);
    mcHudRectsWith(h, w, true);
    CHECK(w.n == 17);
    mcHudRects(h, q, 17); // a runtime that shows that many: the cross-hair is its own part
    small = 0;
    for (int i = 0; i < q.n; ++i) small += q.rc[i][4] == MC_FAR_SMALL;
    CHECK(q.n == 17 && small == 1);
    mcHudRects(h, q, 16);
    CHECK(q.n == 14);
    h.nGlass = 7; // one too many
    mcHudRects(h, q);
    CHECK(q.n == 13);
    h.nGlass = 6; // just as many as it shows: small
    mcHudRects(h, q);
    CHECK(q.n == 15 && q.rc[8][4] == MC_FAR_SMALL);
}

// the list is these parts, in this order
static bool sameRects(const McRects &q, const float (*want)[5], int n) {
    bool same = q.n == n;
    for (int i = 0; same && i < n; ++i)
        for (int k = 0; k < 5; ++k) same = same && nearly(q.rc[i][k], want[i][k], 1e-5f);
    return same;
}
// A glance taken out of the eyes: the far middle is cut out of the far parts - within the layers there are
static void testHudTurned() {
    g_test = "hud turned";
    const float none[4] = {0, 0, 0, 0}, mid[4] = {0.25f, 0.12f, 0.72f, 0.78f}, noBand[2] = {-1, -1};
    const float parts[][5] = {
        {0, 0, 0.5f, 0.12f, MC_FAR},          // the top strip: not in the middle
        {0, 0.12f, 1, 0.5f, MC_FAR},          // right across: left, middle, right
        {0.25f, 0.5f, 0.9f, 0.9f, MC_FAR},    // reaches out below and to the right
        {0.4f, 0.6f, 0.6f, 0.7f, MC_FAR_UP},  // the torso mark
        {0.3f, 0.02f, 0.7f, 0.1f, MC_GLASS},  // the compass, on the glass
        {0.3f, 0.8f, 0.4f, 0.98f, MC_GLASS + 1},
    };
    McRects in, q;
    in.n = 0;
    for (const auto &p : parts) mcAdd(in, p[0], p[1], p[2], p[3], p[4]);
    // (behind the lists' ends: small far parts of a frame before)
    for (int i = 6; i < MC_RECTS; ++i)
        in.rc[i][0] = 0.8f, in.rc[i][1] = 0.02f, in.rc[i][2] = 0.81f, in.rc[i][3] = 0.03f, in.rc[i][4] = MC_FAR;
    memcpy(q.rc, in.rc, sizeof q.rc);
    CHECK(mcTurnedRects(in, none, noBand, 6, q) == 0 && sameRects(q, parts, 6)); // no glance: as it was
    // room for all the pieces
    const float all[][5] = {
        {0, 0, 0.5f, 0.12f, MC_FAR},
        {0, 0.12f, 0.25f, 0.5f, MC_FAR},
        {0.72f, 0.12f, 1, 0.5f, MC_FAR},
        {0.25f, 0.12f, 0.72f, 0.5f, MC_FAR_AIMED},
        {0.25f, 0.78f, 0.9f, 0.9f, MC_FAR},
        {0.72f, 0.5f, 0.9f, 0.78f, MC_FAR},
        {0.25f, 0.5f, 0.72f, 0.78f, MC_FAR_AIMED},
        {0.4f, 0.6f, 0.6f, 0.7f, MC_FAR_UP},
        {0.3f, 0.02f, 0.7f, 0.1f, MC_GLASS},
        {0.3f, 0.8f, 0.4f, 0.98f, MC_GLASS + 1},
    };
    CHECK(mcTurnedRects(in, mid, noBand, 10, q) == 0 && sameRects(q, all, 10));
    // one too many: a part is left whole and goes with the glance
    float one[8][5];
    memcpy(one, parts, 2 * sizeof one[0]);
    one[1][4] = MC_FAR_AIMED;
    memcpy(one[2], all[4], 6 * sizeof one[0]);
    CHECK(mcTurnedRects(in, mid, noBand, 9, q) == 0 && sameRects(q, one, 8));
    CHECK(mcTurnedRects(in, mid, noBand, 8, q) == 0 && sameRects(q, one, 8));
    float two[6][5]; // both
    memcpy(two, parts, sizeof two);
    two[1][4] = two[2][4] = MC_FAR_AIMED;
    CHECK(mcTurnedRects(in, mid, noBand, 7, q) == 0 && sameRects(q, two, 6));
    CHECK(mcTurnedRects(in, mid, noBand, 6, q) == 0 && sameRects(q, two, 6));
    // still too many: the far part goes, then the others from the first on; the glass keeps its place longest
    CHECK(mcTurnedRects(in, mid, noBand, 5, q) == 1 && sameRects(q, two + 1, 5));
    CHECK(memcmp(q.rc[5], two[5], sizeof two[5]) == 0); // (nothing behind the list is moved)
    CHECK(mcTurnedRects(in, mid, noBand, 2, q) == 4 && sameRects(q, two + 4, 2));
    CHECK(mcTurnedRects(in, mid, noBand, 0, q) == 6 && q.n == 0);
    // without a glance: the smallest far part first
    float left[4][5]; // (the top strip, then the one below the middle)
    memcpy(left[0], parts[1], sizeof parts[0]);
    memcpy(left[1], parts[3], 3 * sizeof parts[0]);
    memcpy(q.rc, in.rc, sizeof q.rc);
    CHECK(mcTurnedRects(in, none, noBand, 4, q) == 2 && sameRects(q, left, 4));
    McRects big;
    big.n = 0;
    mcAdd(big, 0, 0.1f, 0.1f, 0.4f, MC_FAR);    // 0.03: narrow, but not the smallest
    mcAdd(big, 0.2f, 0.1f, 0.4f, 0.2f, MC_FAR); // 0.02
    mcAdd(big, 0.5f, 0.1f, 1, 0.15f, MC_FAR);   // 0.025: flat
    CHECK(mcTurnedRects(big, none, noBand, 2, q) == 1 && nearly(q.rc[0][2], 0.1f, 1e-6f) && nearly(q.rc[1][2], 1, 1e-6f));
    CHECK(mcTurnedRects(big, none, noBand, 1, q) == 2 && nearly(q.rc[0][2], 0.1f, 1e-6f));
    big.n = 0; // two of a size: the first of them
    mcAdd(big, 0, 0, 0.25f, 0.25f, MC_FAR);
    mcAdd(big, 0.5f, 0, 0.75f, 0.25f, MC_FAR);
    CHECK(mcTurnedRects(big, none, noBand, 1, q) == 1 && nearly(q.rc[0][0], 0.5f, 1e-6f));
    // the one that saves the most first - here the list's first: right across the whole middle, five pieces
    big.n = 0;
    mcAdd(big, 0, 0, 1, 1, MC_FAR);
    mcAdd(big, 0.25f, 0.2f, 0.8f, 0.3f, MC_FAR); // two pieces
    mcAdd(big, 0.25f, 0.4f, 0.8f, 0.5f, MC_FAR);
    CHECK(mcTurnedRects(big, mid, noBand, 8, q) == 0 && q.n == 5);
    CHECK(q.rc[0][4] == MC_FAR_AIMED && nearly(q.rc[0][2], 1, 1e-6f) && nearly(q.rc[0][3], 1, 1e-6f));
    // the hint's band stays whole and ahead - by both its rows
    const float band[2] = {0.12f, 0.5f}, half[2] = {0.12f, 0.4f}, other[2] = {0.2f, 0.5f};
    CHECK(mcTurnedRects(in, mid, band, 14, q) == 0 && q.n == 8 && q.rc[1][4] == MC_FAR && nearly(q.rc[1][2], 1, 1e-6f));
    CHECK(mcTurnedRects(in, mid, half, 14, q) == 0 && q.n == 10);
    CHECK(mcTurnedRects(in, mid, other, 14, q) == 0 && q.n == 10);
    // which parts go with a glance, and which stay
    CHECK(!mcAimed(MC_NEAR) && !mcAimed(MC_FAR) && !mcAimed(MC_NEAR_OPAQUE) && !mcAimed(MC_GLASS) &&
          !mcAimed(MC_GLASS_OPAQUE));
    CHECK(mcAimed(MC_FAR_OPAQUE) && mcAimed(MC_FAR_UP) && mcAimed(MC_FAR_SMALL) && mcAimed(MC_FAR_AIMED));
}

static void testHudZoom() {
    g_test = "hud zoom";
    McHud h = hud();
    setCam(h, 0.80f, 0.60f, 0.98f, 0.76f); // the target's view, at the right
    setCam(h, 0.35f, 0.05f, 0.65f, 0.50f); // the zoom window
    McRects q;
    mcHudRects(h, q);
    const float want[][5] = {
        {0.25f, 0.52f, 0.72f, 0.78f, MC_FAR}, // the far middle: below, left, right of the window and its frame
        {0.25f, 0.12f, 0.33f, 0.52f, MC_FAR},
        {0.67f, 0.12f, 0.72f, 0.52f, MC_FAR},
        {0, 0, 0.33f, 0.12f, MC_NEAR}, // the top strip left and right of it
        {0.67f, 0, 1.02f, 0.12f, MC_NEAR},
        {0, 0.78f, 1.02f, 1, MC_NEAR},
        {0, 0.12f, 0.25f, 0.78f, MC_NEAR},
        {0.72f, 0.12f, 1.02f, 0.78f, MC_NEAR},
        {0.35f, 0.05f, 0.65f, 0.50f, MC_FAR_OPAQUE},
        {0.80f, 0.60f, 0.98f, 0.76f, MC_NEAR_OPAQUE}};
    CHECK(same(q, want, 10));
    float zr[4];
    CHECK(mcZoomWindow(h, zr) && zr[0] == 0.35f && zr[1] == 0.05f && zr[2] == 0.65f && zr[3] == 0.50f);
    setCam(h, 0.45f, 0.30f, 0.55f, 0.40f); // of two about the middle the later one counts
    CHECK(mcZoomWindow(h, zr) && zr[0] == 0.45f && zr[3] == 0.40f);
}

static void testHudZoomEdges() {
    g_test = "hud zoom edges";
    // a window is the zoom window when its centre lies strictly between 0.3 and 0.7 of the width
    const float lo = 0.3f + 0.3f, hi = 0.7f + 0.7f; // centres exactly 0.3 and 0.7
    const float give[][2] = {{0, lo}, {0, hi}, {0.01f, lo}, {-0.01f, hi}, {0, 0.5f}, {0.8f, 1.0f}};
    const bool want[] = {false, false, true, true, false, false};
    for (int i = 0; i < 6; ++i) {
        McHud h = hud();
        h.UR = 1.5f;
        setCam(h, give[i][0], 0.3f, give[i][1], 0.5f);
        float zr[4];
        CHECK(mcZoomWindow(h, zr) == want[i]);
        McRects q;
        mcHudRects(h, q);
        const float *last = q.rc[q.n - 1];
        CHECK(last[4] ==
              (want[i] ? (float)MC_FAR_OPAQUE : (float)MC_NEAR_OPAQUE)); // shown either as the one or as the other
        CHECK(last[0] == give[i][0] && last[1] == 0.3f && last[2] == give[i][1] && last[3] == 0.5f);
        int shown = 0;
        for (int k = 0; k < q.n; ++k) shown += q.rc[k][4] >= MC_NEAR_OPAQUE;
        CHECK(shown == 1);
    }
}

static void testHudScreens() {
    g_test = "hud screens";
    McHud h = hud();
    h.screens = true;
    h.span[0][0] = 0, h.span[0][1] = 0.243f;    // the left monitor's part of the top strip
    h.span[1][0] = 0.2f, h.span[1][1] = 0.3f;   // one that overlaps it
    h.span[2][0] = 0.716f, h.span[2][1] = 1.0f; // the right monitor's
    h.nSpan = 3;
    h.leftAlt = 0.435f;
    setCam(h, 0.80f, 0.60f, 0.98f, 0.76f); // the target's view: on a monitor, no quad
    McRects q;
    mcHudRects(h, q);
    const float want[][5] = {
        {0.25f, 0.12f, 1.02f, 0.435f, MC_FAR}, // the middle and the right column beside the lance menu
        {0, 0.435f, 1.02f, 0.585f, MC_FAR},    // the whole width below it, down to the torso mark
        {0.3f, 0, 0.716f, 0.12f, MC_FAR},      // the top strip between the monitors' parts
        {1.0f, 0, 1.02f, 0.12f, MC_FAR},       // and right of them
        {0, 0.665f, 1.02f, 0.78f, MC_FAR},     // below, left and right of the mark
        {0, 0.585f, 0.42f, 0.665f, MC_FAR},       {0.58f, 0.585f, 1.02f, 0.665f, MC_FAR},
        {0.42f, 0.585f, 0.58f, 0.665f, MC_FAR_UP}};
    CHECK(same(q, want, 8));

    h.twistDv = 0; // the mark not moved: nothing cut out
    mcHudRects(h, q);
    CHECK(q.n == 4 && q.rc[1][3] == 0.78f && q.rc[3][4] == MC_FAR);
    h.twistDv = 0.01f;
    mcHudRects(h, q);
    CHECK(q.n == 8);
    h.twist[2] = h.twist[0]; // no width
    mcHudRects(h, q);
    CHECK(q.n == 4);
    h.twist[2] = 0.58f, h.twist[3] = h.twist[1]; // no height
    mcHudRects(h, q);
    CHECK(q.n == 4);

    // the columns' tops (the mark not moved, nothing of the top strip shown elsewhere: that strip comes last)
    h = hud(), h.screens = true, h.twistDv = 0;
    mcHudRects(h, q); // both from the top strip down: one rectangle
    const float all[][5] = {{0, 0.12f, 1.02f, 0.78f, MC_FAR}, {0, 0, 1.02f, 0.12f, MC_FAR}};
    CHECK(same(q, all, 2));
    h.leftAlt = 0.05f, h.rightAlt = 0.1f; // above the strip's lower edge: as before
    mcHudRects(h, q);
    CHECK(same(q, all, 2));
    h.leftAlt = 0, h.rightAlt = 0.435f; // the right column begins lower
    mcHudRects(h, q);
    const float right[][5] = {
        {0, 0.12f, 0.72f, 0.435f, MC_FAR}, {0, 0.435f, 1.02f, 0.78f, MC_FAR}, {0, 0, 1.02f, 0.12f, MC_FAR}};
    CHECK(same(q, right, 3));
    h.leftAlt = 0.3f, h.rightAlt = 0.5f; // both lower, the left one first
    mcHudRects(h, q);
    const float both[][5] = {{0.25f, 0.12f, 0.72f, 0.3f, MC_FAR},
                             {0, 0.3f, 0.72f, 0.5f, MC_FAR},
                             {0, 0.5f, 1.02f, 0.78f, MC_FAR},
                             {0, 0, 1.02f, 0.12f, MC_FAR}};
    CHECK(same(q, both, 4));
    h.leftAlt = 0.5f, h.rightAlt = 0.3f; // the right one first
    mcHudRects(h, q);
    const float other[][5] = {{0.25f, 0.12f, 0.72f, 0.3f, MC_FAR},
                              {0.25f, 0.3f, 1.02f, 0.5f, MC_FAR},
                              {0, 0.5f, 1.02f, 0.78f, MC_FAR},
                              {0, 0, 1.02f, 0.12f, MC_FAR}};
    CHECK(same(q, other, 4));
    h.leftAlt = h.rightAlt = 0.4f; // at the same height
    mcHudRects(h, q);
    const float level[][5] = {
        {0.25f, 0.12f, 0.72f, 0.4f, MC_FAR}, {0, 0.4f, 1.02f, 0.78f, MC_FAR}, {0, 0, 1.02f, 0.12f, MC_FAR}};
    CHECK(same(q, level, 3));
    h.leftAlt = 0.9f, h.rightAlt = 0; // a column all taken: none of it
    mcHudRects(h, q);
    const float noLeft[][5] = {{0.25f, 0.12f, 1.02f, 0.78f, MC_FAR}, {0, 0, 1.02f, 0.12f, MC_FAR}};
    CHECK(same(q, noLeft, 2));
    h.leftAlt = 0, h.rightAlt = 0.9f;
    mcHudRects(h, q);
    const float noRight[][5] = {{0, 0.12f, 0.72f, 0.78f, MC_FAR}, {0, 0, 1.02f, 0.12f, MC_FAR}};
    CHECK(same(q, noRight, 2));
    h.leftAlt = 0.9f, h.rightAlt = 0.95f; // both: the middle alone
    mcHudRects(h, q);
    const float mid[][5] = {{0.25f, 0.12f, 0.72f, 0.78f, MC_FAR}, {0, 0, 1.02f, 0.12f, MC_FAR}};
    CHECK(same(q, mid, 2));

    h = hud(), h.screens = true, h.twistDv = 0;
    h.span[0][0] = 0, h.span[0][1] = 1.02f, h.nSpan = 1; // all of the top strip on monitors
    mcHudRects(h, q);
    CHECK(same(q, all, 1));
}

static void testRightAlt() {
    g_test = "rightAlt";
    // (a fifth number behind each: not part of the rectangle)
    const float a[5] = {0.7f, 0, 1.0f, 0.43f, 9}, left[5] = {0.5f, 0, 0.72f, 0.6f, 9},
                edge[5] = {0.5f, 0, 0.721f, 0.6f, 9};
    const float unset[5] = {0, 0, 0, 0, 9}, flat[5] = {0.8f, 0.5f, 0.9f, 0.5f, 9}, thin[5] = {0.9f, 0, 0.9f, 0.9f, 9};
    CHECK(mcRightAlt(a, 0.72f, 0) == 0.43f);
    CHECK(mcRightAlt(a, 0.72f, 0.5f) == 0.5f); // another reached further already
    CHECK(mcRightAlt(a, 0.72f, 0.43f) == 0.43f);
    CHECK(mcRightAlt(left, 0.72f, 0.1f) == 0.1f); // ends at the column's edge: not in it
    CHECK(mcRightAlt(edge, 0.72f, 0.1f) == 0.6f);
    CHECK(mcRightAlt(unset, 0.72f, 0.1f) == 0.1f && mcRightAlt(flat, 0.72f, 0.1f) == 0.1f &&
          mcRightAlt(thin, 0.72f, 0.1f) == 0.1f);
    CHECK(mcRightAlt(unset, -1, 0.1f) == 0.1f);
}

static void testHudScreensZoom() {
    g_test = "hud screens zoom";
    McHud h = hud();
    h.screens = true;
    h.span[0][0] = 0, h.span[0][1] = 0.243f, h.nSpan = 1;
    setCam(h, 0.35f, 0.05f, 0.65f, 0.50f);
    McRects q;
    mcHudRects(h, q);
    const float want[][5] = {
        {0, 0.52f, 1.02f, 0.78f, MC_FAR}, // the middle and the columns below, left and right of the window and its
                                          // frame
        {0, 0.12f, 0.33f, 0.52f, MC_FAR},
        {0.67f, 0.12f, 1.02f, 0.52f, MC_FAR},
        {0.243f, 0, 1.02f, 0.03f, MC_FAR}, // the top strip around it: above, left, right
        {0.243f, 0.03f, 0.33f, 0.12f, MC_FAR},
        {0.67f, 0.03f, 1.02f, 0.12f, MC_FAR},
        {0.35f, 0.05f, 0.65f, 0.50f, MC_FAR_OPAQUE}}; // the torso mark stays where it is while zooming
    CHECK(same(q, want, 7));
}

// ---------------------------------------------------------------- the parts on the glass
static void testHolds() {
    g_test = "holds";
    const float r[4] = {0.2f, 0.3f, 0.6f, 0.9f};
    CHECK(mcHolds(r, 0.21f, 0.31f) && mcHolds(r, 0.59f, 0.89f));
    CHECK(!mcHolds(r, 0.2f, 0.5f) && !mcHolds(r, 0.6f, 0.5f) && !mcHolds(r, 0.4f, 0.3f) &&
          !mcHolds(r, 0.4f, 0.9f)); // on an edge
    CHECK(!mcHolds(r, 0.1f, 0.5f) && !mcHolds(r, 0.7f, 0.5f) && !mcHolds(r, 0.4f, 0.2f) && !mcHolds(r, 0.4f, 0.95f));
}

static void testTurnNorm() {
    g_test = "turn norm";
    CHECK(mcTurnNorm(0) == 0 && mcTurnNorm(5) == 5 && mcTurnNorm(-5) == -5);
    CHECK(mcTurnNorm(180) == 180 && mcTurnNorm(-180) == 180 && mcTurnNorm(185) == -175 && mcTurnNorm(-185) == 175);
    CHECK(mcTurnNorm(360) == 0 && mcTurnNorm(725) == 5 && mcTurnNorm(-725) == -5 && mcTurnNorm(540) == 180);
    CHECK(mcTurnNorm(179) == 179 && mcTurnNorm(-179) == -179 && mcTurnNorm(180.5f) == -179.5f &&
          mcTurnNorm(-180.5f) == 179.5f);
    CHECK(mcTurnNorm(999990) == mcTurnNorm(999990 - 360 * 2777) && mcTurnNorm(-999990) == -mcTurnNorm(999990));
    CHECK(mcTurnNorm(1e6f) == 0 && mcTurnNorm(-1e6f) == 0 && mcTurnNorm(2e6f) == 0 && mcTurnNorm(-2e6f) == 0);
    float nan = 0;
    nan = (nan - nan) / nan;
    CHECK(mcTurnNorm(nan) == 0);
}

static void testEyeInMesh() {
    g_test = "eye in mesh";
    float eye[3];
    const float id[12] = {1, 0, 0, -4, 0, 1, 0, 5, 0, 0, 1, -6}; // only shifted: the eye is where the shift takes to 0
    mcEyeInMesh(id, 1, eye);
    CHECK(eye[0] == 4 && eye[1] == -5 && eye[2] == 6);
    const float tw[12] = {2, 0, 0, -4, 0, 2, 0, 6, 0, 0, 2, 8}; // and twice the size
    mcEyeInMesh(tw, 2, eye);
    CHECK(eye[0] == 2 && eye[1] == -3 && eye[2] == -4);
    // turned about the upright by 30 degrees, then about the right by 20, 1.7 times the size, the eye at 0.3 -0.2 0.5
    const float s = 1.7f, cy = cosf(0.5236f), sy = sinf(0.5236f), cx = cosf(0.349f), sx = sinf(0.349f);
    const float r[3][3] = {{cy, 0, sy}, {sx * sy, cx, -sx * cy}, {-cx * sy, sx, cx * cy}};
    const float want[3] = {0.3f, -0.2f, 0.5f};
    float m[12];
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) m[i * 4 + j] = s * r[i][j];
        m[i * 4 + 3] = -s * (r[i][0] * want[0] + r[i][1] * want[1] + r[i][2] * want[2]);
    }
    mcEyeInMesh(m, s, eye);
    CHECK(nearly(eye[0], want[0], 1e-5f) && nearly(eye[1], want[1], 1e-5f) && nearly(eye[2], want[2], 1e-5f));
}

static void testTurnFit() {
    g_test = "turn fit";
    float m[4];
    const float e = 1e-5f;
    mcTurnFit(2, 4, 0, m); // a part wider than the monitor: its width fills, bars above and below
    CHECK(nearly(m[0], 1, e) && nearly(m[1], 0, e) && nearly(m[2], 0, e) && nearly(m[3], 2, e));
    mcTurnFit(2, 0.5f, 0, m); // narrower: its height fills
    CHECK(nearly(m[0], 4, e) && nearly(m[1], 0, e) && nearly(m[2], 0, e) && nearly(m[3], 1, e));
    mcTurnFit(2, 0.5f, 90, m); // a tall part on a wide monitor, a quarter turn clockwise: it fills the monitor;
    CHECK(nearly(m[0], 0, e) && nearly(m[1], 1, e) && nearly(m[2], -1, e) &&
          nearly(m[3], 0, e)); // the monitor's top is the part's right
    mcTurnFit(2, 0.5f, -90, m);
    CHECK(nearly(m[0], 0, e) && nearly(m[1], -1, e) && nearly(m[2], 1, e) && nearly(m[3], 0, e));
    CHECK(nearly(mcTurnTop(m), 0, e)); // (the monitor's top is the part's left: nothing free above or below it)
    mcTurnFit(2, 4, 0, m); // hung at the top: the bars above and below are one bar below
    CHECK(nearly(mcTurnTop(m), 0.5f, e) && nearly(-0.5f * m[3] + mcTurnTop(m), -0.5f, e));
    mcTurnFit(2, 0.5f, 0, m); // its height fills: nothing to move
    CHECK(nearly(mcTurnTop(m), 0, e));
    mcTurnFit(3, 0.5f, 90, m); // a quarter turn: the picture's top lies on the monitor's side, what is free beyond
    CHECK(nearly(mcTurnTop(m), 0.25f, e) && nearly(0.5f * m[2] + mcTurnTop(m), -0.5f, e));
    mcTurnFit(2, 1.5f, 30, m); // askew: stays in the middle
    CHECK(mcTurnTop(m) == 0);
    mcTurnFit(2, 4, 180, m); // upside down
    CHECK(nearly(m[0], -1, e) && nearly(m[1], 0, e) && nearly(m[2], 0, e) && nearly(m[3], -2, e));
    mcTurnFit(3, 0.5f, 90, m); // a quarter turn, the monitor wider than the part is tall: the monitor's height limits
    CHECK(nearly(m[0], 0, e) && nearly(m[1], 1, e) && nearly(m[2], -1.5f, e) && nearly(m[3], 0, e));
    mcTurnFit(1, 0.5f, 90, m); // and narrower: its width does
    CHECK(nearly(m[0], 0, e) && nearly(m[1], 2, e) && nearly(m[2], -1, e) && nearly(m[3], 0, e));
    // turned 30 degrees: the part's corners lie within the monitor, one pair of them on its edge
    for (int t = 0; t < 2; ++t) {
        const float mon = t ? 0.8f : 2.0f, part = 1.5f, deg = t ? -30.0f : 30.0f;
        mcTurnFit(mon, part, deg, m);
        float det = m[0] * m[3] - m[1] * m[2], far = 0;
        for (int k = 0; k < 4; ++k) {
            float qx = k & 1 ? 0.5f : -0.5f, qy = k & 2 ? 0.5f : -0.5f; // a corner of the part -> the monitor's uv
            float u = (m[3] * qx - m[1] * qy) / det, v = (-m[2] * qx + m[0] * qy) / det;
            CHECK(fabsf(u) <= 0.5f + e && fabsf(v) <= 0.5f + e);
            far = fmaxf(far, fmaxf(fabsf(u), fabsf(v)));
        }
        CHECK(nearly(far, 0.5f, e));
        // undistorted: the monitor's right and down (in metres: mon, 1) are as long in the part (in metres: part, 1)
        // and square
        float rx = m[0] / mon * part, ry = m[2] / mon, dx = m[1] * part, dy = m[3];
        CHECK(nearly(rx * rx + ry * ry, dx * dx + dy * dy, 1e-4f) && nearly(rx * dx + ry * dy, 0, 1e-4f));
        CHECK(t ? (m[1] < 0 && m[2] > 0) : (m[1] > 0 && m[2] < 0)); // clockwise for positive degrees
    }
}

static void testHudGlass() {
    g_test = "hud glass";
    McHud h = hud();
    h.screens = true;
    const float target[4] = {0, 0.772f, 0.18f, 1},
                wide[4] = {0.125f, 0.25f, 0.75f, 0.625f}; // (wide holds the stale window's middle)
    memcpy(h.glass[0], target, sizeof target), memcpy(h.glass[1], wide, sizeof wide);
    h.nGlass = 2;
    setCam(h, 0.01f, 0.80f, 0.07f, 0.98f); // the target's view, in the target part
    setCam(h, 0.80f, 0.60f, 0.98f, 0.76f); // one in no part
    setCam(h, 0, 0.3f, 0.25f, 0.5f);       // one whose middle lies on the second part's edge
    McRects q;
    mcHudRects(h, q);
    CHECK(q.n == 9); // the six without glass, then:
    const float want[][5] = {{0, 0.772f, 0.18f, 1, MC_GLASS},
                             {0.01f, 0.80f, 0.07f, 0.98f, MC_GLASS_OPAQUE},
                             {0.125f, 0.25f, 0.75f, 0.625f, MC_GLASS + 1}};
    for (int i = 0; i < 3 && q.n == 9; ++i)
        for (int k = 0; k < 5; ++k) CHECK(nearly(q.rc[6 + i][k], want[i][k], 1e-6f));
    h.nCam = 0;
    setCam(h, 0.20f, 0.27f, 0.28f, 0.59f); // a window in the second part, off its middle both ways
    h.cam[0][0] = 0.14f;                   // (left of the zoom window's range)
    h.nGlass = 2;
    mcHudRects(h, q);
    CHECK(q.n == 9 && q.rc[8][4] == MC_GLASS_OPAQUE + 1 && q.rc[8][0] == 0.14f && q.rc[8][3] == 0.59f);
    h.cam[0][0] = 0, h.cam[0][2] = 0.16f; // its middle left of the part
    mcHudRects(h, q);
    CHECK(q.n == 8);
    h.cam[0][0] = 0.14f, h.cam[0][2] = 0.28f, h.cam[0][1] = 0.01f, h.cam[0][3] = 0.35f; // above it
    mcHudRects(h, q);
    CHECK(q.n == 8);
    h.nGlass = 0;
    mcHudRects(h, q);
    CHECK(q.n == 6);
    // the zoom window reaches into the lists beside the middle: left out of their panes (with its frame), each
    // pane in two pieces then. A part that holds the window's middle keeps it, the window over it.
    McHud z = hud();
    z.screens = true;
    const float lance[4] = {0, 0, 0.243f, 0.435f}, weapons[4] = {0.7f, 0, 1, 0.435f},
                mid[4] = {0.46f, 0.5f, 0.5f, 0.7f};
    memcpy(z.glass[0], lance, sizeof lance), memcpy(z.glass[1], weapons, sizeof weapons);
    memcpy(z.glass[2], mid, sizeof mid);
    z.nGlass = 3;
    setCam(z, 0.228f, 0.35f, 0.75f, 0.67f); // (its middle: 0.489 0.51)
    mcHudRects(z, q);
    const float pane[][5] = {
        {0, 0, 0.243f, 0.33f, MC_GLASS},         {0, 0.33f, 0.208f, 0.435f, MC_GLASS},
        {0.7f, 0, 1, 0.33f, MC_GLASS + 1},       {0.77f, 0.33f, 1, 0.435f, MC_GLASS + 1},
        {0.46f, 0.5f, 0.5f, 0.7f, MC_GLASS + 2}, {0.228f, 0.35f, 0.75f, 0.67f, MC_GLASS_OPAQUE + 2}};
    int at = 0;
    while (at < q.n && q.rc[at][4] < MC_GLASS) ++at;
    CHECK(q.n - at == 6);
    for (int i = 0; i < 6 && q.n - at == 6; ++i)
        for (int k = 0; k < 5; ++k) CHECK(nearly(q.rc[at + i][k], pane[i][k], 1e-6f));
    z.nCam = 0; // no zoom window: the panes whole
    mcHudRects(z, q);
    at = 0;
    while (at < q.n && q.rc[at][4] < MC_GLASS) ++at;
    CHECK(q.n - at == 3 && q.rc[at][3] == 0.435f && q.rc[at + 1][0] == 0.7f);
}

// v turned by the quaternion q (x y z w)
static void turn(const float *q, const float *v, float *o) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    float cx = y * v[2] - z * v[1], cy = z * v[0] - x * v[2], cz = x * v[1] - y * v[0];
    float dx = y * cz - z * cy, dy = z * cx - x * cz, dz = x * cy - y * cx;
    o[0] = v[0] + 2 * (w * cx + dx), o[1] = v[1] + 2 * (w * cy + dy), o[2] = v[2] + 2 * (w * cz + dz);
}

static void testGlassPose() {
    g_test = "glass pose";
    float p[3], q[4];
    mcGlassPose(0, 0, 1.2f, p, q);
    CHECK(nearly(p[0], 0) && nearly(p[1], 0) && nearly(p[2], -1.2f));
    CHECK(nearly(q[0], 0) && nearly(q[1], 0) && nearly(q[2], 0) && nearly(q[3], 1));
    mcGlassPose(90, 0, 2, p, q);
    CHECK(nearly(p[0], 2) && nearly(p[1], 0) && nearly(p[2], 0));
    mcGlassPose(0, 90, 2, p, q);
    CHECK(nearly(p[0], 0) && nearly(p[1], 2) && nearly(p[2], 0));
    const float give[][2] = {{30, 20}, {-30, 20}, {30, -20}, {75, 50}};
    const float want[][3] = {{0.70477f, 0.51303f, -1.22070f},
                             {-0.70477f, 0.51303f, -1.22070f},
                             {0.70477f, -0.51303f, -1.22070f},
                             {0.93133f, 1.14907f, -0.24955f}};
    for (int i = 0; i < 4; ++i) {
        mcGlassPose(give[i][0], give[i][1], 1.5f, p, q);
        CHECK(nearly(p[0], want[i][0]) && nearly(p[1], want[i][1]) && nearly(p[2], want[i][2]));
        CHECK(nearly(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3], 1));
        const float ahead[3] = {0, 0, -1.5f}, side[3] = {1, 0, 0}, top[3] = {0, 1, 0};
        float o[3];
        turn(q, ahead, o); // the part's own -z points from the seat to its middle: it faces the seat
        CHECK(nearly(o[0], p[0]) && nearly(o[1], p[1]) && nearly(o[2], p[2]));
        turn(q, side, o); // its lower edge stays level, its right side to the right as seen from the seat
        CHECK(nearly(o[1], 0) && o[0] * -p[2] + o[2] * p[0] > 0);
        turn(q, top, o);
        CHECK(o[1] > 0);
    }
}

static void testGlassScale() {
    g_test = "glass scale";
    CHECK(mcEyeSide(3200, -1.376f, 0.839f) == 2576); // a Quest 3's eye: 2.215 of 2.752
    CHECK(mcEyeSide(3200, -0.839f, 1.376f) == 2576); // the other eye, mirrored
    CHECK(mcEyeSide(3200, -1.428f, 0.966f) == 2682);
    CHECK(mcEyeSide(3200, -1, 1) == 3200);           // the same to both sides: as it is
    CHECK(mcEyeSide(3201, -1, 1) == 3202);           // even
    CHECK(mcEyeSide(1000, -1, 0.5f) == 750);
    CHECK(mcEyeSide(1000, -1, 0.002f) == 502);       // rounded, then even
    CHECK(mcEyeSide(1000, -1, -0.5f) == 500);        // never less than half
    CHECK(mcEyeSide(1000, -1, 0) == 500);
    CHECK(mcEyeSide(1000, -4, -1) == 500);
    unsigned px = 1000;
    CHECK(mcInsetWhole(&px, 0.4f) == 2500 && px == 1000);
    px = 1001;
    CHECK(mcInsetWhole(&px, 0.5f) == 2002 && px == 1001);
    px = 998;
    CHECK(mcInsetWhole(&px, 0.3f) == 3326 && px == 998); // 3326.7: even
    px = 2048;
    CHECK(mcInsetWhole(&px, 0.5f) == 4096 && px == 2048); // as large as may be
    px = 3000;
    CHECK(mcInsetWhole(&px, 0.5f) == 4096 && px == 2048); // too large: the middle gets smaller
    px = 3000;
    CHECK(mcInsetWhole(&px, 0.3f) == 4096 && px == 1228); // 1228.8: even
    CHECK(mcInsetAt(-1, 1, 1000, 2500) == 750);           // the same to both sides
    CHECK(mcInsetAt(-1.5f, 0.5f, 1000, 2500) == 1375);    // straight ahead lies at 1875
    CHECK(mcInsetAt(-0.5f, 1.5f, 1000, 2500) == 125);
    CHECK(mcInsetAt(-1, 1, 1001, 2500) == 750);           // 749.5: the nearest pixel
    CHECK(mcInsetAt(-0.2f, 1.8f, 1000, 2500) == 0);       // not over the edge
    CHECK(mcInsetAt(-1.8f, 0.2f, 1000, 2500) == 1500);
    CHECK(mcInsetAt(-1, 1, 2500, 2500) == 0);             // nothing but the middle
    CHECK(mcInsetAt(1, -1, 1000, 2500) == 0);             // no view told
    px = 1229;
    CHECK(mcInsetWhole(&px, 0.3f) == 4096 && px == 1229); // 4096 itself: the middle stays as it is
    px = 2049;
    CHECK(mcInsetWhole(&px, 0.5f) == 4096 && px == 2048); // 4098: one step too large
    px = 3000;
    CHECK(mcInsetWhole(&px, 0.6f) == 4096 && px == 2456); // 2457.6 of the 4096: even
    CHECK(mcInsetAt(-1, -1, 1000, 2500) == 0);            // no view told: none wide
    CHECK(mcInsetAt(-0.08f, 0.92f, 0, 10) == 1);          // 0.8: the nearest pixel, not the edge
    CHECK(mcInsetAt(-1, 0, 0, 33554433) == 33554433);     // at the edge exactly: the edge, where a float is too coarse
    { // the middle's size after the graphics chip's load: 36 pictures a second wanted
        const float want = 1000.0f / 36;
        auto run = [&](McInsetAuto &a, float ms, float gpu, float seconds) {
            int changes = 0;
            for (float t = 0; t < seconds * 1000; t += ms) changes += mcInsetPace(a, ms, gpu, want);
            return changes;
        };
        CHECK(mcInsetScale(0) == 1 && mcInsetScale(3) == 0.5f && mcInsetScale(-1) == 1 && mcInsetScale(9) == 0.5f);
        McInsetAuto a;
        CHECK(run(a, 27, 8, 20) == 0 && a.step == 0);  // it keeps to it
        CHECK(run(a, 40, 0.5f, 20) == 0);              // slow, but not by the chip
        CHECK(run(a, 36, 10, 1.5f) == 0);              // a second is not enough
        CHECK(run(a, 36, 10, 1) == 1 && a.step == 1);  // two are
        CHECK(run(a, 29, 6, 30) == 0 && a.step == 1);  // neither slow nor room
        CHECK(run(a, 25, 6, 30) == 0 && a.step == 1);  // 25 ms x 1.56 would be over
        CHECK(run(a, 25, 1, 3.5f) == 0);               // no wait for the chip: after four seconds
        CHECK(run(a, 25, 1, 1) == 1 && a.step == 0);
        CHECK(run(a, 44, 20, 2.5f) == 1 && a.step == 2); // far over: two steps at once
        CHECK(a.pause == 10 && a.hold > 9);            // ... and taken back soon: the next attempt comes later
        CHECK(run(a, 16, 5, 9) == 0);                  // (16 ms x 1.56 fits)
        CHECK(run(a, 16, 5, 3) == 1 && a.step == 1);
        McInsetAuto b;
        CHECK(run(b, 80, 60, 60) == 2 && b.step == 3); // no further than the last step
        CHECK(!mcInsetPace(b, 5000, 4000, want) && !mcInsetPace(b, 0, 0, want) && b.ms < 1000); // a jerk tells nothing
        CHECK(!mcInsetPace(b, 30, 10, 0));
        CHECK(mcInsetLast(50) == 3 && mcInsetLast(64) == 2 && mcInsetLast(65) == 1 && mcInsetLast(80) == 1);
        CHECK(mcInsetLast(0) == 3 && mcInsetLast(100) == 0 && mcInsetLast(200) == 0);
        McInsetAuto c;
        c.last = mcInsetLast(80);
        CHECK(run(c, 80, 60, 60) == 1 && c.step == 1); // ... than the one allowed, however slow
        CHECK(run(c, 25, 1, 100) == 1 && c.step == 0);
        c.last = 0;
        CHECK(run(c, 80, 60, 60) == 0);
        b.pause = 80, b.since = 1, b.step = 1;
        run(b, 44, 20, 2.5f);
        CHECK(b.pause == 80);
        CHECK(mcInsetScale(4) == 0.5f && mcInsetScale(1) == 0.8f); // (the first past the last: the last)
    }
    { // the middle's size: each bound of mcInsetPace exactly (10 ms a frame wanted; 1.1 and 1.5 times that are exact)
        CHECK(1.1f * 10 == 11 && 1.5f * 10 == 15);
        auto second = [](McInsetAuto &a, float ms, float gpu) { // whole frames to one second or a little more
            bool changed = false;
            for (float t = 0; t < 1000; t += ms) changed = mcInsetPace(a, ms, gpu, 10) || changed;
            return changed;
        };
        McInsetAuto a;
        CHECK(!mcInsetPace(a, 0, 3, 10) && a.frames == 0 && a.gpu == 0);     // no time: tells nothing
        CHECK(!mcInsetPace(a, 151, 3, 10) && a.frames == 0);                 // a jerk tells nothing
        CHECK(!mcInsetPace(a, 30, 3, 0) && a.frames == 0);                   // no time wanted: nothing to go by
        CHECK(!mcInsetPace(a, 150, 3, 10) && a.frames == 1 && a.ms == 150);  // 150 ms still counts
        CHECK(!mcInsetPace(a, 0.5f, 3, 10) && a.frames == 2);                // so does half a millisecond
        CHECK(!mcInsetPace(a, 30, 3, 0.5f) && a.frames == 3);                // and a wish of half a millisecond
        McInsetAuto s;
        for (int i = 0; i < 10; ++i) mcInsetPace(s, 100, 5, 10);           // exactly a second
        CHECK(s.since == 1001 && s.hold == -1 && s.ms == 0 && s.frames == 0 && s.gpu == 0); // ... and a new one begun
        CHECK(s.slow == 1 && s.room == 0);                                   // 100 ms, 5 of them the chip's: slow
        McInsetAuto t;
        second(t, 11, 5);
        CHECK(t.slow == 0 && t.room == 0); // 11 ms: over by a tenth exactly is not yet slow
        second(t, 20, 2);
        CHECK(t.slow == 0 && t.room == 0); // 2 ms for the chip: not its fault; nor room
        second(t, 20, 2.5f);
        CHECK(t.slow == 1);
        second(t, 20, 1.5f);
        CHECK(t.slow == 0 && t.room == 0); // 1.5 ms for the chip: no room yet
        second(t, 10, 5);
        CHECK(t.room == 0);                // the wanted time exactly: no room either
        McInsetAuto d;                     // down by a step: back up within ten seconds or not
        d.slow = 1, d.since = 9;
        CHECK(second(d, 12.5f, 5) && d.step == 1 && d.pause == 5 && d.since == 10); // ten seconds exactly: not within
        d.slow = 1, d.since = 8.5f, d.pause = 40.5f;
        CHECK(second(d, 12.5f, 5) && d.step == 2 && d.pause == 80); // within: twice the time, 80 seconds at most
        McInsetAuto f;
        f.slow = 1;
        CHECK(second(f, 15, 5) && f.step == 1); // over by half exactly: still one step
        McInsetAuto e;
        e.slow = 1, e.step = 1;
        CHECK(second(e, 20, 5) && e.step == 3); // twice over by half: two steps, to the last
        McInsetAuto u;                          // up again: when the hold is over exactly
        u.step = 2, u.room = 3, u.hold = 1, u.since = 59, u.pause = 20;
        CHECK(second(u, 10, 1) && u.step == 1 && u.since == 0 && u.pause == 20); // 60 seconds is not more than 60
        u.room = 3, u.since = 59.5f, u.hold = 0;
        CHECK(second(u, 10, 1) && u.step == 0 && u.pause == 5);
    }
    { // a controller's ray onto a menu's screen
        const float still[4] = {0, 0, 0, 1}, at[3] = {0, 0, -2.5f}, hand[3] = {0.2f, -0.3f, -0.4f};
        float uv[2] = {};
        CHECK(mcRayScreen(hand, still, at, still, 4, 3, uv) && nearly(uv[0], 0.55f) && nearly(uv[1], 0.6f));
        // turned to the left by atan(0.5), 2.1 m off: 1.05 m further left
        const float a = 0.5f * atanf(0.5f), left[4] = {0, sinf(a), 0, cosf(a)};
        CHECK(mcRayScreen(hand, left, at, still, 4, 3, uv) && nearly(uv[0], 0.55f - 1.05f / 4) && nearly(uv[1], 0.6f));
        const float up[4] = {sinf(a), 0, 0, cosf(a)};
        CHECK(mcRayScreen(hand, up, at, still, 4, 3, uv) && nearly(uv[0], 0.55f) && nearly(uv[1], 0.6f - 1.05f / 3));
        const float back[4] = {0, 1, 0, 0}, side[4] = {0, sinf(0.7853982f), 0, cosf(0.7853982f)};
        CHECK(!mcRayScreen(hand, back, at, still, 4, 3, uv) && !mcRayScreen(hand, side, at, still, 4, 3, uv));
        const float behind[3] = {0, 0, -3};
        CHECK(!mcRayScreen(behind, still, at, still, 4, 3, uv) && !mcRayScreen(hand, still, at, still, 0, 3, uv));
        CHECK(!mcRayScreen(hand, still, at, still, 4, 0, uv));
        // a screen on the left, turned to who stands in the middle: straight at it is its middle
        const float wall[3] = {-2, 0.5f, 0}, eye[3] = {0, 0.5f, 0};
        CHECK(mcRayScreen(eye, side, wall, side, 4, 3, uv) && nearly(uv[0], 0.5f) && nearly(uv[1], 0.5f));
        // a screen turned about all three axes, the ray straight onto it from 2 m before a place right of and below its middle
        const float tilt[4] = {0.2f, 0.4f, 0.4f, 0.8f}, off[3] = {0.4f, -0.3f, 2};
        float there[3];
        mcQuatTurn(tilt, off, there);
        for (int i = 0; i < 3; ++i) there[i] += wall[i];
        CHECK(mcRayScreen(there, tilt, wall, tilt, 4, 3, uv) && nearly(uv[0], 0.6f) && nearly(uv[1], 0.6f));
        // a screen under a metre wide and high, seen from under a metre away
        const float mid[3] = {0, 0, 0}, near_[3] = {0.1f, 0.1f, 0.5f}, on[3] = {0, 0, 0.01f};
        CHECK(mcRayScreen(near_, still, mid, still, 0.5f, 3, uv) && nearly(uv[0], 0.7f));
        CHECK(mcRayScreen(near_, still, mid, still, 4, 0.5f, uv) && nearly(uv[1], 0.3f));
        CHECK(!mcRayScreen(on, still, mid, still, 4, 3, uv)); // (1 cm before it is too near)
        // nearly along the screen: from 0.05 of the ray's length towards it on it counts
        const auto grazing = [&](float towards) {
            const float g = 0.5f * acosf(towards), turn[4] = {0, sinf(g), 0, cosf(g)};
            return mcRayScreen(near_, turn, mid, still, 4, 3, uv);
        };
        CHECK(!grazing(0.03f) && !grazing(0.049f) && grazing(0.051f));
        // ... 0.05 itself does not. (No turn meets that number exactly; two that also shorten the ray do.)
        const float ahead[3] = {0, 0, -1}, shorter[4] = {0, 0.6855655f, 0, 0};
        float d[3], v[3], sq[4] = {0, 0.288f, 0, 0};
        mcQuatTurn(shorter, ahead, d);
        bool met = false;
        for (int i = 0; i < 200000 && !met; ++i) {
            const float back_[4] = {0, -sq[1], 0, 0};
            mcQuatTurn(back_, d, v);
            met = v[2] == -0.05f;
            if (!met) sq[1] = nextafterf(sq[1], 1);
        }
        CHECK(met && !mcRayScreen(near_, shorter, mid, sq, 4, 3, uv));
    }
    { // the menu's pointer between ray and stick
        McPoint p;
        float at[2] = {0.5f, 0.5f};
        float hit[2] = {0.3f, 0.4f};
        CHECK(mcPointStep(p, hit, false, false, at) && nearly(at[0], 0.3f) && nearly(at[1], 0.4f));
        hit[0] = 0.303f; // a trembling hand: a part of the way
        CHECK(mcPointStep(p, hit, false, false, at) && at[0] > 0.3003f && at[0] < 0.301f);
        hit[0] = 0.6f; // a real move: at once
        CHECK(mcPointStep(p, hit, false, false, at) && nearly(at[0], 0.6f));
        hit[0] = 0.62f; // the trigger pulled: it stays
        for (int i = 0; i < 40; ++i) CHECK(mcPointStep(p, hit, false, true, at) && nearly(at[0], 0.6f));
        hit[0] = 0.7f; // ... and is dragged from there on
        CHECK(mcPointStep(p, hit, false, true, at) && nearly(at[0], 0.7f));
        hit[0] = 0.71f;
        for (int i = 0; i < 60; ++i) mcPointStep(p, hit, false, true, at);
        CHECK(fabsf(at[0] - 0.71f) < 0.001f);
        CHECK(mcPointStep(p, hit, false, false, at));
        at[0] = 0.2f; // the stick has it, until the hand moves on
        CHECK(!mcPointStep(p, hit, true, false, at) && at[0] == 0.2f);
        hit[0] = 0.73f;
        CHECK(!mcPointStep(p, hit, false, false, at) && at[0] == 0.2f);
        CHECK(!mcPointStep(p, nullptr, false, false, at) && at[0] == 0.2f);
        CHECK(!mcPointStep(p, hit, false, false, at) && at[0] == 0.2f); // (back on the screen: still the stick's)
        hit[0] = 0.8f;
        CHECK(mcPointStep(p, hit, false, false, at) && nearly(at[0], 0.8f));
        hit[0] = 1.1f, hit[1] = -0.1f; // beside the screen: at its edge
        CHECK(mcPointStep(p, hit, false, false, at) && nearly(at[0], 0.999f) && at[1] == 0);
        hit[1] = 1.1f;
        CHECK(mcPointStep(p, hit, false, false, at) && nearly(at[1], 0.999f));
    }
    { // the ray's first place is taken as it is, also close to where the last one was
        McPoint p;
        float at[2] = {0.5f, 0.5f}, hit[2] = {0.01f, 0.01f};
        CHECK(mcPointStep(p, hit, false, false, at) && at[0] == 0.01f && at[1] == 0.01f);
        CHECK(!mcPointStep(p, nullptr, false, false, at) && at[0] == 0.01f);
        hit[0] = 0.02f;
        CHECK(mcPointStep(p, hit, false, false, at) && at[0] == 0.02f && at[1] == 0.01f);
    }
    { // the stick keeps the pointer when the ray comes back elsewhere, and gives it up for good
        McPoint p;
        float at[2] = {0.5f, 0.5f}, hit[2] = {0.3f, 0.4f};
        CHECK(!mcPointStep(p, hit, true, false, at) && !mcPointStep(p, nullptr, false, false, at));
        hit[0] = 0.6f, hit[1] = 0.7f;
        CHECK(!mcPointStep(p, hit, false, false, at) && at[0] == 0.5f && at[1] == 0.5f);
        hit[1] = 0.8f; // (up or down counts as much as to the side)
        CHECK(mcPointStep(p, hit, false, false, at) && nearly(at[0], 0.6f) && nearly(at[1], 0.8f));
        hit[1] = 0.7f; // back where the stick had taken it: the ray still leads
        CHECK(mcPointStep(p, hit, false, false, at) && nearly(at[1], 0.7f));
    }
    { // moved by just MC_POINT_BACK is not yet moved on
        McPoint p;
        p.have = p.stick = true, p.ray[0] = MC_POINT_BACK;
        float at[2] = {0.5f, 0.5f};
        const float hit[2] = {MC_POINT_BACK, 0};
        CHECK(!mcPointStep(p, hit, false, false, at) && at[0] == 0.5f);
    }
    { // a drag goes on when it comes back to where it began
        McPoint p;
        float at[2] = {}, hit[2] = {0.3f, 0.4f};
        CHECK(mcPointStep(p, hit, false, true, at));
        hit[0] = 0.5f;
        CHECK(mcPointStep(p, hit, false, true, at) && nearly(at[0], 0.5f));
        hit[0] = 0.3f;
        CHECK(mcPointStep(p, hit, false, true, at) && nearly(at[0], 0.3f));
    }
    { // a stick's throw as an aim's speed
        float x, y;
        mcStickAim(0.575f, -1, 0.15f, 0, &x, &y); // each axis squared, past the dead zone
        CHECK(nearly(x, 0.25f) && nearly(y, -1));
        mcStickAim(0.15f, -0.1f, 0.15f, 0, &x, &y);
        CHECK(x == 0 && y == 0);
        mcStickAim(0.1f, 0.1f, 0.15f, 3, &x, &y); // within the dead zone as a whole
        CHECK(x == 0 && y == 0);
        mcStickAim(0.575f, 0, 0.15f, 3, &x, &y);
        CHECK(nearly(x, 0.125f) && y == 0);
        mcStickAim(-0.6f, 0.8f, 0.15f, 3, &x, &y); // full throw, its direction kept
        CHECK(nearly(x, -0.6f) && nearly(y, 0.8f));
        mcStickAim(1, 1, 0.15f, 3, &x, &y); // (a corner is no faster)
        CHECK(nearly(x, 0.70711f) && nearly(y, 0.70711f));
        mcStickAim(0.575f, 0, 0.15f, 1, &x, &y); // power 1: the throw as a whole, straight
        CHECK(nearly(x, 0.5f) && y == 0);
        mcStickAim(-0.15f, 0, 0.15f, 0, &x, &y); // on the dead zone's edge: a plain zero, not a negative one
        CHECK(x == 0 && !std::signbit(x));
        mcStickAim(-0.15f, 0, 0.15f, 3, &x, &y);
        CHECK(x == 0 && !std::signbit(x) && y == 0);
        mcStickAim(0, 0, -0.1f, 0, &x, &y); // a dead zone below zero: the middle itself counts as ahead
        CHECK(nearly(x, 1 / 121.0f) && nearly(y, 1 / 121.0f));
    }
    { // one axis of the game's joystick: its curve, where it begins and ends
        CHECK(mcStickAxis(0.15f, 0.15f, 2) == 0 && mcStickAxis(-0.1f, 0.15f, 2) == 0);
        CHECK(nearly(mcStickAxis(0.575f, 0.15f, 2), 0.25f) && nearly(mcStickAxis(-0.575f, 0.15f, 1), -0.5f));
        CHECK(nearly(mcStickAxis(1.2f, 0.15f, 2), 1) && nearly(mcStickAxis(-1, 0.15f, 3), -1));
        CHECK(nearly(mcStickAxis(0.95f, 0.15f, 3, 0.95f), 1) && nearly(mcStickAxis(-0.55f, 0.15f, 3, 0.95f), -0.125f));
        CHECK(mcStickAxis(-0.15f, 0.15f, 2) == 0 && !std::signbit(mcStickAxis(-0.15f, 0.15f, 2))); // a plain zero
        CHECK(nearly(mcStickAxis(0, -0.1f, 1), 1 / 11.0f)); // a dead zone below zero: the middle counts as ahead
        CHECK(mcAxisSpan(0, 0.1f, 0.6f) == 0 && nearly(mcAxisSpan(0.5f, 0.1f, 0.6f), 0.35f));
        CHECK(nearly(mcAxisSpan(-1, 0.1f, 0.6f), -0.6f) && nearly(mcAxisSpan(2, 0.1f, 0.6f), 0.6f));
        CHECK(nearly(mcAxisSpan(0.001f, 0.1f, 0.6f), 0.1005f) && nearly(mcAxisSpan(-0.3f, 0, 1), -0.3f));
    }
    { // the throttle: it stays, and stops at zero until the stick is let go
        McLever l;
        for (int i = 0; i < 10; ++i) mcLeverStep(l, 1, 0.5f, 0.1f);
        CHECK(nearly(l.at, 0.5f) && nearly(mcLeverStep(l, 0, 0.5f, 0.1f), 0.5f));
        for (int i = 0; i < 100; ++i) mcLeverStep(l, 1, 0.5f, 0.1f);
        CHECK(l.at == 1);
        for (int i = 0; i < 100; ++i) mcLeverStep(l, -1, 0.5f, 0.13f);
        CHECK(l.at == 0 && l.stopped);
        mcLeverStep(l, 0, 0.5f, 0.1f);
        CHECK(mcLeverStep(l, -1, 0.5f, 0.1f) < 0);
        for (int i = 0; i < 100; ++i) mcLeverStep(l, -1, 0.5f, 0.1f);
        CHECK(l.at == -1);
        CHECK(nearly(mcThrottleAxis(1), -1) && nearly(mcThrottleAxis(0), 0.5f) && nearly(mcThrottleAxis(-1), 1));
        CHECK(nearly(mcThrottleAxis(0.5f), -0.35f) && mcThrottleAxis(2) == mcThrottleAxis(1) && mcThrottleAxis(-2) == 1);
    }
    { // the clock read from a fast counter: 10 MHz, the counter 1.92 times as fast
        const long long F = 10000000;
        struct Sim {
            McClock c;
            double q = 5e9, rate = 1.92, t = 7e9;
            unsigned asked = 0;
            long long ask() { // as fast.cpp asks
                long long a;
                if (mcClockRead(c, (unsigned long long)t, F, &a)) return a;
                ++asked;
                return mcClockSet(c, (unsigned long long)t, (long long)q, F);
            }
            void on(double us) { q += us * 10, t += us * 10 * rate; }
        } s;
        auto run = [&](Sim &m, double us, int n, double *worst) {
            long long was = m.c.last;
            bool back = false;
            for (int i = 0; i < n; ++i) {
                m.on(us);
                const long long a = m.ask();
                back = back || a < was, was = a;
                *worst = fmax(*worst, fabs((double)a - m.q));
            }
            return !back;
        };
        double worst = 0;
        CHECK(run(s, 10, 4900, &worst) && s.asked == 4900 && s.c.pace == 0); // 49 ms: the real clock alone
        CHECK(run(s, 10, 200, &worst) && fabs(s.c.pace - 1 / 1.92) < 1e-5);
        s.asked = 0;
        CHECK(run(s, 5, 200000, &worst) && s.asked > 400 && s.asked < 510); // a second: asked every 2 ms
        CHECK(worst < 10 && s.c.state == 1 && s.c.bad == 0);                // ... and never a microsecond off
        for (int i = 0; i < 60; ++i) { // now and then put aside between the two readings: no reason to give up
            s.on(2100), s.t += 7000 * 1.92;
            s.ask();
            s.t -= 7000 * 1.92;
            CHECK(run(s, 10, 60000, &worst));
        }
        CHECK(s.c.state == 1 && s.c.bad < 3 && s.c.pace > 0);
        s.on(3e6); // three seconds not asked
        CHECK(fabs((double)s.ask() - s.q) < 2 && s.c.pace == 0 && s.c.bad == 0);
        CHECK(run(s, 10, 6000, &worst) && s.c.pace > 0 && worst < 10);
        s.rate = 4; // the counter runs away: measured anew, and no answer goes back
        CHECK(run(s, 10, 20000, &worst) && fabs(s.c.pace - 0.25) < 1e-3 && s.c.bad >= 1 && s.c.bad < 20);
        CHECK(worst < 0.005 * F);
        s.c.last += 50; // (ahead by a little: it stands until the clock is there)
        CHECK(s.ask() == s.c.last);
        s.c.bad = 0;
        for (int i = 0; i < 60 && s.c.state == 1; ++i) s.rate = i & 1 ? 1.5 : 3, run(s, 10, 12000, &worst); // never even
        CHECK(s.c.state == -1);
        s.asked = 0;
        CHECK(run(s, 10, 100, &worst) && s.asked == 100);
        McClock z;
        long long q = 0;
        CHECK(!mcClockRead(z, 100, F, &q) && mcClockSet(z, 100, 1000, F) == 1000 && z.state == 1);
        CHECK(mcClockSet(z, 90, 1100, F) == 1100 && z.baseT == 90); // a counter gone back
        z.pace = 1;
        CHECK(!mcClockRead(z, 80, F, &q));
        CHECK(mcClockSet(z, 200, 900, F) == 1100); // a clock gone back: the answer does not
    }
    { // the clock: each bound exactly (10 MHz; a clock set at counter 1000, clock 5000)
        const long long F = 10000000;
        auto set = [](double pace) {
            McClock c;
            c.state = 1, c.pace = pace, c.firstT = c.baseT = 1000, c.firstQ = c.baseQ = c.last = 5000;
            return c;
        };
        long long q = 0;
        McClock c = set(1);
        CHECK(mcClockRead(c, 1000, F, &q) && q == 5000);           // where it was set: the counter answers
        CHECK(mcClockRead(c, 21000, F, &q) && q == 25000);         // 2 ms on exactly: still the counter
        CHECK(!mcClockRead(c, 21001, F, &q));                      // ... and no further
        c = set(0.5);
        CHECK(mcClockSet(c, 1000, 5010, F) == 5010 && c.pace == 0 && c.bad == 1); // the counter stood: measured anew
        c = set(0.5);
        CHECK(mcClockSet(c, 1002, 5000, F) == 5000 && c.pace == 0.5 && c.good == 1 && c.bad == 0); // the clock stood
        c = set(0.5);
        mcClockSet(c, 2001000, 1005000, F); // 100 ms not asked exactly: too long to judge the pace by, no fault
        CHECK(c.pace == 0 && c.bad == 0 && c.good == 0);
        c = set(0.5);
        mcClockSet(c, 1901000, 955000, F); // 95 ms: judged, and fine
        CHECK(c.pace == 0.5 && c.good == 1);
        c = set(0.5);
        mcClockSet(c, 1000, 955000, F); // the counter stood for 95 ms: a fault
        CHECK(c.bad == 1);
        c = set(1);
        mcClockSet(c, 16000, 15000, F); // half a millisecond apart exactly: fine
        CHECK(c.pace == 1 && c.good == 1);
        c = set(1);
        mcClockSet(c, 6000, 15000, F); // the same the other way
        CHECK(c.pace == 1 && c.good == 1);
        c = set(1), c.good = 5;
        mcClockSet(c, 16001, 15000, F); // a tick more: measured anew, the good ones counted from nothing
        CHECK(c.pace == 0 && c.good == 0 && c.bad == 1);
        c = set(1), c.good = 99, c.bad = 3;
        mcClockSet(c, 1010, 5010, F); // the hundredth good one in a row: the faults are forgotten
        CHECK(c.good == 0 && c.bad == 0 && c.state == 1);
        c = set(1), c.bad = 19;
        mcClockSet(c, 1000, 5010, F); // the twentieth fault: given up
        CHECK(c.state == -1);
        c = set(0.5);
        c.firstT = 0, c.firstQ = 0, c.baseT = 999000, c.baseQ = c.last = 499000;
        mcClockSet(c, 1001000, 500000, F); // 50 ms measured exactly: the pace from them
        CHECK(c.pace == 500000.0 / 1001000);
    }
    { // the cockpit's own way from this frame's view back to the last one's
        const float c = cosf(0.1f), n = sinf(0.1f);
        const float was[12] = {5, 0, 0, 1, 0, 5, 0, 2, 0, 0, 5, 3};                             // (scale 5)
        const float now[12] = {5 * c, 0, 5 * n, 1.5f, 0, 5, 0, 1.75f, -5 * n, 0, 5 * c, 3.25f}; // turned and moved
        float m[12] = {};
        CHECK(mcSeatStep(was, now, m));
        const float p[3] = {0.3f, -0.4f, 0.7f}; // a point of the mesh, seen in both
        bool same = true;
        for (int i = 0; i < 3; ++i) {
            float a[3], b = was[i * 4 + 3];
            for (int k = 0; k < 3; ++k)
                a[k] = now[k * 4] * p[0] + now[k * 4 + 1] * p[1] + now[k * 4 + 2] * p[2] + now[k * 4 + 3];
            for (int k = 0; k < 3; ++k) b += was[i * 4 + k] * p[k];
            const float got = m[i * 4] * a[0] + m[i * 4 + 1] * a[1] + m[i * 4 + 2] * a[2] + m[i * 4 + 3];
            same = same && fabsf(got - b) < 1e-4f;
        }
        CHECK(same);
        CHECK(mcSeatStep(now, now, m) && fabsf(m[0] - 1) < 1e-5f && fabsf(m[3]) < 1e-5f && fabsf(m[2]) < 1e-5f);
        const float none[12] = {};
        CHECK(!mcSeatStep(none, now, m));
        CHECK(!mcSeatStep(was, none, m));
        const float turned[12] = {5 * c, -5 * n, 0, 1, 5 * n, 5 * c, 0, 2, 0, 0, 5, 3}; // about the other axis
        CHECK(mcSeatStep(was, turned, m) && fabsf(m[0] - c) < 1e-5f && fabsf(m[1] - n) < 1e-5f);
        CHECK(fabsf(m[4] + n) < 1e-5f && fabsf(m[5] - c) < 1e-5f && fabsf(m[10] - 1) < 1e-5f);
        const float tiny[12] = {1e-6f, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3};
        CHECK(sqrtf(1e-6f * 1e-6f) == 1e-6f && !mcSeatStep(tiny, now, m)); // a scale of 1e-6 is none
    }
    CHECK(mcEyeSide(1000, 0, 0) == 1000);            // no view told: as it is
    CHECK(mcEyeSide(1000, 1, -1) == 1000);
    CHECK(mcEyeSide(1000, 1, 1) == 1000);
    CHECK(mcEyeSide(1000, 0, 1) == 500);
    CHECK(mcEyeSide(1000, -1, 0.5f) != mcEyeSide(1000, -1, 0.6f));
    CHECK(mcEyeSide(1000, -3, 2) == 834);            // the wider side is the lower one's
    CHECK(mcEyeSide(1000, -2, 3) == 834);
    CHECK(nearly(mcGlassScale(90, 1, 0.5f), 4));
    CHECK(nearly(mcGlassScale(60, 2, 0.25f), 9.23760f));
    CHECK(nearly(mcGlassScale(20, 1.2f, 0.37f), 1.14371f));
}

static void testGlassAim() {
    g_test = "glass aim";
    float r, u;
    const float seat[3] = {0, 0, 0}, ahead[3] = {0, 0, -1};
    mcGlassAim(seat, ahead, 1.2f, &r, &u);
    CHECK(nearly(r, 0) && nearly(u, 0));
    const float f1[3] = {0.5f, 0, -0.8660254f}, f2[3] = {0, 0.3420201f, -0.9396926f}, f3[3] = {0.5f, 0.5f, -0.7071068f},
                f4[3] = {-0.5f, -0.5f, -0.7071068f};
    mcGlassAim(seat, f1, 1.2f, &r, &u);
    CHECK(nearly(r, 30, 1e-3f) && nearly(u, 0, 1e-3f));
    mcGlassAim(seat, f2, 1.2f, &r, &u);
    CHECK(nearly(r, 0, 1e-3f) && nearly(u, 20, 1e-3f));
    mcGlassAim(seat, f3, 1.2f, &r, &u);
    CHECK(nearly(r, 35.2644f, 1e-3f) && nearly(u, 30, 1e-3f));
    mcGlassAim(seat, f4, 1.2f, &r, &u);
    CHECK(nearly(r, -35.2644f, 1e-3f) && nearly(u, -30, 1e-3f));
    // a head off the seat: the point named lies on the glass and on the line of sight, ahead of the head
    const float heads[][3] = {{0.2f, 0, 0}, {0, 0.1f, 0.3f}, {0.3f, -0.2f, -0.4f}, {-0.25f, 0.15f, 0.2f}};
    const float *looks[] = {ahead, f1, f3, f4};
    for (int i = 0; i < 4; ++i)
        for (int k = 0; k < 4; ++k) {
            const float D = 1.1f, *p = heads[i], *f = looks[k];
            mcGlassAim(p, f, D, &r, &u);
            float x[3], q[4];
            mcGlassPose(r, u, D, x, q);
            float d[3] = {x[0] - p[0], x[1] - p[1], x[2] - p[2]};
            float t = mcDot3(d, f);
            CHECK(t > 0.5f && nearly(d[0], t * f[0], 1e-3f) && nearly(d[1], t * f[1], 1e-3f) &&
                  nearly(d[2], t * f[2], 1e-3f));
        }
    const float out[3] = {0, 0, -3},
                right[3] = {1, 0, 0}; // a head outside the glass, looking past it: where the head is
    mcGlassAim(out, right, 1, &r, &u);
    CHECK(nearly(r, 0) && nearly(u, 0));
    const float out2[3] = {-2, 0, -3}; // (the nearest point of its line of sight: 2 m along it)
    mcGlassAim(out2, right, 1, &r, &u);
    CHECK(nearly(r, 0, 1e-3f) && nearly(u, 0));
}

// ---------------------------------------------------------------- the grid of directions
// (a row of memory before and after it: writing or reading past its ends shows)
static struct {
    float before[MC_GW];
    McGrid g;
    float after[MC_GW];
} g_box;
#define g_grid g_box.g
static void gridClear() { memset(&g_box, 0, sizeof g_box); }
static float cell(int c, int r) { return g_grid.d[r * MC_GW + c]; }
static int marked() {
    int n = 0;
    for (int i = 0; i < MC_GW * MC_GH; ++i) n += g_grid.d[i] > 0;
    return n;
}
static bool around() { // nothing written beside the grid
    for (int i = 0; i < MC_GW; ++i)
        if (g_box.before[i] != 0 || g_box.after[i] != 0) return false;
    return true;
}
// a vertex d metres away at the grid's place x, y (cells); after its three coordinates comes something else
static void at(float x, float y, float d, float *p) {
    float q[4];
    mcGlassPose(MC_GAZ0 + x * MC_GSTEP, MC_GEL0 + y * MC_GSTEP, d, p, q);
    p[2] = -p[2]; // ahead
    p[3] = -1;
}

static void testGridMark() {
    g_test = "grid mark";
    gridClear();
    mcGridMark(g_grid, 0, 0, 2), mcGridMark(g_grid, MC_GW - 1, MC_GH - 1, 3), mcGridMark(g_grid, 5, 7, 4);
    CHECK(cell(0, 0) == 2 && cell(MC_GW - 1, MC_GH - 1) == 3 && cell(5, 7) == 4 && marked() == 3);
    mcGridMark(g_grid, -1, 0, 1), mcGridMark(g_grid, MC_GW, 0, 1), mcGridMark(g_grid, 0, -1, 1),
        mcGridMark(g_grid, 0, MC_GH, 1);
    mcGridMark(g_grid, 3, -1, 1), mcGridMark(g_grid, 3, MC_GH, 1), mcGridMark(g_grid, -1, 9, 1),
        mcGridMark(g_grid, MC_GW, 9, 1);
    CHECK(marked() == 3 && around() && cell(0, 0) == 2 && cell(MC_GW - 1, 0) == 0 && cell(0, MC_GH - 1) == 0 &&
          cell(1, 0) == 0);
    mcGridMark(g_grid, 5, 7, 6); // the nearest counts
    CHECK(cell(5, 7) == 4);
    mcGridMark(g_grid, 5, 7, 1.5f);
    CHECK(cell(5, 7) == 1.5f);
    mcGridMark(g_grid, 5, 7, 0.5f), mcGridMark(g_grid, 5, 7, 0.75f);
    CHECK(cell(5, 7) == 0.5f);
}

static void testGridPlace() {
    g_test = "grid place";
    const float ahead[4] = {0, 0, 1, -1}, p[4] = {1, 0.5f, 1, -1}, q[4] = {-0.5f, -1, 2, -1};
    CHECK(mcGridX(ahead) == 40 && mcGridY(ahead) == 25);
    CHECK(nearly(mcGridX(p), 62.5f, 1e-3f) && nearly(mcGridY(p), 34.7356f, 1e-3f));
    CHECK(nearly(mcGridX(q), 32.9819f, 1e-3f) && nearly(mcGridY(q), 12.0615f, 1e-3f));
    CHECK(mcGridSide(1, 1, 3, 2, 2, 1.5f) == 0 && mcGridSide(1, 1, 3, 2, 2, 2) == 1 &&
          mcGridSide(1, 1, 3, 2, 2, 1) == -1);
    CHECK(mcGridSide(1, 1, 3, 2, 5, 3.5f) == 1 && mcGridSide(3, 2, 1, 1, 5, 3.5f) == -1);
}

// the cells a triangle with the corners (cells) x, y must mark: those of its corners and those whose direction it
// covers
static bool covered(const float *x, const float *y) {
    for (int r = 0; r < MC_GH; ++r)
        for (int c = 0; c < MC_GW; ++c) {
            bool want = false;
            for (int k = 0; k < 3; ++k) want = want || (c == (int)floorf(x[k]) && r == (int)floorf(y[k]));
            int pos = 0, neg = 0;
            for (int k = 0; k < 3; ++k) {
                int n = (k + 1) % 3;
                double e = ((double)x[n] - x[k]) * (r - (double)y[k]) - ((double)y[n] - y[k]) * (c - (double)x[k]);
                pos += e > 1e-4, neg += e < -1e-4;
            }
            want = want || !(pos && neg);
            if (want != (cell(c, r) > 0)) {
                printf("   cell %d %d: %s\n", c, r, want ? "not marked" : "marked");
                return false;
            }
        }
    return true;
}

static void testGridTri() {
    g_test = "grid triangle";
    float v[3][4];
    // corners at three different places across and up, given in every order
    const float shapes[][6] = {{30.3f, 41.7f, 36.4f, 20.2f, 23.8f, 27.6f},
                               {50.5f, 55.3f, 60.7f, 10.6f, 14.2f, 12.4f},
                               {20.4f, 20.7f, 21.3f, 30.2f, 36.8f, 33.1f}};
    const int order[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
    for (int s = 0; s < 3; ++s)
        for (int o = 0; o < 6; ++o) {
            float x[3], y[3];
            for (int k = 0; k < 3; ++k)
                x[k] = shapes[s][order[o][k]], y[k] = shapes[s][3 + order[o][k]], at(x[k], y[k], 1 + k, v[k]);
            gridClear();
            mcGridTri(g_grid, v[0], v[1], v[2]);
            CHECK(covered(x, y) && marked() > (s == 2 ? 3 : 8));
            CHECK(nearly(cell((int)x[0], (int)y[0]), 2)); // the mean distance of its corners
        }
    // a small one within a cell: that cell alone
    gridClear();
    at(45.2f, 27.2f, 1, v[0]), at(45.6f, 27.2f, 2, v[1]), at(45.2f, 27.7f, 6, v[2]);
    mcGridTri(g_grid, v[0], v[1], v[2]);
    CHECK(marked() == 1 && nearly(cell(45, 27), 3.0f));
    // corners in three cells, no cell's direction inside
    gridClear();
    at(29.75f, 19.75f, 2, v[0]), at(30.2f, 19.75f, 2, v[1]), at(29.75f, 20.2f, 2, v[2]);
    mcGridTri(g_grid, v[0], v[1], v[2]);
    CHECK(marked() == 3 && cell(29, 19) > 0 && cell(30, 19) > 0 && cell(29, 20) > 0);
    // its edges count: one straight up at 0 degrees, one corner straight ahead
    gridClear();
    const float t0[4] = {0, -0.2f, 1, -1}, t1[4] = {0, 0.2f, 1, -1}, t2[4] = {0.2f, 0, 1, -1};
    mcGridTri(g_grid, t0, t1, t2);
    CHECK(cell(40, 25) > 0 && cell(40, 20) > 0 && cell(40, 30) > 0 && cell(45, 25) > 0 && cell(42, 22) > 0 &&
          cell(42, 27) > 0);
    CHECK(cell(39, 25) == 0 && cell(40, 31) == 0 && cell(40, 18) == 0 && cell(46, 25) == 0 && cell(44, 22) == 0 &&
          cell(44, 28) == 0);
    // one with a corner beside or behind the seat: left out, whichever corner it is
    const float s0[4] = {0.3f, 0, 1, -1}, s1[4] = {0.3f, 0.3f, 1, -1}, s2[4] = {1, 0, 0.05f, -1},
                s3[4] = {1, 0, -1, -1}, s4[4] = {1, 0, 0.06f, -1};
    const float s5[4] = {0.3f, 0, 0.06f, 1}, s6[4] = {0.3f, 0.02f, 0.06f, 1}, s7[4] = {0.31f, 0, 0.06f, 1};
    gridClear();
    mcGridTri(g_grid, s0, s1, s2), mcGridTri(g_grid, s0, s3, s1), mcGridTri(g_grid, s3, s0, s1),
        mcGridTri(g_grid, s2, s0, s1), mcGridTri(g_grid, s0, s2, s1);
    CHECK(marked() == 0);
    mcGridTri(g_grid, s0, s1, s4);
    CHECK(marked() > 3);
    gridClear();
    mcGridTri(g_grid, s5, s6, s7); // all three just ahead
    CHECK(marked() > 0);
    // one reaching out of the grid: what lies inside it is marked, nothing beside it
    gridClear();
    at(75.3f, 45.3f, 1, v[0]), at(82.5f, 45.3f, 1, v[1]), at(75.3f, 54.0f, 1, v[2]);
    mcGridTri(g_grid, v[0], v[1], v[2]);
    CHECK(cell(76, 46) > 0 && cell(79, 46) > 0 && cell(76, 49) > 0 && marked() > 10 && around());
    gridClear();
    at(-3.3f, -2.6f, 3, v[0]), at(4.4f, 1.3f, 1, v[1]), at(1.2f, 4.5f, 1, v[2]);
    mcGridTri(g_grid, v[0], v[1], v[2]);
    CHECK(cell(0, 0) > 0 && cell(2, 1) > 0 && marked() > 5 && around());
}

static void testGridCells() {
    g_test = "grid cells";
    int q[4];
    mcGridCells(0, 0, 4, 2, q); // -2..2 right, -1..1 up
    CHECK(q[0] == 39 && q[1] == 24 && q[2] == 41 && q[3] == 25);
    mcGridCells(-21, 11, 6, 10, q); // -24..-18, 6..16
    CHECK(q[0] == 28 && q[1] == 28 && q[2] == 31 && q[3] == 33);
    mcGridCells(31, -19, 3, 5, q); // 29.5..32.5, -21.5..-16.5
    CHECK(q[0] == 54 && q[1] == 14 && q[2] == 56 && q[3] == 16);
}

static void testGridFree() {
    g_test = "grid free";
    gridClear();
    CHECK(mcGridFree(g_grid, 0, 0, 20, 10));
    CHECK(mcGridFree(g_grid, -69, -44, 20, 10) && mcGridFree(g_grid, 69, 44, 19, 9)); // up to the grid's edges
    CHECK(!mcGridFree(g_grid, -71, 0, 20, 10) && !mcGridFree(g_grid, 71, 0, 20, 10) &&
          !mcGridFree(g_grid, 0, -46, 20, 10) && !mcGridFree(g_grid, 0, 46, 20, 10));
    const int in[][2] = {
        {35, 22}, {45, 22}, {35, 27}, {45, 27}, {40, 25}}; // the corner cells of -10..10 x -5..5, and one inside
    for (int i = 0; i < 5; ++i) {
        gridClear();
        mcGridMark(g_grid, in[i][0], in[i][1], 1);
        CHECK(!mcGridFree(g_grid, 0, 0, 20, 10));
    }
    const int out[][2] = {{34, 25}, {46, 25}, {40, 21}, {40, 28}}; // the cells just outside
    gridClear();
    for (int i = 0; i < 4; ++i) mcGridMark(g_grid, out[i][0], out[i][1], 1);
    CHECK(mcGridFree(g_grid, 0, 0, 20, 10));
}

static void testGridRim() {
    g_test = "grid rim";
    gridClear();
    CHECK(mcGridRim(g_grid, 0, 0, 20, 10) == 0);
    mcGridMark(g_grid, 32, 19, 2), mcGridMark(g_grid, 48, 30, 4); // three cells out from the corners 35 22 and 45 27
    CHECK(nearly(mcGridRim(g_grid, 0, 0, 20, 10), 3));
    mcGridMark(g_grid, 31, 25, 9), mcGridMark(g_grid, 49, 25, 9), mcGridMark(g_grid, 40, 18, 9),
        mcGridMark(g_grid, 40, 31, 9); // four out
    CHECK(nearly(mcGridRim(g_grid, 0, 0, 20, 10), 3));
    mcGridMark(g_grid, 40, 25, 6); // in it
    CHECK(nearly(mcGridRim(g_grid, 0, 0, 20, 10), 4));
    // at the grid's corners: what there is of the rim, nothing from beside the grid or from the row above
    gridClear();
    for (int i = 0; i < MC_GW; ++i) g_box.before[i] = g_box.after[i] = 100;
    mcGridMark(g_grid, 0, 0, 5), mcGridMark(g_grid, MC_GW - 1, MC_GH - 1, 7), mcGridMark(g_grid, MC_GW - 1, 0, 1);
    mcGridMark(g_grid, 0, 3, 50), mcGridMark(g_grid, 0, MC_GH - 3, 60);
    CHECK(nearly(mcGridRim(g_grid, 75, 45, 4, 4), 7));
    CHECK(nearly(mcGridRim(g_grid, 75, -46, 4, 4), 1));
    CHECK(nearly(mcGridRim(g_grid, -76, 45, 4, 4), 60));
    CHECK(nearly(mcGridRim(g_grid, -76, -46, 4, 4), 27.5f)); // (5 and 50)
}

static void testGridFit() {
    g_test = "grid fit";
    gridClear();
    float r = 99, u = 99;
    CHECK(mcGridFit(g_grid, 20, 10, 7.1f, -2.9f, 1000, nullptr, 0, &r, &u) && r == 8 &&
          u == -2); // open everywhere: the nearest direction of the grid
    CHECK(mcGridFit(g_grid, 20, 10, 6.9f, -3.1f, 1000, nullptr, 0, &r, &u) && r == 6 && u == -4);
    CHECK(mcGridFit(g_grid, 20, 10, 7, -3, 1000, nullptr, 0, &r, &u) && r == 6 &&
          u == -4); // between four: the first met
    CHECK(mcGridFit(g_grid, 20, 10, -200, 0, 1000, nullptr, 0, &r, &u) && r == -70 &&
          u == 0); // wanted outside: the edge
    CHECK(mcGridFit(g_grid, 20, 10, 0, 200, 1000, nullptr, 0, &r, &u) && r == 0 && u == 44);
    CHECK(mcGridFit(g_grid, 2, 2, -200, -200, 1000, nullptr, 0, &r, &u) && r == -78 &&
          u == -48); // the grid's second row and column
    CHECK(mcGridFit(g_grid, 2, 2, 200, 200, 1000, nullptr, 0, &r, &u) && r == 78 && u == 48); // and its last
    // places taken beside it: clear of them, touching them
    const float left[][4] = {{-30, -60, 0, 60}}, right[][4] = {{0, -60, 30, 60}};
    CHECK(mcGridFit(g_grid, 20, 10, -10, 0, 1000, left, 1, &r, &u) && r == 10 && u == 0);
    CHECK(mcGridFit(g_grid, 20, 10, 10, 0, 1000, right, 1, &r, &u) && r == -10 && u == 0);
    // a post right of where it is wanted: left of it
    for (int row = 0; row < MC_GH; ++row) mcGridMark(g_grid, 44, row, 1.5f);
    CHECK(mcGridFit(g_grid, 20, 10, 8, 0, 1000, nullptr, 0, &r, &u) && r == -4 && u == 0);
    CHECK(mcGridFit(g_grid, 20, 10, 14, 0, 1000, nullptr, 0, &r, &u) && r == 20 && u == 0); // nearer to its other side
    // places taken above and below
    const float taken[][4] = {{-30, -10, 0, 10}, {-100, 12, 100, 14}, {-100, -22, 100, -12}};
    CHECK(mcGridFit(g_grid, 20, 10, -10, 1, 1000, taken, 1, &r, &u) && r == -10 && u == 16);
    CHECK(mcGridFit(g_grid, 20, 10, -10, -1, 1000, taken, 1, &r, &u) && r == -10 && u == -16);
    CHECK(mcGridFit(g_grid, 20, 10, -10, 1, 1000, taken, 2, &r, &u) && r == -10 && u == -16); // above it the second
    CHECK(mcGridFit(g_grid, 20, 10, -10, 1, 1000, taken, 3, &r, &u) && r == -10 &&
          u == 20); // below it the third: above the second
    CHECK(mcGridFit(g_grid, 20, 4, -10, 12, 1000, taken, 1, &r, &u) && r == -10 && u == 12); // touching is clear
    // no farther than its reach
    const float mid[][4] = {{-11, -6, 11, 6}};
    gridClear();
    CHECK(mcGridFit(g_grid, 20, 10, 0, 0, 12.1f, mid, 1, &r, &u) && r == 0 && u == -12);
    r = u = 99;
    CHECK(!mcGridFit(g_grid, 20, 10, 0, 0, 12, mid, 1, &r, &u) && r == 99 && u == 99);
    for (int row = 0; row < MC_GH; ++row) mcGridMark(g_grid, 44, row, 1.5f);
    // nowhere: too large for the grid, or mesh in every fourth row
    r = u = 99;
    CHECK(!mcGridFit(g_grid, 20, 102, 0, 0, 1000, nullptr, 0, &r, &u) && r == 99 && u == 99);
    for (int row = 0; row < MC_GH; row += 4)
        for (int col = 0; col < MC_GW; ++col) mcGridMark(g_grid, col, row, 1);
    CHECK(!mcGridFit(g_grid, 20, 10, 0, 0, 1000, nullptr, 0, &r, &u));
    CHECK(mcGridFit(g_grid, 4, 4, 0, 0, 1000, nullptr, 0, &r, &u));
}

static void testSeat() {
    McSeat s = {};
    // the game's cockpit in every frame: inside, whatever the head does
    for (int i = 0; i < 20; ++i) mcSeatStep(s, 200, i & 1);
    CHECK(!s.outside && s.misses == 0);
    // looking away, no cockpit of the game's: nothing is concluded
    for (int i = 0; i < 20; ++i) mcSeatStep(s, 0, false);
    CHECK(!s.outside && s.misses == 0);
    // looking ahead without it: outside with the fifth such frame, not before
    for (int i = 0; i < MC_OUTSIDE_FRAMES - 1; ++i) mcSeatStep(s, 0, true);
    CHECK(!s.outside && s.misses == MC_OUTSIDE_FRAMES - 1);
    mcSeatStep(s, 0, false); // (a look to the side in between does not count, and does not start anew)
    CHECK(!s.outside && s.misses == MC_OUTSIDE_FRAMES - 1);
    mcSeatStep(s, 0, true);
    CHECK(s.outside && s.misses == MC_OUTSIDE_FRAMES);
    mcSeatStep(s, 0, true), mcSeatStep(s, 0, true);
    CHECK(s.outside && s.misses == MC_OUTSIDE_FRAMES); // (the count does not run on)
    // outside it stays while the head looks away
    mcSeatStep(s, 0, false);
    CHECK(s.outside);
    // a few triangles near the camera (the mech's hull at the picture's edge) are not the cockpit
    mcSeatStep(s, MC_COCKPIT_TRIS - 1, true);
    CHECK(s.outside && s.misses == MC_OUTSIDE_FRAMES);
    // one frame with the cockpit: inside again, and the count starts anew
    mcSeatStep(s, MC_COCKPIT_TRIS, false);
    CHECK(!s.outside && s.misses == 0);
    // a little of the cockpit says nothing: no miss, and a count begun is not taken back
    mcSeatStep(s, MC_COCKPIT_TRIS - 1, true);
    CHECK(!s.outside && s.misses == 0);
    mcSeatStep(s, MC_NO_COCKPIT_TRIS, true);
    CHECK(!s.outside && s.misses == 0);
    mcSeatStep(s, MC_NO_COCKPIT_TRIS - 1, true);
    CHECK(!s.outside && s.misses == 1);
    // the game handed its cockpit's shape on: inside, however little of it is in the picture (a look up out of
    // the Raven's low cockpit leaves two triangles or none)
    McSeat r = {};
    for (int i = 0; i < 200; ++i) mcSeatStep(r, mcSeatTris(i & 1 ? 2 : 0, true), true);
    CHECK(!r.outside && r.misses == 0);
    // without the shape the same frames are the view from outside
    for (int i = 0; i < MC_OUTSIDE_FRAMES; ++i) mcSeatStep(r, mcSeatTris(i & 1 ? 2 : 0, false), true);
    CHECK(r.outside);
    // and the shape brings the seat back at once
    mcSeatStep(r, mcSeatTris(0, true), true);
    CHECK(!r.outside && r.misses == 0);
    CHECK(mcSeatTris(200, false) == 200 && mcSeatTris(200, true) == 200 && mcSeatTris(5, false) == 5);
    // which draw is the game's cockpit's
    CHECK(mcCockpitDraw(10, false, false) && !mcCockpitDraw(9, false, false));
    CHECK(mcCockpitDraw(MC_FEW_COCKPIT_TRIS, true, false) && !mcCockpitDraw(MC_FEW_COCKPIT_TRIS - 1, true, false));
    CHECK(mcCockpitDraw(1, false, true) && mcCockpitDraw(2, true, true) && !mcCockpitDraw(0, true, true));
    mcSeatStep(s, MC_NO_COCKPIT_TRIS, true);
    CHECK(!s.outside && s.misses == 1);
    // ... so frames with nothing need not follow each other, as long as the cockpit is not seen in between
    for (int i = 0; i < MC_OUTSIDE_FRAMES - 1; ++i) mcSeatStep(s, 0, true), mcSeatStep(s, 10, true);
    CHECK(s.outside);
}

static void testSheet() {
    // hardly there: no sheet, whatever its colour
    CHECK(mcSheet(0, 0, 0, 0) == MC_SHEET_NONE);
    CHECK(mcSheet(MC_SHEET_ALPHA - 1, 0, 0, 0) == MC_SHEET_NONE);
    CHECK(mcSheet(MC_SHEET_ALPHA - 1, 7, 0, 0) == MC_SHEET_COLOUR);
    // the menu's sheet is told while it fades in, from the least alpha a point can show
    CHECK(mcSheet(MC_SHEET_ALPHA - 1, 0, 0, 7) == MC_SHEET_MENU);
    CHECK(mcSheet(MC_SHEET_MIN, 0, 0, 1) == MC_SHEET_MENU);
    CHECK(mcSheet(MC_SHEET_MIN - 1, 0, 0, 1) == MC_SHEET_NONE);
    // blue, but not alone: no sheet of ours - and no fade, though red and green are black against the alpha
    CHECK(mcSheet(255, 5, 0, 17) == MC_SHEET_COLOUR);
    CHECK(mcSheet(32, 1, 0, 2) == MC_SHEET_FADE); // (blue at a sixteenth of the alpha is still black)
    // black: a fade, from the least alpha that counts
    CHECK(mcSheet(MC_SHEET_ALPHA, 0, 0, 0) == MC_SHEET_FADE);
    CHECK(mcSheet(255, 0, 0, 0) == MC_SHEET_FADE);
    // a colour up to a sixteenth of the alpha is still black - each of the three
    CHECK(mcSheet(16, 1, 0, 0) == MC_SHEET_FADE);
    CHECK(mcSheet(16, 0, 1, 0) == MC_SHEET_FADE);
    CHECK(mcSheet(16, 0, 0, 1) == MC_SHEET_FADE);
    CHECK(mcSheet(255, 15, 15, 15) == MC_SHEET_FADE);
    // more than that is a colour: red or green alone are no sheet of ours, blue alone is the menu's
    CHECK(mcSheet(16, 2, 0, 0) == MC_SHEET_COLOUR);
    CHECK(mcSheet(16, 0, 2, 0) == MC_SHEET_COLOUR);
    CHECK(mcSheet(16, 0, 0, 2) == MC_SHEET_MENU);
    CHECK(mcSheet(128, 0, 0, 59) == MC_SHEET_MENU);   // (as measured: the paused battle's sheet)
    CHECK(mcSheet(255, 0, 60, 0) == MC_SHEET_COLOUR); // (light amplification)
    // blue alone: red and green each at most a quarter of it
    CHECK(mcSheet(255, 5, 0, 20) == MC_SHEET_MENU);
    CHECK(mcSheet(255, 0, 5, 20) == MC_SHEET_MENU);
    CHECK(mcSheet(255, 6, 0, 20) == MC_SHEET_COLOUR);
    CHECK(mcSheet(255, 0, 6, 20) == MC_SHEET_COLOUR);
    CHECK(mcSheet(255, 20, 0, 20) == MC_SHEET_COLOUR);
    CHECK(mcSheet(255, 0, 20, 20) == MC_SHEET_COLOUR);
    // a coloured sheet hardly there is one all the same (the menu's sheet fades in from nothing)
    CHECK(mcSheet(MC_SHEET_MIN, 1, 0, 0) == MC_SHEET_COLOUR && mcSheet(MC_SHEET_MIN, 0, 1, 0) == MC_SHEET_COLOUR);
    CHECK(mcSheet(MC_SHEET_MIN - 1, 1, 1, 0) == MC_SHEET_NONE);
    CHECK(mcSheet(128, 64, 73, 74) == MC_SHEET_COLOUR); // (as measured: the jungle's)
    // whose it is: blue the menu's always; coloured the menu's after an opening Esc and for as long as it lasts,
    // after a closing one only for a while; anything else never
    for (int was = 0; was < 2; ++was)
        for (int opens = 0; opens < 2; ++opens)
            for (int lately = 0; lately < 2; ++lately) {
                CHECK(mcSheetIsMenu(MC_SHEET_MENU, was, opens, lately));
                CHECK(!mcSheetIsMenu(MC_SHEET_NONE, was, opens, lately));
                CHECK(!mcSheetIsMenu(MC_SHEET_FADE, was, opens, lately));
                bool menu = opens ? was || lately : was && lately;
                CHECK(mcSheetIsMenu(MC_SHEET_COLOUR, was, opens, lately) == menu);
            }
    CHECK(mcSheetIsMenu(MC_SHEET_COLOUR, false, true, true) && !mcSheetIsMenu(MC_SHEET_COLOUR, false, true, false));
    CHECK(mcSheetIsMenu(MC_SHEET_COLOUR, true, true, false) && mcSheetIsMenu(MC_SHEET_COLOUR, true, false, true));
    CHECK(!mcSheetIsMenu(MC_SHEET_COLOUR, true, false, false) && !mcSheetIsMenu(MC_SHEET_COLOUR, false, false, true));
}

static void testCockpitFile() {
    // a monitor's number: n + 1 for 0 .. screens - 1
    CHECK(mcScreen("0", 8) == 1);
    CHECK(mcScreen("7", 8) == 8);
    CHECK(mcScreen("9", 12) == 10);
    CHECK(mcScreen("12", 20) == 13);
    CHECK(mcScreen("5", 5) == 0); // (from `screens` on: none)
    CHECK(mcScreen("8", 8) == 0);
    // no number, or a sign before it - the number below zero that read before the table
    CHECK(mcScreen("", 8) == 0);
    CHECK(mcScreen("-5", 8) == 0);
    CHECK(mcScreen("+1", 8) == 0);
    CHECK(mcScreen("x", 8) == 0);
    CHECK(mcScreen("/", 8) == 0); // (the letters beside the digits)
    CHECK(mcScreen(":", 8) == 0);
    CHECK(mcScreen(":", 20) == 0); // (the letter after '9' is no ten)
    // what follows the digits does not count; of many digits the first three (so the number cannot run over)
    CHECK(mcScreen("3 left", 8) == 4);
    CHECK(mcScreen("1234", 2000) == 124);
    CHECK(mcScreen("99999999999999999999", 8) == 0);

    // a cockpit's name
    CHECK(mcNameOk(L"a"));
    CHECK(mcNameOk(L"madcat"));
    CHECK(mcNameOk(L"mad cat"));
    CHECK(mcNameOk(L"mad.cat_2-b"));
    CHECK(!mcNameOk(L""));
    CHECK(!mcNameOk(L"/"));
    CHECK(!mcNameOk(L"..\\..\\Windows\\win"));
    CHECK(!mcNameOk(L".."));
    CHECK(!mcNameOk(L"a..b"));
    CHECK(mcNameOk(L".a.b.")); // (single dots are a name's)
    const wchar_t *bad[] = {L"a\\b",
                            L"a/b",
                            L"c:a",
                            L"a*",
                            L"a?",
                            L"a\"b",
                            L"a<b",
                            L"a>b",
                            L"a|b",
                            L"a\x1f"
                            L"b",
                            L"a\tb"};
    for (const wchar_t *b : bad) CHECK(!mcNameOk(b));
    wchar_t n63[65];
    for (int i = 0; i < 64; ++i) n63[i] = L'x';
    n63[64] = 0;
    CHECK(!mcNameOk(n63)); // 64 letters
    n63[63] = 0;
    CHECK(mcNameOk(n63)); // 63

    // a part's size
    CHECK(mcGroupBytes(10, 30, 4, 2) == 10 * 32 + 30 * 4 + 4 * 4 * 6 + 2 * 2 * 6);
    CHECK(mcGroupBytes(10, 30, 4, 0) == 320 + 120 + 96); // (no second picture)
    CHECK(mcGroupBytes(1, 3, 1, 0) == 32 + 12 + 6);      // the least
    CHECK(mcGroupBytes(MC_GROUP_VERTS, MC_GROUP_INDICES, MC_GROUP_TEX, MC_GROUP_TEX) ==
          MC_GROUP_VERTS * 32u + MC_GROUP_INDICES * 4u + 2u * MC_GROUP_TEX * MC_GROUP_TEX * 6u); // the most
    CHECK(mcGroupBytes(0, 30, 4, 2) == 0);
    CHECK(mcGroupBytes(MC_GROUP_VERTS + 1, 30, 4, 2) == 0);
    CHECK(mcGroupBytes(10, 2, 4, 2) == 0);
    CHECK(mcGroupBytes(10, MC_GROUP_INDICES + 1, 4, 2) == 0);
    CHECK(mcGroupBytes(10, 30, 0, 2) == 0);
    CHECK(mcGroupBytes(10, 30, MC_GROUP_TEX + 1, 2) == 0);
    CHECK(mcGroupBytes(10, 30, 4, MC_GROUP_TEX + 1) == 0);
}

// ---------------------------------------------------------------- the right eye's view from the left eye's
static bool nearlyD(double a, double b, double eps = 1e-12) { return fabs(a - b) <= eps; }
static bool sameM4(const McM4 &a, const double *want, double eps = 1e-12) {
    for (int i = 0; i < 16; ++i)
        if (!nearlyD(a.m[i], want[i], eps)) return false;
    return true;
}
static void testM4() {
    g_test = "m4";
    const McM4 a = {{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}},
               b = {{2, 0, 1, 3, 1, 3, 0, -2, 0, 1, 2, 5, 4, -1, 3, 1}};
    const double ab[16] = {20, 5, 19, 18, 48, 17, 43, 46, 76, 29, 67, 74, 104, 41, 91, 102},
                 ba[16] = {50, 56, 62, 68, -10, -8, -6, -4, 88, 96, 104, 112, 39, 46, 53, 60};
    CHECK(sameM4(mcM4Mul(a, b), ab, 0));
    CHECK(sameM4(mcM4Mul(b, a), ba, 0));
    const float c[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    const double c4[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 0, 0, 0, 1};
    CHECK(sameM4(mcM4From34(c), c4, 0));
    const float x[3] = {1, 2, 3}, y[3] = {4, -5, 6};
    CHECK(mcDot3d(x, y) == 12);
    // the largest difference, whichever way and wherever
    McM4 d = a;
    CHECK(mcM4Apart(a, d) == 0);
    d.m[0] += 0.5, d.m[7] -= 2, d.m[15] += 1;
    CHECK(mcM4Apart(a, d) == 2 && mcM4Apart(d, a) == 2);
    d = a, d.m[15] += 3;
    CHECK(mcM4Apart(a, d) == 3);
    d = a, d.m[0] -= 4;
    CHECK(mcM4Apart(a, d) == 4);
    // floats times doubles, either way round
    float f[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16},
          g[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    float f17[18], g17[18]; // nothing is written before or past the sixteen
    f17[0] = g17[0] = f17[17] = g17[17] = -77;
    memcpy(f17 + 1, f, sizeof f), memcpy(g17 + 1, g, sizeof g);
    mcM4Left(b, f17 + 1), mcM4Right(b, g17 + 1);
    for (int i = 0; i < 16; ++i) CHECK(f17[i + 1] == (float)ba[i] && g17[i + 1] == (float)ab[i]);
    CHECK(f17[0] == -77 && g17[0] == -77 && f17[17] == -77 && g17[17] == -77);
    float kf[16], af[16], ff[18];
    ff[0] = ff[17] = -77;
    for (int i = 0; i < 16; ++i) kf[i] = (float)b.m[i], af[i] = (float)a.m[i];
    mcM4MulF(kf, af, ff + 1);
    for (int i = 0; i < 16; ++i) CHECK(ff[i + 1] == (float)ba[i]);
    CHECK(ff[0] == -77 && ff[17] == -77);
    float pt[4] = {2, 3, 5, -77};
    const McM4 aff = {{2, 7, 1, 10, 4, 3, 6, 20, 1, 8, 9, 30, 9, 9, 9, 9}};
    mcM4Point(aff, pt);
    CHECK(pt[0] == 40 && pt[1] == 67 && pt[2] == 101 && pt[3] == -77);
}
static void testM4Inv() {
    g_test = "m4Inv";
    const McM4 m = {{2, 1, 0, 3, 1, 1, 0, -2, 0, 0, 1, 5, 0, 0, 0, 1}},
               m2 = {{0, 1, 0, 1, 1, 0, 0, 2, 0, 0, 2, 4, 0, 0, 0, 1}},
               g = {{1, 2, 0, 1, 0, 1, 3, 2, 2, 0, 1, -3, 0, 0, 0, 1}};
    const double mi[16] = {1, -1, 0, -5, -1, 2, 0, 7, 0, 0, 1, -5, 0, 0, 0, 1},
                 m2i[16] = {0, 1, 0, -2, 1, 0, 0, -1, 0, 0, 0.5, -2, 0, 0, 0, 1},
                 gi[16] = {0.076923076923076927,
                           -0.15384615384615385,
                           0.46153846153846156,
                           1.6153846153846154,
                           0.46153846153846156,
                           0.076923076923076927,
                           -0.23076923076923078,
                           -1.3076923076923077,
                           -0.15384615384615385,
                           0.30769230769230771,
                           0.076923076923076927,
                           -0.23076923076923078,
                           0,
                           0,
                           0,
                           1};
    McM4 o;
    CHECK(mcM4InvAffine(m, &o) && sameM4(o, mi, 0));
    CHECK(mcM4InvAffine(m2, &o) && sameM4(o, m2i, 0)); // (a negative determinant)
    CHECK(mcM4InvAffine(g, &o) && sameM4(o, gi));
    const double id[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    CHECK(sameM4(mcM4Mul(g, o), id) && sameM4(mcM4Mul(o, g), id));
    // none: flat; and just under the limit - at it there is one
    McM4 flat = {{1, 2, 3, 0, 2, 4, 6, 0, 0, 0, 1, 0, 0, 0, 0, 1}},
         keep = {{7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7}};
    o = keep;
    CHECK(!mcM4InvAffine(flat, &o) && sameM4(o, keep.m, 0));
    McM4 tiny = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, MC_DET_MIN, 0, 0, 0, 0, 1}};
    CHECK(mcM4InvAffine(tiny, &o) && o.m[10] == 1 / MC_DET_MIN);
    tiny.m[10] = -MC_DET_MIN;
    CHECK(mcM4InvAffine(tiny, &o) && o.m[10] == -1 / MC_DET_MIN);
    tiny.m[10] = MC_DET_MIN / 2;
    CHECK(!mcM4InvAffine(tiny, &o));
    tiny.m[10] = -MC_DET_MIN / 2;
    CHECK(!mcM4InvAffine(tiny, &o));
}
static void testProj() {
    g_test = "proj";
    float w[16] = {0.25, 1.5, 0, -8.25, -0.5, 0, 2, -12.5, 0.125, 0, 0, 0.375, 1, 0, 0, -3};
    McProj p = mcProjFrom(w);
    CHECK(p.ok && p.p00 == 1.5 && p.p11 == 2 && p.j0 == 0.25 && p.j1 == -0.5 && p.a == 0.125 && p.b == 0.75);
    const double pm[16] = {1.5, 0, 0.25, 0, 0, 2, -0.5, 0, 0, 0, 0.125, 0.75, 0, 0, 1, 0};
    const double id[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    CHECK(sameM4(mcProjM(p), pm, 0));
    CHECK(sameM4(mcM4Mul(mcProjM(p), mcProjInv(p)), id) && sameM4(mcM4Mul(mcProjInv(p), mcProjM(p)), id));
    const McProj q = {2, 4, 0.5, -0.25, 0.125, 0.5, true};
    const double qi[16] = {0.5, 0, 0, -0.25, 0, 0.25, 0, 0.0625, 0, 0, 0, 1, 0, 0, 2, -0.25};
    CHECK(sameM4(mcProjInv(q), qi, 0));
    // not a world -> clip matrix: the w row is no unit vector (at the limit it still is one)
    float v[16];
    memcpy(v, w, sizeof v), v[12] = 1 + (float)MC_PROJ_UNIT;
    CHECK(mcProjFrom(v).ok);
    v[12] = 1 + 2 * (float)MC_PROJ_UNIT;
    CHECK(!mcProjFrom(v).ok && mcProjFrom(v).p00 == 0);
    v[12] = 1 - (float)MC_PROJ_UNIT;
    CHECK(mcProjFrom(v).ok);
    v[12] = 1 - 2 * (float)MC_PROJ_UNIT;
    CHECK(!mcProjFrom(v).ok);
    // scales and the near term at their limits: not enough; just above: enough
    const float lim = (float)MC_PROJ_MIN, nearLim = (float)MC_PROJ_NEAR;
    float u[16] = {0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0};
    CHECK(mcProjFrom(u).ok && mcProjFrom(u).p00 == 1 && mcProjFrom(u).p11 == 1 && mcProjFrom(u).b == 1);
    u[1] = lim;
    CHECK(!mcProjFrom(u).ok);
    u[1] = lim * 1.5f;
    CHECK(mcProjFrom(u).ok);
    u[1] = 1, u[6] = lim;
    CHECK(!mcProjFrom(u).ok);
    u[6] = lim * 1.5f;
    CHECK(mcProjFrom(u).ok);
    u[6] = 1, u[11] = nearLim;
    CHECK(!mcProjFrom(u).ok);
    u[11] = 0.0001220703125f; // (2^-13, whatever the constant says)
    CHECK(!mcProjFrom(u).ok);
    u[11] = 0.000123f;
    CHECK(mcProjFrom(u).ok);
    u[11] = -nearLim;
    CHECK(!mcProjFrom(u).ok);
    u[11] = nearLim * 1.5f;
    CHECK(mcProjFrom(u).ok);
    u[11] = -nearLim * 1.5f;
    CHECK(mcProjFrom(u).ok && mcProjFrom(u).b < 0);
}
static void testEyeStep() {
    g_test = "eyeStep";
    const float r0[9] = {0, -1, 0, 1, 0, 0, 0, 0, 1}, r1[9] = {1, 0, 0, 0, 0, -1, 0, 1, 0}, t0[3] = {1, 2, 3},
                t1[3] = {0.5, -1, 4};
    const double h[16] = {0, -1, 0, 0.5, 0, 0, 1, -1, -1, 0, 0, -3, 0, 0, 0, 1};
    CHECK(sameM4(mcEyeStep(r0, t0, r1, t1), h, 0));
    const double id[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    CHECK(sameM4(mcEyeStep(r0, t0, r0, t0), id, 0)); // one eye: no step
}
static void testStereo() {
    g_test = "stereo";
    const McProj p = {1.5, 2, 0.25, -0.5, 0.125, 0.75, true};
    const float c0[12] = {0, 0, 1, 100, 1, 0, 0, 20, 0, 1, 0, -50},
                c1[12] = {-0.28, 0, 0.96, 99.984375, 0.96, 0, 0.28, 20.0625, 0, 1, 0, -49.96875};
    const McM4 hv = {{0.96000000000000008, 0, -0.28000000000000008, -0.064375000000000002, 0, 1, 0, -0.03125,
                      0.28000000000000008, 0, 0.95999999999999996, -0.0025000000000000044, 0, 0, 0, 1}};
    const double kc[16] = {1.0066666666666668,    0, -0.12958333333333333,   -0.41546875000000022,
                           -0.093333333333333351, 1, -0.081666666666666665,  0.053541666666666668,
                           0.023333333333333338,  0, 0.99958333333333327,    -0.010781249999999985,
                           0.1866666666666667,    0, -0.0033333333333333392, 0.91374999999999995};
    const double kci[16] = {0.91333333333333322,
                            0,
                            0.11979166666666666,
                            0.41669270833333344,
                            0.093333333333333338,
                            1,
                            0.09375,
                            -0.015052083333333299,
                            -0.023333333333333334,
                            0,
                            0.99739583333333326,
                            0.001158854166666665,
                            -0.18666666666666668,
                            0,
                            -0.020833333333333332,
                            1.0092708333333333};
    const double kct[16] = {
        1.0066666666666668,   0, 0, -0.43166666666666687,  -0.093333333333333351, 1, 0, 0.043333333333333335,
        0.023333333333333338, 0, 1, -0.010833333333333327, 0.1866666666666667,    0, 0, 0.91333333333333333};
    const double kw[16] = {0.95999999999999996,
                           0.28000000000000008,
                           0,
                           -1.602499999999992,
                           -0.28000000000000008,
                           0.96000000000000008,
                           0,
                           28.735624999999999,
                           0,
                           0,
                           1,
                           -0.03125,
                           0,
                           0,
                           0,
                           1};
    const double kwi[16] = {0.95999999999999996,
                            -0.28000000000000003,
                            0,
                            9.5843750000000085,
                            0.28000000000000003,
                            0.95999999999999996,
                            0,
                            -27.137500000000003,
                            0,
                            0,
                            1,
                            0.03125,
                            0,
                            0,
                            0,
                            1};
    McStereo s;
    CHECK(mcStereo(p, hv, c0, c1, &s));
    CHECK(sameM4(s.kc, kc, 1e-9) && sameM4(s.kcInv, kci, 1e-9) && sameM4(s.kcTurn, kct, 1e-9));
    CHECK(sameM4(s.kw, kw, 1e-4) && sameM4(s.kwInv, kwi, 1e-4));
    // the two ways to the right eye's world -> clip matrix meet
    const McM4 w = {{0.25, 1.5, 0, -55, -0.5, 0, 2, 150, 0.125, 0, 0, -11.75, 1, 0, 0, -100}};
    CHECK(mcM4Apart(mcM4Mul(s.kc, w), mcM4Mul(w, s.kw)) < 1e-4);
    // none without a projection, or with a matrix that has no inverse
    McProj bad = p;
    bad.ok = false;
    CHECK(!mcStereo(bad, hv, c0, c1, &s));
    McM4 flat = hv;
    for (int i = 0; i < 12; ++i) flat.m[i] = 0;
    CHECK(!mcStereo(p, flat, c0, c1, &s));
    const float zero[12] = {};
    CHECK(!mcStereo(p, hv, zero, c1, &s));
    CHECK(!mcStereo(p, hv, c0, zero, &s));
}

// ---------------------------------------------------------------- which way the right eye is made
// n frames of one length and wait; the last step's answer, and that every step before it said "nothing"
static int autoRun(McAuto &a, int n, double frame, double wait, double pass = 0) {
    int r = MC_AUTO_NONE;
    for (int i = 0; i < n; ++i) {
        if (r != MC_AUTO_NONE) return -1;
        r = mcAutoStep(a, frame, wait, pass);
    }
    return r;
}
static void testAuto() {
    g_test = "auto";
    // a battle begins with replay, and a rest
    McAuto a = mcAutoStart();
    CHECK(a.replay && !a.trying && a.rest == MC_AUTO_START && a.n == 0 && a.sum == 0 && a.waits == 0 && a.pause == 0);
    CHECK(a.passes == 0);
    CHECK(autoRun(a, MC_AUTO_START, 30, 0.1) == MC_AUTO_NONE && a.rest == 0 && a.n == 0);
    a.replay = false; // (the rest of this test: from the game's own way)
    // the game draws both eyes, slow, and the graphics card is not what it waits for: replay is tried
    CHECK(autoRun(a, MC_AUTO_WINDOW - 1, 30, 0.1) == MC_AUTO_NONE && !a.replay && !a.trying);
    CHECK(mcAutoStep(a, 30, 0.1, 9) == MC_AUTO_TRY && a.replay && a.trying && a.before == 30 && a.n == 0 && a.sum == 0);
    CHECK(a.passes == 0);
    // the first frames of the trial do not count (very slow here); the rest are faster by more than a sixteenth
    CHECK(autoRun(a, MC_AUTO_SETTLE, 500, 0.1) == MC_AUTO_NONE);
    CHECK(autoRun(a, MC_AUTO_TRIAL - MC_AUTO_SETTLE - 1, 28, 0.1) == MC_AUTO_NONE && a.trying);
    CHECK(mcAutoStep(a, 28, 0.1, 0) == MC_AUTO_KEEP && a.replay && !a.trying && a.rest == MC_AUTO_KEPT_REST &&
          a.pause == 0);
    CHECK(a.after == 28 && a.before == 30);
    CHECK(a.n == 0 && a.sum == 0);
    // rest: no trial, whatever the wait is (frames much longer than at the trial end it: testAutoChange)
    CHECK(autoRun(a, MC_AUTO_KEPT_REST, 40, 9) == MC_AUTO_NONE && a.rest == 0 && a.n == 0 && a.sum == 0 &&
          a.waits == 0);
    // replay, slow, the graphics card is the limit: the game's own way is tried; it is no faster - back
    CHECK(autoRun(a, MC_AUTO_WINDOW, 20, 5) == MC_AUTO_TRY && !a.replay && a.before == 20);
    CHECK(autoRun(a, MC_AUTO_TRIAL, 20, 5) == MC_AUTO_BACK && a.replay && !a.trying);
    CHECK(a.pause == MC_AUTO_PAUSE && a.rest == MC_AUTO_PAUSE);
    // and after the rest again, with the same end: twice the rest, up to the longest
    unsigned want = MC_AUTO_PAUSE;
    for (int i = 0; i < 6; ++i) {
        CHECK(autoRun(a, (int)a.rest, 20, 5) == MC_AUTO_NONE);
        CHECK(autoRun(a, MC_AUTO_WINDOW, 20, 5) == MC_AUTO_TRY);
        CHECK(autoRun(a, MC_AUTO_TRIAL, 20, 5) == MC_AUTO_BACK);
        want = want * 2 > MC_AUTO_PAUSE_MAX ? (unsigned)MC_AUTO_PAUSE_MAX : want * 2;
        CHECK(a.pause == want && a.rest == want);
    }
    CHECK(a.pause == MC_AUTO_PAUSE_MAX);
    // a trial kept forgets the pauses
    a.rest = 0;
    CHECK(autoRun(a, MC_AUTO_WINDOW, 20, 5) == MC_AUTO_TRY);
    CHECK(autoRun(a, MC_AUTO_TRIAL, 10, 5) == MC_AUTO_KEEP && !a.replay && a.pause == 0);
}
// no trial where the other way cannot help; the limits themselves
// the way a battle begins with: by its mission
static void testAutoMission() {
    CHECK(mcAutoStart().replay && mcAutoStart(true).replay && !mcAutoStart(false).replay);
    CHECK(mcAutoStart(false).rest == MC_AUTO_START && !mcAutoStart(false).trying);
    // the list: every one of its missions, and none beside them
    static const char *const game[] = {
        "avalon01_spaceport",   "colsm02_medium",       "colsm04_assault",       "concourse pro",
        "exford01_junglerecon", "exford02_stormpatrol", "exford03_beachfight",   "exford04_backstab",
        "fact01_light",         "fact03_heavy",         "fact05_championship",   "hallor02_checkpoint",
        "hesp03_assault",       "hesp04_stealth",       "jungle01_light",        "jungle02_medium",
        "jungle03_heavy",       "jungle04_assault",     "jungle05_championship", "styk01_reinforce",
        "styk02_peace_talks",   "styk04_assassination", "talon04_countrylife"};
    CHECK(sizeof MC_GAME_DRAWS / sizeof *MC_GAME_DRAWS == 23 && sizeof game / sizeof *game == 23);
    for (const char *m : game) CHECK(mcGameDraws(m));
    CHECK(!mcGameDraws("eaton03_bandithideaway") && !mcGameDraws("thark01_overlord") && !mcGameDraws(""));
    CHECK(!mcGameDraws("jungle01") && !mcGameDraws("jungle01_light2") && !mcGameDraws("Jungle01_light"));

    // the mission in a text: after the mark, up to the next backslash, in small letters
    const char *mark = "|missions\\";
    char out[16], big[32];
    const char *one = "x: resource\\missions\\hallor04.mw4|missions\\Hallor04_IndustryR\\a.lights\n";
    memset(big, 'x', sizeof big), big[31] = 0;
    CHECK(mcMissionOf(one, strlen(one), mark, big, sizeof big) && strcmp(big, "hallor04_industryr") == 0);
    strcpy(out, "kept"); // (18 letters: too long for out)
    CHECK(!mcMissionOf(one, strlen(one), mark, out, sizeof out) && strcmp(out, "kept") == 0);
    // (a name as long as out has room for but for the end: not taken; one shorter: taken)
    const char *n15 = "|missions\\abcdefghijklmno\\", *n16 = "|missions\\abcdefghijklmnop\\";
    CHECK(mcMissionOf(n15, strlen(n15), mark, out, sizeof out) && strcmp(out, "abcdefghijklmno") == 0);
    strcpy(out, "kept");
    CHECK(!mcMissionOf(n16, strlen(n16), mark, out, sizeof out) && strcmp(out, "kept") == 0);
    // only letters A..Z are made small
    const char *edge = "|missions\\@AZ[`az{ 9\\";
    CHECK(mcMissionOf(edge, strlen(edge), mark, out, sizeof out) && strcmp(out, "@az[`az{ 9") == 0);
    // the last mark decides: a whole name after it, or none - not ended, a line's end first, no name at all,
    // nothing behind the mark
    const char *two = "|missions\\first\\x\n|missions\\second\\y\n";
    CHECK(mcMissionOf(two, strlen(two), mark, out, sizeof out) && strcmp(out, "second") == 0);
    const char *cut = "|missions\\first\\x\n|missions\\secon";
    CHECK(!mcMissionOf(cut, strlen(cut), mark, out, sizeof out));
    const char *line = "|missions\\first\\x\n|missions\\second\nthird\\";
    CHECK(!mcMissionOf(line, strlen(line), mark, out, sizeof out));
    const char *none = "|missions\\first\\x\n|missions\\\\y";
    CHECK(!mcMissionOf(none, strlen(none), mark, out, sizeof out));
    const char *end = "|missions\\a\\|missions\\";
    CHECK(!mcMissionOf(end, strlen(end), mark, out, sizeof out));
    CHECK(mcMissionOf(end, strlen(end) - 1, mark, out, sizeof out) && strcmp(out, "a") == 0);
    // the text ends where it is said to: the backslash behind it does not end the name
    const char *beyond = "|missions\\abc\\";
    strcpy(out, "kept");
    CHECK(!mcMissionOf(beyond, strlen(beyond) - 1, mark, out, sizeof out) && strcmp(out, "kept") == 0);
    CHECK(mcMissionOf(beyond, strlen(beyond), mark, out, sizeof out) && strcmp(out, "abc") == 0);
    const char *later = "xx|missions\\abc\\"; // (the same with the mark not at the text's beginning)
    CHECK(!mcMissionOf(later, strlen(later) - 1, mark, out, sizeof out));
    CHECK(mcMissionOf(later, strlen(later), mark, out, sizeof out) && strcmp(out, "abc") == 0);
    // a text shorter than the mark, no text, no mark
    strcpy(out, "kept");
    CHECK(!mcMissionOf(mark, 3, mark, out, sizeof out) && !mcMissionOf("", 0, mark, out, sizeof out));
    CHECK(!mcMissionOf("missions\\a\\", 11, mark, out, sizeof out) && strcmp(out, "kept") == 0);
}
static void testAutoChange() {
    // a trial that brought nothing: the way stays for 900 frames - unless the frames get much longer than they
    // were at that trial (another scene)
    McAuto a = {};
    CHECK(autoRun(a, MC_AUTO_WINDOW, 16, 0.5) == MC_AUTO_TRY);
    CHECK(autoRun(a, MC_AUTO_TRIAL, 16, 0.5) == MC_AUTO_BACK && a.rest == MC_AUTO_PAUSE && a.seen == 16);
    CHECK(a.rn == 0 && a.rsum == 0);
    // ... as long: the rest runs on, window after window
    CHECK(autoRun(a, MC_AUTO_WINDOW - 1, 24, 0.5) == MC_AUTO_NONE && a.rn == MC_AUTO_WINDOW - 1);
    CHECK(a.rsum == 24.0 * (MC_AUTO_WINDOW - 1));
    CHECK(mcAutoStep(a, 24, 0.5, 0) == MC_AUTO_NONE && a.rest == MC_AUTO_PAUSE - MC_AUTO_WINDOW && a.rn == 0);
    CHECK(a.rsum == 0); // (24 = 16 x 1.5: just not longer)
    // ... longer: the rest is over, the next window decides
    CHECK(autoRun(a, MC_AUTO_WINDOW - 1, 24, 0.5) == MC_AUTO_NONE && a.rest == MC_AUTO_PAUSE - 2 * MC_AUTO_WINDOW + 1);
    CHECK(mcAutoStep(a, 24.5, 0.5, 0) == MC_AUTO_NONE && a.rest == 0 && a.rn == 0 && a.rsum == 0 && !a.trying);
    CHECK(autoRun(a, MC_AUTO_WINDOW, 40, 0.5) == MC_AUTO_TRY && a.replay && a.before == 40);
    // kept: the frames it was kept at are the measure from then on
    CHECK(autoRun(a, MC_AUTO_TRIAL, 28, 0.5) == MC_AUTO_KEEP && a.seen == 28 && a.rest == MC_AUTO_KEPT_REST);
    CHECK(autoRun(a, MC_AUTO_WINDOW, 42, 0.5) == MC_AUTO_NONE && a.rest == MC_AUTO_KEPT_REST - MC_AUTO_WINDOW);
    CHECK(autoRun(a, MC_AUTO_WINDOW, 42.5, 0.5) == MC_AUTO_NONE && a.rest == 0);
    // what was added up in a rest does not count after a trial
    a = {};
    a.rest = 10, a.seen = 1;
    CHECK(autoRun(a, 10, 1, 0.5) == MC_AUTO_NONE && a.rn == 10 && a.rsum == 10 && a.rest == 0);
    CHECK(autoRun(a, MC_AUTO_WINDOW, 16, 0.5) == MC_AUTO_TRY);
    CHECK(autoRun(a, MC_AUTO_TRIAL, 12, 0.5) == MC_AUTO_KEEP && a.rn == 0 && a.rsum == 0);
    a = {};
    a.rest = 10, a.seen = 1;
    CHECK(autoRun(a, 10, 1, 0.5) == MC_AUTO_NONE && autoRun(a, MC_AUTO_WINDOW, 16, 0.5) == MC_AUTO_TRY);
    CHECK(autoRun(a, MC_AUTO_TRIAL, 16, 0.5) == MC_AUTO_BACK && a.rn == 0 && a.rsum == 0);
    // (a measure of one millisecond is a measure)
    a = {};
    a.rest = 100, a.seen = 1;
    CHECK(autoRun(a, MC_AUTO_WINDOW, 2, 0.5) == MC_AUTO_NONE && a.rest == 0);
    // a battle's first rest ends by its count alone (no trial yet to measure by)
    a = mcAutoStart();
    CHECK(a.seen == 0 && autoRun(a, MC_AUTO_START - 1, 500, 0.5) == MC_AUTO_NONE && a.rest == 1);
}
static void testAutoLimits() {
    g_test = "autoLimits";
    struct {
        bool replay;
        double frame, wait;
        bool tries;
    } const cases[] = {
        {false, 30, 0.5, true},            // the game's way, slow, the processor: replay
        {false, 30, 5, false},             // ... the graphics card: replay would cost it more
        {false, 30, MC_AUTO_CPU, false},   // (at the limit: not under it)
        {false, MC_AUTO_SLOW, 0.5, false}, // not slower than the headset
        {false, MC_AUTO_SLOW + 0.125, 0.5, true},
        {false, 11, 0.1, false},
        {true, 30, 5, true},            // replay, slow, the graphics card: the game's way
        {true, 30, 0.5, false},         // ... the processor: the game's way costs it a pass more
        {true, 30, MC_AUTO_GPU, false}, // (at the limit: not above it)
        {true, 30, 1.5, false},         // between the two limits: neither
        {false, 30, 1.5, false},
        {true, MC_AUTO_SLOW, 5, false},
        {true, MC_AUTO_SLOW + 0.125, 5, true},
    };
    for (const auto &c : cases) {
        McAuto a = {};
        a.replay = c.replay;
        int r = autoRun(a, MC_AUTO_WINDOW, c.frame, c.wait);
        CHECK(r == (c.tries ? MC_AUTO_TRY : MC_AUTO_NONE));
        CHECK(a.replay == (c.tries ? !c.replay : c.replay) && a.trying == c.tries && a.n == 0 && a.waits == 0);
    }
    // the window's mean counts, not a frame of it: one long frame among short ones is no reason
    McAuto a = {};
    CHECK(autoRun(a, MC_AUTO_WINDOW - 1, 11, 0.1) == MC_AUTO_NONE);
    CHECK(mcAutoStep(a, 30, 0.1, 0) == MC_AUTO_NONE && !a.trying);
    // ... and the waits' mean: one long wait among none
    CHECK(autoRun(a, MC_AUTO_WINDOW - 1, 30, 0) == MC_AUTO_NONE);
    CHECK(mcAutoStep(a, 30, 22.5, 0) == MC_AUTO_TRY); // (22.5 / 45 = 0.5: under the limit)
    // The game's own way is tried only where it can win: the processor's part of a frame (20 less a wait of 5)
    // and three quarters of the camera's pass again must stay under fifteen sixteenths of the frame (18.75).
    struct {
        double pass;
        bool tries;
    } const second[] = {{0, true}, {4.875, true}, {5, false}, {10, false}};
    for (const auto &c : second) {
        a = {};
        a.replay = true;
        CHECK(autoRun(a, MC_AUTO_WINDOW, 20, 5, c.pass) == (c.tries ? MC_AUTO_TRY : MC_AUTO_NONE));
        CHECK(a.replay == !c.tries && a.passes == 0);
    }
    // ... the mean of the passes: one long pass among none (225 / 45 = 5: too much; a little less: not)
    a = {};
    a.replay = true;
    CHECK(autoRun(a, MC_AUTO_WINDOW - 1, 20, 5, 0) == MC_AUTO_NONE);
    CHECK(mcAutoStep(a, 20, 5, 225) == MC_AUTO_NONE);
    CHECK(autoRun(a, MC_AUTO_WINDOW - 1, 20, 5, 0) == MC_AUTO_NONE);
    CHECK(mcAutoStep(a, 20, 5, 216) == MC_AUTO_TRY);
    // from the game's own way the pass does not count: replay saves one, whatever it is
    a = {};
    CHECK(autoRun(a, MC_AUTO_WINDOW, 30, 0.5, 25) == MC_AUTO_TRY && a.replay);
    // kept only when faster by a sixteenth: 32 -> 30 is just that much, and not enough; a little under is
    a = {};
    CHECK(autoRun(a, MC_AUTO_WINDOW, 32, 0.1) == MC_AUTO_TRY);
    CHECK(autoRun(a, MC_AUTO_TRIAL, 30, 0.1) == MC_AUTO_BACK && !a.replay);
    a = {};
    CHECK(autoRun(a, MC_AUTO_WINDOW, 32, 0.1) == MC_AUTO_TRY);
    CHECK(autoRun(a, MC_AUTO_TRIAL, 29.875, 0.1) == MC_AUTO_KEEP && a.replay);
    // the trial's mean is of the frames that count alone
    a = {};
    CHECK(autoRun(a, MC_AUTO_WINDOW, 32, 0.1) == MC_AUTO_TRY);
    CHECK(autoRun(a, MC_AUTO_SETTLE, 1, 0.1) == MC_AUTO_NONE); // (fast frames that do not count)
    CHECK(autoRun(a, MC_AUTO_TRIAL - MC_AUTO_SETTLE, 31, 0.1) == MC_AUTO_BACK && a.after == 31);
}

// ---------------------------------------------------------------- the cockpit's sway from its place
static void testAltBottom() {
    // a monitor's second part grows with the menu it shows; a part elsewhere, or none, stays as set
    const float a[4] = {0, 0, 0.243f, 0.435f}, none[4] = {};
    CHECK(mcAltBottom(a, 0.12f, 0.05f, 0) == 0.435f);
    CHECK(mcAltBottom(a, 0.12f, 0.05f, 0.4f) == 0.435f);
    CHECK(mcAltBottom(a, 0.12f, 0.05f, 0.58f) == 0.58f);
    CHECK(mcAltBottom(a, 0.5f, 0.05f, 0.58f) == 0.435f);
    CHECK(mcAltBottom(none, 0.12f, 0.05f, 0.58f) == 0);
}

static void testBoxShare() {
    g_test = "boxShare";
    const float a[6] = {0, 0, 0, 2, 4, 8}, b[6] = {1, 1, 2, 5, 5, 10};
    CHECK(mcBoxShare(a, b) == 0.28125f); // 1 x 3 x 6 of 2 x 4 x 8
    CHECK(mcBoxShare(b, a) == 0.140625f); // of 4 x 4 x 8
    CHECK(mcBoxShare(a, a) == 1.0f);
    const float in[6] = {0.5f, 1, 2, 1.5f, 2, 3}, around[6] = {-1, -1, -1, 3, 5, 9};
    CHECK(mcBoxShare(in, a) == 1.0f && mcBoxShare(a, around) == 1.0f);
    CHECK(mcBoxShare(a, in) == 1.0f / 64);
    for (int k = 0; k < 3; ++k) { // beside it along one axis alone, touching it, and flat
        float off[6] = {0, 0, 0, 2, 4, 8}, flat[6] = {0, 0, 0, 2, 4, 8};
        off[k] += 20, off[k + 3] += 20;
        CHECK(mcBoxShare(a, off) == 0 && mcBoxShare(off, a) == 0);
        off[k] = a[k + 3], off[k + 3] = a[k + 3] + 1;
        CHECK(mcBoxShare(a, off) == 0 && mcBoxShare(off, a) == 0);
        flat[k + 3] = flat[k];
        CHECK(mcBoxShare(flat, a) == 0 && mcBoxShare(a, flat) == 0);
        flat[k + 3] = flat[k] - 1; // (and one turned inside out)
        CHECK(mcBoxShare(flat, a) == 0);
    }
    // a Behemoth's right barrel and the block it sticks in (metres from the eye), the barrel on the torso's top not
    const float barrel[6] = {5.3f, -2.08f, -5.66f, 7.2f, -0.58f, 1.94f}, block[6] = {4.67f, -2.48f, -7.81f, 8.57f, -0.48f, -2.11f};
    const float top[6] = {-0.3f, 1.56f, -6.26f, 0.5f, 3.26f, -0.56f};
    CHECK(mcBoxShare(barrel, block) >= MC_ARM_STUCK && mcBoxShare(top, block) < MC_ARM_STUCK);
    CHECK(MC_ARM_STUCK == 0.25f);
}

static void testGlanceOnly() {
    const float deg = 0.01745329252f, q = 1.5707963f, dt = 1.0f / 97;
    McGlance s = {};
    CHECK(mcGlanceStep(s, 0.0f, dt) == 0.0f && s.has && s.prev == 0.0f); // the first: none
    // standing in the steps: a degree to and fro, once a second - no glance
    for (int i = 1; i <= 200; ++i) CHECK(mcGlanceStep(s, sinf(6.2832f * (float)i * dt) * deg, dt) == 0.0f);
    // a glance: a degree and a half a frame for 60 frames, the steps' turn on top - taken step by step as it comes
    float el = s.prev, g = 0;
    for (int i = 1; i <= 60; ++i) {
        const float was = el, gWas = g;
        el = -1.5f * deg * (float)i + sinf(6.2832f * (float)(200 + i) * dt) * deg;
        g = mcGlanceStep(s, el, dt);
        NEAR(g - gWas, el - was); // (no step of its own in it)
    }
    CHECK(fabsf(g + q) < 2.1f * deg && g != -q); // what the steps added in the pan is still in it
    // ... and goes out of it standing, slowly: two degrees a second
    const float off = g + q;
    float g1 = mcGlanceStep(s, el, dt);
    NEAR(fabsf(g1 - g), MC_GLANCE_EASE * dt);
    CHECK(fabsf(g1 + q) < fabsf(off));
    for (int i = 0; i < 97; ++i) g1 = mcGlanceStep(s, el + 0.2f * deg * sinf((float)i * 0.1f), dt);
    CHECK(g1 == -q); // (and stays there, the steps' turn left out)
    for (int i = 0; i < 20; ++i) CHECK(mcGlanceStep(s, el + sinf((float)i * 0.05f) * 0.5f * deg, dt) == -q);
    // back: the same the other way
    for (int i = 1; i <= 60; ++i) el += 1.5f * deg, g = mcGlanceStep(s, el, dt);
    CHECK(fabsf(g) < 1.6f * deg);
    for (int i = 0; i < 200; ++i) g = mcGlanceStep(s, el, dt);
    CHECK(g == 0.0f);
    // the first call in a glance, or in its pan
    McGlance a = {}, b = {}, c = {}, e = {};
    NEAR(mcGlanceStep(a, 89.0f * deg, dt), q);
    NEAR(mcGlanceStep(b, -91.0f * deg, dt), -q);
    NEAR(mcGlanceStep(c, 40.0f * deg, dt), 40.0f * deg);
    CHECK(mcGlanceStep(e, 2.99f * deg, dt) == 0.0f);
    McGlance f = {};
    NEAR(mcGlanceStep(f, 3.01f * deg, dt), 3.01f * deg); // (from three degrees on: a pan)
    McGlance f2 = {}, f3 = {};
    CHECK(mcGlanceStep(f2, MC_GLANCE_NEAR, dt) == MC_GLANCE_NEAR); // (the edge itself: a pan)
    NEAR(mcGlanceStep(f3, q - 0.2f, dt), q - 0.2f);                // (short of a quarter turn by more: a pan too)
    // what is a pan: faster than MC_GLANCE_PAN (0.7 a second: at a tenth of a second, 0.07 a call)
    McGlance h = {};
    mcGlanceStep(h, 0.5f, 0.1f); // (in a pan, far from a quarter turn: nothing eased)
    CHECK(mcGlanceStep(h, 0.5f + 0.0699f, 0.1f) == 0.5f && h.prev == 0.5f + 0.0699f); // slower: the steps'
    NEAR(mcGlanceStep(h, h.prev + 0.0701f, 0.1f), 0.5701f);                            // faster: taken
    NEAR(mcGlanceStep(h, h.prev - 0.0701f, 0.1f), 0.5f);                               // (to either side)
    CHECK(mcGlanceStep(h, h.prev - 0.0699f, 0.1f) == h.g && fabsf(h.g - 0.5f) < 1e-6f);
    McGlance k = {};
    k.has = true, k.prev = 0, k.g = 0;
    CHECK(mcGlanceStep(k, 0.07f, 0.1f) == 0.0f); // (the edge itself: not faster)
    // the easing: only within MC_GLANCE_NEAR of a quarter turn's multiple, never past it, to either side
    McGlance m = {};
    m.has = true, m.prev = 1.0f, m.g = q + 0.052f;
    NEAR(mcGlanceStep(m, 1.0f, 0.1f), q + 0.052f - 0.0035f);
    m.g = q - 0.052f;
    NEAR(mcGlanceStep(m, 1.0f, 0.1f), q - 0.052f + 0.0035f);
    m.g = q + 0.053f;
    CHECK(mcGlanceStep(m, 1.0f, 0.1f) == q + 0.053f); // (too far: a pan that stopped half-way stays)
    // hits: the eye is thrown aside fast and comes back slowly - nothing of it stays, however many there were
    McGlance t = {};
    mcGlanceStep(t, 0.0f, 0.036f);
    for (int hit = 0; hit < 5; ++hit) {
        mcGlanceStep(t, 8.0f * deg, 0.036f);
        for (int i = 1; i <= 40; ++i) mcGlanceStep(t, (8.0f - 0.2f * (float)i) * deg, 0.036f);
    }
    for (int i = 0; i < 80; ++i) mcGlanceStep(t, 0.0f, 0.036f);
    CHECK(fabsf(t.g) < 0.1f * deg);
    // the way back: a share of what is left, from the eye's own quarter turn, only where the eye stands near one
    McGlance b1 = {};
    b1.has = true, b1.prev = 0.05f, b1.g = -0.4f;
    NEAR(mcGlanceStep(b1, 0.05f, 0.1f), -0.32f);
    b1.g = 0.4f;
    NEAR(mcGlanceStep(b1, 0.05f, 0.1f), 0.32f);
    b1.prev = q - 0.05f, b1.g = q + 0.4f;
    NEAR(mcGlanceStep(b1, q - 0.05f, 0.1f), q + 0.32f);
    b1.prev = 0, b1.g = 0.4f;
    CHECK(mcGlanceStep(b1, 0.0f, 0.7f) == 0.0f); // (a long pause: all of it, not past it)
    b1.prev = MC_GLANCE_NEAR, b1.g = 0.4f;
    CHECK(mcGlanceStep(b1, MC_GLANCE_NEAR, 0.1f) == 0.4f); // (the edge itself: not near)
    b1.prev = 0, b1.g = MC_GLANCE_NEAR;
    NEAR(mcGlanceStep(b1, 0.0f, 0.1f), 0.8f * MC_GLANCE_NEAR); // (the least that is left)
    m.g = q - 0.053f;
    CHECK(mcGlanceStep(m, 1.0f, 0.1f) == q - 0.053f);
    m.g = MC_GLANCE_NEAR;
    CHECK(mcGlanceStep(m, 1.0f, 0.1f) == MC_GLANCE_NEAR); // (the edge itself: stays)
    m.g = -MC_GLANCE_NEAR;
    CHECK(mcGlanceStep(m, 1.0f, 0.1f) == -MC_GLANCE_NEAR);
    m.g = q + 0.001f;
    CHECK(mcGlanceStep(m, 1.0f, 0.1f) == q); // (the last of it: to the multiple, not past)
    m.g = q - 0.001f;
    CHECK(mcGlanceStep(m, 1.0f, 0.1f) == q);
    m.g = -q + 0.001f;
    CHECK(mcGlanceStep(m, 1.0f, 0.1f) == -q);
    m.g = 2 * q + 0.03f;
    NEAR(mcGlanceStep(m, 1.0f, 1.0f), 2 * q); // (a second: 0.035, more than was left)
    // no time told: every change is taken (nothing is held back, nothing eased)
    McGlance z = {};
    z.has = true, z.prev = 0.1f, z.g = 0.01f;
    NEAR(mcGlanceStep(z, 0.1001f, 0.0f), 0.0101f);
    CHECK(mcGlanceStep(z, 0.1001f, 0.0f) == z.g && fabsf(z.g - 0.0101f) < 1e-6f);
}
// a list opened over a menu, found by its frame
struct ListPic {
    static const int W = 200, H = 400, PITCH = W * 4 + 12;
    unsigned char px[PITCH * H];
    void dot(int x, int y, int r, int g, int b) {
        unsigned char *p = px + y * PITCH + x * 4;
        p[0] = (unsigned char)b, p[1] = (unsigned char)g, p[2] = (unsigned char)r, p[3] = 255;
    }
    void fill(int x0, int y0, int x1, int y1, int r, int g, int b) {
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) dot(x, y, r, g, b);
    }
    ListPic() { memset(px, 0xAA, sizeof px), fill(0, 0, W, H, 40, 90, 60); }
    // its box, with the lines along its left side and its bottom
    void list(int x0, int y0, int x1, int y1, int left = 240, int bottom = 119) {
        fill(x0, y0, x1, y1, 0, 0, 0);
        fill(x0, y0, x0 + 1, y1, left, left, left);
        fill(x0, y1 - 1, x1, y1, bottom, bottom, bottom);
    }
    bool find(int *b) const { return mcListBox(px, W, H, PITCH, b); }
    bool is(int x0, int y0, int x1, int y1) const {
        int b[4] = {-1, -1, -1, -1};
        return find(b) && b[0] == x0 && b[1] == y0 && b[2] == x1 && b[3] == y1;
    }
    bool none() const {
        int b[4] = {-1, -1, -1, -1};
        return !find(b) && b[0] == -1 && b[3] == -1;
    }
};
static void testListBox() {
    g_test = "list box";
    const unsigned char light[4] = {75, 99, 80, 0}, lightR[4] = {80, 75, 99, 0}, coloured[4] = {75, 100, 80, 0}, dim[4] = {99, 80, 74, 0};
    CHECK(mcListLight(light, 75) && mcListLight(lightR, 75) && !mcListLight(coloured, 75) && !mcListLight(dim, 75));
    { // without colour: none of the three 25 apart from another
        for (int lo = 0; lo < 3; ++lo)
            for (int hi = 0; hi < 3; ++hi) {
                unsigned char p[4] = {112, 112, 112, 255};
                p[lo] = 100, p[hi] = 124;
                CHECK(mcGrey(p) && mcListLight(p, 100));
                p[hi] = 125;
                CHECK(mcGrey(p) == (lo == hi));
                p[hi] = 112, p[lo] = 100;
                CHECK(!mcListLight(p, 101));
            }
    }
    const unsigned char black[4] = {24, 24, 24, 0}, b1[4] = {25, 24, 24, 0}, b2[4] = {24, 25, 24, 0}, b3[4] = {24, 24, 25, 0};
    CHECK(mcListInside(black) && !mcListInside(b1) && !mcListInside(b2) && !mcListInside(b3));
    const unsigned char blue[4] = {140, 100, 80, 0}, blueG[4] = {140, 101, 80, 0}, blueR[4] = {140, 100, 81, 0};
    CHECK(mcListInside(blue) && !mcListInside(blueG) && !mcListInside(blueR));
    static ListPic none;
    CHECK(none.none());
    static ListPic a;
    a.list(50, 100, 130, 180);
    CHECK(a.is(50, 100, 130, 180));
    a.fill(51, 120, 130, 130, 39, 94, 200); // the marked line
    for (int x = 60; x < 120; x += 3) a.fill(x, 140, x + 1, 150, 250, 250, 250); // a text
    CHECK(a.is(50, 100, 130, 180));
    { // a larger one counts, whichever comes first; the smaller one does not
        static ListPic p;
        p.list(20, 20, 60, 60), p.list(80, 100, 150, 180);
        CHECK(p.is(80, 100, 150, 180));
        static ListPic q;
        q.list(20, 20, 90, 100), q.list(110, 150, 150, 190);
        CHECK(q.is(20, 20, 90, 100));
        static ListPic r; // (the same size: the first)
        r.list(20, 20, 60, 60), r.list(110, 150, 150, 190);
        CHECK(r.is(20, 20, 60, 60));
    }
    { // how high and how wide it has to be: 18 to 140 rows above its bottom line, 8 to 110 columns
        static ListPic low, lowest, high, highest, narrow, narrowest, wide, widest;
        low.list(50, 100, 100, 119), lowest.list(50, 100, 100, 118);
        CHECK(low.is(50, 100, 100, 119) && lowest.none());
        high.list(50, 100, 100, 241), highest.list(50, 100, 100, 242);
        CHECK(high.is(50, 100, 100, 241) && highest.none());
        narrow.list(50, 100, 59, 140), narrowest.list(50, 100, 58, 140);
        CHECK(narrow.is(50, 100, 59, 140) && narrowest.none());
        wide.list(50, 100, 161, 140), widest.list(50, 100, 162, 140);
        CHECK(wide.is(50, 100, 161, 140) && widest.none());
    }
    { // its field above it is no part of it: a line across, 6 to 13 rows below the field's top
        static ListPic f;
        f.list(50, 100, 130, 180), f.fill(50, 106, 130, 107, 119, 119, 119);
        CHECK(f.is(50, 106, 130, 180));
        f.fill(50, 113, 130, 114, 119, 119, 119);
        CHECK(f.is(50, 113, 130, 180));
        static ListPic g; // (further off than a field is high, or nearer: a line in the list)
        g.list(50, 100, 130, 180), g.fill(50, 105, 130, 106, 119, 119, 119), g.fill(50, 114, 130, 115, 119, 119, 119);
        CHECK(g.is(50, 100, 130, 180));
        static ListPic l; // four fifths of the way across are enough (80 from side to side: 64)
        l.list(50, 100, 131, 180), l.fill(50, 110, 114, 111, 50, 50, 50), l.fill(130, 110, 131, 111, 240, 240, 240);
        CHECK(l.is(50, 110, 131, 180));
        l.fill(113, 110, 114, 111, 0, 0, 0);
        CHECK(l.is(50, 100, 131, 180));
        static ListPic two, three; // what is left is a line and more: 16 rows
        two.list(50, 100, 130, 128), two.fill(50, 113, 130, 114, 119, 119, 119);
        CHECK(two.none());
        three.list(50, 100, 130, 129), three.fill(50, 113, 130, 114, 119, 119, 119);
        CHECK(three.is(50, 113, 130, 129));
    }
    { // a line cut by what lies beside it: four rows or three columns are nothing, one more is its end
        static ListPic p;
        p.list(50, 100, 130, 180), p.fill(50, 140, 51, 144, 40, 90, 60), p.fill(80, 179, 83, 180, 40, 90, 60);
        CHECK(p.is(50, 100, 130, 180));
        p.fill(80, 179, 84, 180, 0, 0, 0);
        CHECK(p.is(50, 100, 80, 180));
        static ListPic q;
        q.list(50, 100, 130, 180), q.fill(50, 140, 51, 145, 40, 90, 60);
        CHECK(q.is(50, 145, 130, 180));
    }
    { // the left line a pixel to either side in some rows, and where the bottom one lies against its end
        static ListPic p;
        p.list(50, 100, 130, 180), p.fill(50, 130, 51, 160, 0, 0, 0), p.fill(49, 130, 50, 145, 240, 240, 240);
        p.fill(51, 145, 52, 160, 240, 240, 240);
        int b[4] = {};
        CHECK(p.find(b) && b[1] == 100 && b[3] == 180 && b[0] >= 49 && b[0] <= 51 && b[2] == 130);
        static ListPic up, down, far_;
        up.list(50, 100, 130, 180), up.fill(51, 179, 130, 180, 0, 0, 0), up.fill(51, 175, 130, 176, 119, 119, 119);
        CHECK(up.is(50, 100, 130, 176));
        down.list(50, 100, 130, 184), down.fill(50, 180, 51, 184, 0, 0, 0), down.fill(50, 183, 130, 184, 119, 119, 119);
        CHECK(down.is(50, 100, 130, 184));
        far_.list(50, 100, 130, 185), far_.fill(50, 180, 51, 185, 0, 0, 0), far_.fill(51, 184, 130, 185, 119, 119, 119);
        CHECK(far_.none());
    }
    { // (that far to the side, no further; as light there; and in its own column for half its rows)
        static ListPic p, q, r, o, u;
        p.list(50, 100, 130, 180), p.fill(50, 130, 51, 140, 0, 0, 0), p.fill(48, 130, 49, 140, 240, 240, 240);
        CHECK(p.is(50, 140, 130, 180));
        q.list(50, 100, 130, 180), q.fill(50, 130, 51, 140, 0, 0, 0), q.fill(52, 130, 53, 140, 240, 240, 240);
        CHECK(q.is(50, 140, 130, 180));
        r.list(50, 100, 130, 180), r.fill(50, 120, 51, 140, 0, 0, 0);
        r.fill(49, 120, 50, 130, 75, 75, 75), r.fill(51, 130, 52, 140, 75, 75, 75);
        CHECK(r.is(50, 100, 130, 180));
        // 40 rows and the bottom's: 20 in its column, 10 to either side - a row less, and it is no line
        o.list(50, 100, 130, 141), o.fill(50, 120, 51, 140, 0, 0, 0);
        o.fill(49, 120, 50, 130, 240, 240, 240), o.fill(51, 130, 52, 140, 240, 240, 240);
        CHECK(o.is(50, 100, 130, 141));
        o.fill(50, 119, 51, 120, 0, 0, 0), o.fill(51, 119, 52, 120, 240, 240, 240);
        CHECK(o.none());
        o.fill(50, 60, 130, 90, 0, 0, 0), o.fill(50, 60, 51, 70, 240, 240, 240); // (another line above it does not help)
        CHECK(o.none());
        // a bottom line two pixels thick belongs to the list whole
        u.list(50, 100, 130, 180), u.fill(50, 180, 130, 181, 119, 119, 119);
        CHECK(u.is(50, 100, 130, 181));
    }
    { // what is below the picture is not looked at
        static ListPic p, q;
        int b[4] = {-1, -1, -1, -1};
        p.fill(50, 383, 130, 400, 0, 0, 0), p.fill(50, 383, 51, 400, 240, 240, 240), p.fill(50, 399, 130, 400, 119, 119, 119);
        CHECK(p.none()); // 16 rows of a line, and the bottom's
        q.fill(50, 100, 130, 240, 0, 0, 0), q.fill(50, 100, 51, 240, 240, 240, 240), q.fill(50, 200, 130, 201, 119, 119, 119);
        CHECK(!mcListBox(q.px, 200, 200, ListPic::PITCH, b)); // (the bottom's line is the first row below)
        q.fill(50, 200, 130, 201, 0, 0, 0), q.fill(50, 199, 130, 200, 119, 119, 119);
        CHECK(mcListBox(q.px, 200, 200, ListPic::PITCH, b) == false); // (100 rows: higher than 70)
        q.fill(0, 0, 200, 192, 40, 90, 60), q.fill(50, 192, 51, 200, 240, 240, 240);
        CHECK(!mcListBox(q.px, 200, 200, ListPic::PITCH, b)); // (7 rows, 9 are needed: with the row below 8)
        q.fill(50, 191, 130, 199, 0, 0, 0), q.fill(50, 191, 51, 200, 240, 240, 240), q.fill(53, 200, 54, 201, 0, 0, 0);
        CHECK(!mcListBox(q.px, 200, 200, ListPic::PITCH, b)); // (8 rows; the row below would be the ninth)
        q.fill(50, 190, 130, 199, 0, 0, 0), q.fill(50, 190, 51, 200, 240, 240, 240);
        CHECK(mcListBox(q.px, 200, 200, ListPic::PITCH, b) && b[1] == 190 && b[3] == 200);
    }
    { // how light the lines are
        static ListPic p, q, r;
        p.list(50, 100, 130, 180, 75, 50), q.list(50, 100, 130, 180, 74, 50), r.list(50, 100, 130, 180, 75, 49);
        CHECK(p.is(50, 100, 130, 180) && q.none() && r.none());
    }
    { // at the picture's rims
        static ListPic p;
        p.list(1, 300, 60, ListPic::H);
        CHECK(p.is(1, 300, 60, ListPic::H));
        static ListPic q;
        q.list(150, 0, ListPic::W, 60);
        CHECK(q.is(150, 0, ListPic::W, 60));
    }
    { // what is in a list: half black or blue at least, a twentieth coloured at most (every other pixel is looked at)
        static ListPic p;
        const int box[4] = {0, 0, 40, 40}; // 400 of them
        p.fill(0, 0, 40, 40, 0, 0, 0);
        CHECK(mcListIn(p.px, 200, 400, ListPic::PITCH, box));
        p.fill(0, 0, 40, 2, 40, 90, 60);
        CHECK(mcListIn(p.px, 200, 400, ListPic::PITCH, box)); // 20
        p.fill(0, 2, 2, 4, 40, 90, 60);
        CHECK(!mcListIn(p.px, 200, 400, ListPic::PITCH, box)); // 21
        p.fill(0, 0, 40, 20, 250, 250, 250);
        CHECK(mcListIn(p.px, 200, 400, ListPic::PITCH, box)); // 200
        p.fill(0, 20, 2, 22, 250, 250, 250);
        CHECK(!mcListIn(p.px, 200, 400, ListPic::PITCH, box)); // 201
        p.fill(0, 0, 40, 40, 0, 0, 0), p.fill(0, 0, 40, 4, 100, 100, 124); // a little colour is none
        CHECK(mcListIn(p.px, 200, 400, ListPic::PITCH, box));
        p.fill(0, 0, 40, 4, 100, 124, 124);
        CHECK(mcListIn(p.px, 200, 400, ListPic::PITCH, box));
        p.fill(0, 0, 40, 4, 100, 100, 125);
        CHECK(!mcListIn(p.px, 200, 400, ListPic::PITCH, box));
        p.fill(0, 0, 40, 4, 99, 124, 124);
        CHECK(!mcListIn(p.px, 200, 400, ListPic::PITCH, box));
        p.fill(0, 0, 40, 40, 0, 0, 0), p.fill(4, 0, 5, 40, 40, 90, 60), p.fill(8, 0, 9, 40, 40, 90, 60);
        CHECK(!mcListIn(p.px, 200, 400, ListPic::PITCH, box)); // every second column ...
        p.fill(0, 0, 40, 40, 0, 0, 0), p.fill(0, 4, 40, 5, 40, 90, 60), p.fill(0, 8, 40, 9, 40, 90, 60);
        CHECK(!mcListIn(p.px, 200, 400, ListPic::PITCH, box)); // ... and row
        static ListPic k;
        k.fill(0, 0, 200, 400, 0, 0, 0);
        const int all[4] = {0, 0, 200, 400}, l[4] = {-1, 0, 20, 20}, t[4] = {0, -1, 20, 20}, r[4] = {180, 0, 201, 20},
                  b[4] = {0, 380, 20, 401}, e[4] = {20, 20, 20, 20};
        CHECK(mcListIn(k.px, 200, 400, ListPic::PITCH, all));
        CHECK(!mcListIn(k.px, 200, 400, ListPic::PITCH, l) && !mcListIn(k.px + 10 * ListPic::PITCH, 200, 380, ListPic::PITCH, t));
        const int one[4] = {20, 20, 21, 21};
        CHECK(mcListIn(k.px, 200, 400, ListPic::PITCH, one));
        CHECK(!mcListIn(k.px, 200, 400, ListPic::PITCH, r) && !mcListIn(k.px, 200, 400, ListPic::PITCH, b));
        CHECK(!mcListIn(k.px, 200, 400, ListPic::PITCH, e));
    }
}

static void testRadarAlone() {
    const float strip[4] = {0.320f, 0.770f, 0.690f, 0.990f};
    float a = -1, b = -1;
    CHECK(mcRadarAlone(strip, 16.0f / 9.0f, &a, &b)); // a screen's picture: the radar alone, a square about 0.5
    NEAR(a, 0.5f - 0.061875f);
    NEAR(b, 0.5f + 0.061875f);
    NEAR((b - a) * 16.0f / 9.0f, strip[3] - strip[1]); // as wide as high, in the picture's points
    a = b = -1;
    CHECK(mcRadarAlone(strip, 1.0f, &a, &b)); // the headset's square picture: the radar's square is wider in it
    NEAR(a, 0.39f);
    NEAR(b, 0.61f);
    a = b = -1;
    CHECK(!mcRadarAlone(strip, 0.89f, &a, &b) && a == strip[0] && b == strip[2]); // much higher than wide: one thing
    CHECK(mcRadarAlone(strip, 0.9f, &a, &b)); // from here on
    NEAR(a, 0.5f - 0.11f / 0.9f);
    NEAR(b, 0.5f + 0.11f / 0.9f);
    // the bars' parts: in a wide picture up to the square, in a square one into it (the bars stand on the rim)
    float h = -1, s = -1, cut = -1;
    mcRadarBars(0.44f, 0.56f, 16.0f / 9.0f, &h, &s, &cut);
    CHECK(h == 0.44f && s == 0.56f && cut == 0.0f);
    cut = -1;
    mcRadarBars(0.44f, 0.56f, 1.4f, &h, &s, &cut);
    CHECK(h == 0.44f && s == 0.56f && cut == 0.0f);
    mcRadarBars(0.39f, 0.61f, 1.0f, &h, &s, &cut);
    NEAR(h, 0.426f);
    NEAR(s, 0.600f);
    NEAR(cut, 0.265f); // the strip's top, where the radar's rim and numbers are, is left out
    mcRadarBars(0.4f, 0.6f, 1.25f, &h, &s, &cut); // narrower than wide: by as much less of the width as it is wider
    NEAR(h, 0.4f + 0.0288f);
    NEAR(s, 0.6f - 0.008f);
    cut = -1;
    mcRadarBars(0.4f, 0.6f, 1.39f, &h, &s, &cut);
    CHECK(h > 0.4f && s < 0.6f);
    NEAR(cut, 0.265f);
    CHECK(!mcRadarAlone(strip, 0.0f, &a, &b) && !mcRadarAlone(strip, NAN, &a, &b)); // no picture yet
    CHECK(a == strip[0] && b == strip[2]);
    const float flat[4] = {0.3f, 0.9f, 0.7f, 0.9f}, up[4] = {0.3f, 0.9f, 0.7f, 0.8f};
    CHECK(!mcRadarAlone(flat, 2.0f, &a, &b) && !mcRadarAlone(up, 2.0f, &a, &b)); // no strip
    CHECK(a == 0.3f && b == 0.7f);
    // a strip the square fills (but for less than a hundredth on a side): nothing to part
    const float tightL[4] = {0.395f, 0.8f, 0.9f, 1.0f}, tightR[4] = {0.1f, 0.8f, 0.605f, 1.0f};
    a = b = -1;
    CHECK(mcRadarAlone(tightL, 2.0f, &a, &b)); // half 0.05: 0.45 lies inside 0.395
    NEAR(a, 0.45f);
    NEAR(b, 0.55f);
    const float edgeL[4] = {0.445f, 0.8f, 0.9f, 1.0f}, edgeR[4] = {0.1f, 0.8f, 0.555f, 1.0f};
    CHECK(!mcRadarAlone(edgeL, 2.0f, &a, &b) && a == 0.445f && b == 0.9f);  // 0.45 is not 0.01 inside 0.445
    CHECK(!mcRadarAlone(edgeR, 2.0f, &a, &b) && a == 0.1f && b == 0.555f); // nor 0.55 inside 0.555
    CHECK(mcRadarAlone(tightR, 2.0f, &a, &b) && nearly(a, 0.45f) && nearly(b, 0.55f));
    // exactly a hundredth left on a side is not enough (half 0.0625: the square is 0.4375..0.5625, to the bit)
    float l = 0.4375f - 0.01f, r = 0.5625f + 0.01f;
    for (int i = 0; i < 8 && l + 0.01f != 0.4375f; ++i) l = nextafterf(l, l + 0.01f < 0.4375f ? 1.0f : 0.0f);
    for (int i = 0; i < 8 && r - 0.01f != 0.5625f; ++i) r = nextafterf(r, r - 0.01f < 0.5625f ? 1.0f : 0.0f);
    CHECK(l + 0.01f == 0.4375f && r - 0.01f == 0.5625f);
    const float justL[4] = {l, 0.5f, 0.9f, 0.75f}, justR[4] = {0.1f, 0.5f, r, 0.75f};
    CHECK(!mcRadarAlone(justL, 2.0f, &a, &b) && a == l && b == 0.9f);
    CHECK(!mcRadarAlone(justR, 2.0f, &a, &b) && a == 0.1f && b == r);
}

static void testListBottom() {
    // the weapon list on a monitor: the part as it comes ends where the list drawn ends
    const float def[4] = {0.716f, 0, 1.0f, 0.124f}, hand[4] = {0.716f, 0, 1.0f, 0.224f};
    const float moved[4] = {0.726f, 0, 1.01f, 0.124f}, near_[4] = {0.7165f, 0.001f, 0.9995f, 0.1235f};
    CHECK(mcRectIs(def, def) && mcRectIs(near_, def));
    CHECK(!mcRectIs(hand, def) && !mcRectIs(moved, def));
    CHECK(mcListBottom(def, def, 0.208f, 0.435f) == 0.208f);   // nine weapons: longer
    CHECK(mcListBottom(near_, def, 0.208f, 0.435f) == 0.208f); // (as written to a file and read again)
    CHECK(mcListBottom(def, def, 0.100f, 0.435f) == 0.100f);   // three: shorter
    CHECK(mcListBottom(def, def, 0, 0.435f) == 0.124f);        // no list found: as set
    CHECK(mcListBottom(def, def, 0.9f, 0.435f) == 0.435f);     // no further than the most
    CHECK(fabsf(mcListBottom(def, def, 0.03f, 0.435f) - 0.072f) < 1e-6f); // not above the part's middle
    CHECK(mcListBottom(hand, def, 0.3f, 0.435f) == 0.224f);    // set by hand: stays
    CHECK(mcListBottom(hand, def, 0.1f, 0.435f) == 0.224f);
    CHECK(mcListBottom(moved, def, 0.3f, 0.435f) == 0.124f);
    // its end as shown: longer at once, shorter after the same end was found some times running
    float cand = 0;
    int count = 0;
    CHECK(mcListSettle(0, 0, &cand, &count, 3) == 0);           // nothing yet
    CHECK(mcListSettle(0, 0.2f, &cand, &count, 3) == 0.2f);     // the first: at once
    CHECK(mcListSettle(0.2f, 0.202f, &cand, &count, 3) == 0.2f); // (a row's breadth: the same)
    CHECK(mcListSettle(0.2f, 0.198f, &cand, &count, 3) == 0.2f);
    CHECK(mcListSettle(0.2f, 0.3f, &cand, &count, 3) == 0.3f);  // longer: at once
    CHECK(mcListSettle(0.3f, 0, &cand, &count, 3) == 0.3f);     // no list in the picture: as it was
    CHECK(mcListSettle(0.3f, 0.1f, &cand, &count, 3) == 0.3f);  // shorter: not yet
    CHECK(mcListSettle(0.3f, 0.1f, &cand, &count, 3) == 0.3f);
    CHECK(mcListSettle(0.3f, 0.1f, &cand, &count, 3) == 0.1f);  // the third time
    CHECK(count == 0);
    CHECK(mcListSettle(0.3f, 0.1f, &cand, &count, 3) == 0.3f);  // a row that blinks: counted anew
    CHECK(mcListSettle(0.3f, 0.3f, &cand, &count, 3) == 0.3f && count == 0);
    CHECK(mcListSettle(0.3f, 0.1f, &cand, &count, 3) == 0.3f);
    CHECK(mcListSettle(0.3f, 0.2f, &cand, &count, 3) == 0.3f && count == 1); // another end: counted anew
    CHECK(mcListSettle(0.3f, 0.2f, &cand, &count, 3) == 0.3f);
    CHECK(mcListSettle(0.3f, 0.2f, &cand, &count, 3) == 0.2f);
}

static void testHangs() {
    // what hangs below a part: the rows that hold something from the part's edge on, short gaps passed over
    unsigned char c[1024] = {};
    CHECK(mcHangsTo(c, 1024, 100, 10) == 100); // nothing
    for (int i = 100; i < 300; ++i) c[i] = MC_WIDE_ALPHA;
    CHECK(mcHangsTo(c, 1024, 100, 10) == 300);
    CHECK(mcHangsTo(c, 1024, 200, 10) == 300);
    c[150] = MC_WIDE_ALPHA - 1; // (a row with too little alpha is a gap)
    CHECK(mcHangsTo(c, 1024, 100, 0) == 150);
    CHECK(mcHangsTo(c, 1024, 100, 1) == 300);
    // ... something further down does not belong to it, unless the gap is short enough
    for (int i = 320; i < 340; ++i) c[i] = 255;
    CHECK(mcHangsTo(c, 1024, 100, 10) == 300);
    CHECK(mcHangsTo(c, 1024, 100, 19) == 300);
    CHECK(mcHangsTo(c, 1024, 100, 20) == 340);
    // ... nor something that begins below the edge by more than a gap
    CHECK(mcHangsTo(c, 1024, 60, 10) == 60);
    CHECK(mcHangsTo(c, 1024, 90, 10) == 300);
    // the column's ends
    for (int i = 1000; i < 1024; ++i) c[i] = 255;
    CHECK(mcHangsTo(c, 1024, 1000, 10) == 1024);
    CHECK(mcHangsTo(c, 1024, 1024, 10) == 1024);
    CHECK(mcHangsTo(c, 1024, 2000, 10) == 2000);
    CHECK(mcHangsTo(c, 1024, -5, 10) == -5);
    c[0] = c[1] = 255;
    CHECK(mcHangsTo(c, 1024, -1, 10) == -1);
    CHECK(mcHangsTo(c, 1024, 0, 10) == 2);
    // what else stands in a run of rows: c holds 0..1, 100..149, 151..299, 320..339, 1000..1023
    CHECK(mcColumnHolds(c, 1024, 300, 320) == false);
    CHECK(mcColumnHolds(c, 1024, 300, 321) == true);
    CHECK(mcColumnHolds(c, 1024, 339, 400) == true);
    CHECK(mcColumnHolds(c, 1024, 340, 400) == false);
    CHECK(mcColumnHolds(c, 1024, 150, 151) == false); // (too little alpha)
    CHECK(mcColumnHolds(c, 1024, 149, 150) == true);  // (just enough)
    CHECK(mcColumnHolds(c, 1024, 320, 320) == false); // (no rows)
    CHECK(mcColumnHolds(c, 1024, 0, 1) == true);
    CHECK(mcColumnHolds(c, 1024, -1, 2) == false); // (the edge above the column: no answer)
    CHECK(mcColumnHolds(c, 1024, 340, 5000) == true);
    CHECK(mcColumnHolds(c, 1000, 340, 5000) == false); // (not beyond the column's end)
}

static void testBand() {
    // the band: the rows where all three columns hold something, the longest run
    unsigned char l[1024] = {}, m[1024] = {}, r[1024] = {};
    int r0 = -1, r1 = -1;
    CHECK(!mcWideBand(l, m, r, 1024, &r0, &r1) && r0 == -1 && r1 == -1);
    for (int i = 100; i < 140; ++i) l[i] = m[i] = r[i] = MC_WIDE_ALPHA;
    CHECK(mcWideBand(l, m, r, 1024, &r0, &r1) && r0 == 100 && r1 == 140);
    // ... every one of the three is needed, and at least that much alpha
    unsigned char *const cols[3] = {l, m, r};
    for (unsigned char *c : cols) {
        c[120] = MC_WIDE_ALPHA - 1;
        CHECK(mcWideBand(l, m, r, 1024, &r0, &r1) && r0 == 100 && r1 == 120); // (the first of two runs as long)
        c[119] = 0;
        CHECK(mcWideBand(l, m, r, 1024, &r0, &r1) && r0 == 100 && r1 == 119);
        c[118] = 0;
        CHECK(mcWideBand(l, m, r, 1024, &r0, &r1) && r0 == 121 && r1 == 140);
        c[118] = 255;
        c[119] = c[120] = 255;
        CHECK(mcWideBand(l, m, r, 1024, &r0, &r1) && r0 == 100 && r1 == 140);
    }
    // ... a longer run elsewhere wins; one column alone is nothing
    for (int i = 500; i < 541; ++i) l[i] = m[i] = r[i] = 200;
    for (int i = 700; i < 1000; ++i) m[i] = 255;
    CHECK(mcWideBand(l, m, r, 1024, &r0, &r1) && r0 == 500 && r1 == 541);
    // ... not a sliver, not a sheet: from a 256th of the rows to a fifth of them
    memset(l, 0, sizeof l), memset(m, 0, sizeof m), memset(r, 0, sizeof r);
    for (int i = 0; i < 3; ++i) l[i] = m[i] = r[i] = 255;
    r0 = r1 = -1;
    CHECK(!mcWideBand(l, m, r, 1024, &r0, &r1) && r0 == -1 && r1 == -1);
    l[3] = m[3] = r[3] = 255;
    CHECK(mcWideBand(l, m, r, 1024, &r0, &r1) && r0 == 0 && r1 == 4);
    CHECK(!mcWideBand(l, m, r, 1025, &r0, &r1));
    for (int i = 0; i < 204; ++i) l[i] = m[i] = r[i] = 255;
    CHECK(mcWideBand(l, m, r, 1020, &r0, &r1) && r0 == 0 && r1 == 204);
    CHECK(!mcWideBand(l, m, r, 1019, &r0, &r1));
    l[1023] = m[1023] = r[1023] = 255; // (the last row is looked at)
    for (int i = 1000; i < 1023; ++i) l[i] = m[i] = r[i] = 255;
    memset(l, 0, 204), memset(m, 0, 204), memset(r, 0, 204);
    CHECK(mcWideBand(l, m, r, 1024, &r0, &r1) && r0 == 1000 && r1 == 1024);

    // ... one row of 256 is a band, at its place; rows beyond the count are not looked at
    memset(l, 0, sizeof l), memset(m, 0, sizeof m), memset(r, 0, sizeof r);
    l[0] = m[0] = r[0] = 255;
    CHECK(mcWideBand(l, m, r, 256, &r0, &r1) && r0 == 0 && r1 == 1);
    l[0] = 0, l[5] = m[5] = r[5] = 255;
    CHECK(mcWideBand(l, m, r, 256, &r0, &r1) && r0 == 5 && r1 == 6);
    for (int i = 990; i < 1006; ++i) l[i] = m[i] = r[i] = 255;
    CHECK(mcWideBand(l, m, r, 1000, &r0, &r1) && r0 == 990 && r1 == 1000);

    // taken out of the near frame's and the far parts, added as one far part
    McRects q = {};
    mcAdd(q, 0.25f, 0.125f, 0.75f, 0.75f, MC_FAR);      // the middle
    mcAdd(q, 0, 0.125f, 0.25f, 0.75f, MC_NEAR);         // a column
    mcAdd(q, 0, 0, 1, 0.125f, MC_NEAR);                 // the top strip: not met
    mcAdd(q, 0.5f, 0.25f, 0.625f, 0.5f, MC_FAR_OPAQUE); // a window: left as it is
    mcAdd(q, 0.375f, 0.25f, 0.5f, 0.5f, MC_FAR_SMALL);  // a moved part: left as it is
    mcAdd(q, 0.75f, 0.25f, 1, 0.5f, (float)MC_GLASS);   // a part on the glass: left as it is
    mcAdd(q, 0.75f, 0.3125f, 1, 0.75f, MC_NEAR);        // a part that begins in the band: nothing above
    mcAdd(q, 0.75f, 0.125f, 1, 0.34375f, MC_NEAR);      // one that ends in it: nothing below
    McRects before = q;
    mcWideOut(q, 0.375f, 0.375f, 1.25f); // (empty: nothing happens)
    CHECK(q.n == before.n && memcmp(&q, &before, sizeof q) == 0);
    mcWideOut(q, 0.3125f, 0.375f, 1.25f);
    CHECK(q.n == 13);
    const float want[13][5] = {{0.25f, 0.125f, 0.75f, 0.3125f, MC_FAR},
                               {0, 0.125f, 0.25f, 0.3125f, MC_NEAR},
                               {0, 0, 1, 0.125f, MC_NEAR},
                               {0.5f, 0.25f, 0.625f, 0.5f, MC_FAR_OPAQUE},
                               {0.375f, 0.25f, 0.5f, 0.5f, MC_FAR_SMALL},
                               {0.75f, 0.25f, 1, 0.3125f, (float)MC_GLASS},
                               {0.75f, 0.375f, 1, 0.5f, (float)MC_GLASS},
                               {0.75f, 0.3125f, 1, 0.3125f, MC_NEAR},
                               {0.75f, 0.125f, 1, 0.3125f, MC_NEAR},
                               {0.25f, 0.375f, 0.75f, 0.75f, MC_FAR},
                               {0, 0.375f, 0.25f, 0.75f, MC_NEAR},
                               {0.75f, 0.375f, 1, 0.75f, MC_NEAR},
                               {0, 0.3125f, 1.25f, 0.375f, MC_FAR}};
    for (int i = 0; i < 13; ++i)
        for (int k = 0; k < 5; ++k) CHECK(q.rc[i][k] == want[i][k]);
    // a part that only touches the band is not met
    q = {};
    mcAdd(q, 0, 0.125f, 1, 0.25f, MC_NEAR);
    mcAdd(q, 0, 0.5f, 1, 0.75f, MC_FAR);
    const float stale[5] = {0, 0.125f, 1, 0.75f, MC_NEAR}; // (what lies behind the list's end is not a part)
    memcpy(q.rc[2], stale, sizeof stale);
    mcWideOut(q, 0.25f, 0.5f, 1);
    CHECK(q.n == 3 && q.rc[0][3] == 0.25f && q.rc[1][1] == 0.5f && q.rc[2][1] == 0.25f && q.rc[2][3] == 0.5f);

    // the HUD's parts with a band: as without, the band taken out; none: as ever
    McHud h = {};
    h.T = 0.125f, h.B = 0.75f, h.L = 0.25f, h.R = 0.75f, h.UR = 1;
    McRects a = {}, b = {};
    mcHudRects(h, a);
    h.wide[0] = 0.3125f, h.wide[1] = 0.375f;
    mcHudRects(h, b);
    CHECK(mcWideOut(a, 0.3125f, 0.375f, 1));
    mcToFront(a); // (the band is the first part)
    CHECK(a.n == b.n && a.n == 9 && memcmp(a.rc, b.rc, sizeof(float) * 5 * a.n) == 0);
    CHECK(b.rc[0][4] == MC_FAR && b.rc[0][0] == 0 && b.rc[0][1] == 0.3125f && b.rc[0][2] == 1 && b.rc[0][3] == 0.375f);
    // ... also where the parts are too many for the cross-hair's own
    h.cross[0] = 0.4375f, h.cross[1] = 0.4375f, h.cross[2] = 0.5625f, h.cross[3] = 0.5625f;
    mcHudRects(h, b, 9);
    CHECK(b.n == a.n && memcmp(a.rc, b.rc, sizeof(float) * 5 * a.n) == 0);
    mcHudRects(h, b);
    CHECK(b.n == 13 && b.rc[0][4] == MC_FAR && b.rc[0][0] == 0 && b.rc[0][2] == 1 && b.rc[0][1] == 0.3125f);

    // windows: one outside the band's rows (the target's view in its corner) leaves the band in one piece; one
    // in its rows keeps the parts as they are without a band
    McHud w = {};
    w.T = 0.125f, w.B = 0.75f, w.L = 0.25f, w.R = 0.75f, w.UR = 1;
    w.nCam = 1;
    const float corner[4] = {0, 0.8125f, 0.125f, 0.9375f};
    memcpy(w.cam[0], corner, sizeof corner);
    McRects plain = {}, banded = {};
    mcHudRects(w, plain);
    w.wide[0] = 0.3125f, w.wide[1] = 0.375f;
    CHECK(mcWideFree(w));
    mcHudRects(w, banded);
    mcWideOut(plain, 0.3125f, 0.375f, 1);
    mcToFront(plain);
    CHECK(banded.n == plain.n && memcmp(banded.rc, plain.rc, sizeof(float) * 5 * plain.n) == 0);
    CHECK(banded.rc[0][4] == MC_FAR && banded.rc[0][1] == 0.3125f);
    // (a window that ends where the band begins, or begins where it ends, is not in its rows)
    w.cam[0][1] = 0.125f, w.cam[0][3] = 0.3125f;
    CHECK(mcWideFree(w));
    w.cam[0][1] = 0.375f, w.cam[0][3] = 0.5f;
    CHECK(mcWideFree(w));
    w.cam[0][1] = 0.125f, w.cam[0][3] = 0.34375f; // (its lower part in the band)
    CHECK(!mcWideFree(w));
    w.cam[0][1] = 0.34375f, w.cam[0][3] = 0.5f; // (its upper part)
    CHECK(!mcWideFree(w));
    w.wide[0] = w.wide[1] = 0;
    mcHudRects(w, plain);
    w.wide[0] = 0.3125f, w.wide[1] = 0.375f;
    mcHudRects(w, banded);
    CHECK(banded.n == plain.n && memcmp(banded.rc, plain.rc, sizeof(float) * 5 * plain.n) == 0);
    mcHudRects(w, banded, 1); // (... also where the parts are too many)
    McRects few = {};
    w.wide[0] = w.wide[1] = 0;
    mcHudRects(w, few, 1);
    CHECK(banded.n == few.n && memcmp(banded.rc, few.rc, sizeof(float) * 5 * few.n) == 0);
    // every window counts: the second one in the band's rows; a window that is not one (beyond nCam) does not
    w.wide[0] = 0.3125f, w.wide[1] = 0.375f;
    memcpy(w.cam[0], corner, sizeof corner);
    const float mid[4] = {0.375f, 0.25f, 0.625f, 0.5f};
    memcpy(w.cam[1], mid, sizeof mid);
    CHECK(mcWideFree(w));
    w.nCam = 2;
    CHECK(!mcWideFree(w));

    // the list's last part made its first: the others move on, one place each; a list of one stays
    McRects tf = {};
    mcAdd(tf, 0, 0, 0.25f, 0.25f, 10), mcAdd(tf, 0.25f, 0, 0.5f, 0.25f, 11), mcAdd(tf, 0.5f, 0.125f, 0.75f, 0.5f, 12);
    const float beyond5[5] = {9, 9, 9, 9, 99};
    memcpy(tf.rc[3], beyond5, sizeof beyond5);
    mcToFront(tf);
    CHECK(tf.n == 3 && tf.rc[0][4] == 12 && tf.rc[1][4] == 10 && tf.rc[2][4] == 11 && tf.rc[3][4] == 99);
    CHECK(tf.rc[0][0] == 0.5f && tf.rc[0][1] == 0.125f && tf.rc[0][2] == 0.75f && tf.rc[0][3] == 0.5f);
    CHECK(tf.rc[1][0] == 0 && tf.rc[1][2] == 0.25f && tf.rc[2][0] == 0.25f && tf.rc[2][2] == 0.5f);
    tf.n = 1;
    mcToFront(tf);
    CHECK(tf.rc[0][4] == 12 && tf.rc[1][4] == 10);
    // no band: nothing happens, and it is told
    McRects nb = {};
    mcAdd(nb, 0, 0, 1, 1, MC_FAR);
    CHECK(!mcWideOut(nb, 0.5f, 0.5f, 1) && !mcWideOut(nb, 0.5f, 0.25f, 1) && nb.n == 1 && nb.rc[0][3] == 1);
    // the parts on the glass kept as they are (asked for so): the band out of the others alone
    McRects gk = {};
    mcAdd(gk, 0, 0, 0.25f, 0.5f, MC_GLASS), mcAdd(gk, 0.25f, 0.125f, 0.75f, 0.75f, MC_FAR);
    CHECK(mcWideOut(gk, 0.3125f, 0.375f, 1, false) && gk.n == 4);
    CHECK(gk.rc[0][4] == MC_GLASS && gk.rc[0][3] == 0.5f && gk.rc[1][3] == 0.3125f && gk.rc[2][1] == 0.375f);
    CHECK(gk.rc[3][4] == MC_FAR && gk.rc[3][1] == 0.3125f);
    // the HUD's parts where the runtime shows fewer than there are: first without the cross-hair's own part, then
    // with the glass's parts whole - and with as many as it shows, nothing is given up
    McHud many = {};
    many.T = 0.125f, many.B = 0.75f, many.L = 0.25f, many.R = 0.75f, many.UR = 1;
    many.cross[0] = 0.4375f, many.cross[1] = 0.4375f, many.cross[2] = 0.5625f, many.cross[3] = 0.5625f;
    many.nGlass = 1;
    const float pane[4] = {0, 0.25f, 0.25f, 0.5f};
    memcpy(many.glass[0], pane, sizeof pane);
    many.wide[0] = 0.3125f, many.wide[1] = 0.375f;
    McRects full = {}, noCross = {}, glassWhole = {}, got = {};
    mcHudRectsWith(many, full, true);
    mcWideOut(full, 0.3125f, 0.375f, 1), mcToFront(full);
    mcHudRectsWith(many, noCross, false);
    mcWideOut(noCross, 0.3125f, 0.375f, 1), mcToFront(noCross);
    mcHudRectsWith(many, glassWhole, false);
    mcWideOut(glassWhole, 0.3125f, 0.375f, 1, false), mcToFront(glassWhole);
    CHECK(full.n > noCross.n && noCross.n == glassWhole.n + 1);
    mcHudRects(many, got, full.n);
    CHECK(got.n == full.n && memcmp(got.rc, full.rc, sizeof(float) * 5 * full.n) == 0);
    mcHudRects(many, got, full.n - 1);
    CHECK(got.n == noCross.n && memcmp(got.rc, noCross.rc, sizeof(float) * 5 * noCross.n) == 0);
    mcHudRects(many, got, noCross.n);
    CHECK(got.n == noCross.n && memcmp(got.rc, noCross.rc, sizeof(float) * 5 * noCross.n) == 0);
    mcHudRects(many, got, noCross.n - 1);
    CHECK(got.n == glassWhole.n && memcmp(got.rc, glassWhole.rc, sizeof(float) * 5 * glassWhole.n) == 0);
    mcHudRects(many, got, 1); // (fewer still: the last way stands, the band first)
    CHECK(got.n == glassWhole.n && got.rc[0][4] == MC_FAR && got.rc[0][1] == 0.3125f && got.rc[0][2] == 1);

    // a part put into the list at a place: what stood there moves on; slivers and a full list: not
    McRects li = {};
    mcAdd(li, 0, 0, 0.25f, 0.25f, 10), mcAdd(li, 0.25f, 0, 0.5f, 0.25f, 11), mcAdd(li, 0.5f, 0, 0.75f, 0.25f, 12);
    CHECK(mcInsert(li, 1, 0.125f, 0.5f, 0.375f, 0.75f, 13) && li.n == 4);
    CHECK(li.rc[0][4] == 10 && li.rc[1][4] == 13 && li.rc[2][4] == 11 && li.rc[3][4] == 12);
    CHECK(li.rc[1][0] == 0.125f && li.rc[1][1] == 0.5f && li.rc[1][2] == 0.375f && li.rc[1][3] == 0.75f);
    CHECK(li.rc[2][0] == 0.25f && li.rc[2][2] == 0.5f && li.rc[3][0] == 0.5f && li.rc[3][2] == 0.75f);
    CHECK(mcInsert(li, 4, 0, 0.5f, 0.125f, 0.75f, 14) && li.n == 5 && li.rc[4][4] == 14 && li.rc[3][4] == 12);
    CHECK(mcInsert(li, 0, 0, 0.5f, 0.125f, 0.75f, 15) && li.n == 6 && li.rc[0][4] == 15 && li.rc[5][4] == 14);
    CHECK(!mcInsert(li, 1, 0.5f, 0.5f, 0.505f, 0.75f, 16) && !mcInsert(li, 1, 0.5f, 0.5f, 0.75f, 0.505f, 16));
    CHECK(mcInsert(li, 1, 0.5f, 0.5f, 0.50625f, 0.75f, 16) && mcInsert(li, 1, 0.5f, 0.5f, 0.75f, 0.50625f, 17));
    CHECK(li.n == 8 && li.rc[1][4] == 17 && li.rc[2][4] == 16 && li.rc[3][4] == 10);
    CHECK(!mcInsert(li, 1, 0, 0.5f, 0.005f, 0.75f, 16) && !mcInsert(li, 1, 0.5f, 0, 0.75f, 0.005f, 16) && li.n == 8);
    while (li.n < MC_RECTS - 1) mcAdd(li, 0, 0, 0.5f, 0.5f, 1);
    CHECK(mcInsert(li, 2, 0, 0, 0.5f, 0.5f, 18) && li.n == MC_RECTS && li.rc[2][4] == 18 && li.rc[3][4] == 16);
    CHECK(!mcInsert(li, 2, 0, 0, 0.5f, 0.5f, 19) && li.n == MC_RECTS && li.rc[2][4] == 18);

    // the parts on the glass lose the band's rows as well; what is left of one below the band comes right after
    // it, before the window that lies over it. A window, and a part that does not reach the band, stay
    McRects g = {};
    mcAdd(g, 0, 0, 0.25f, 0.5f, MC_GLASS);                      // (the band runs through it)
    mcAdd(g, 0.0625f, 0.4375f, 0.1875f, 0.5f, MC_GLASS_OPAQUE); // (a window in its lower part)
    mcAdd(g, 0.75f, 0, 1, 0.25f, MC_GLASS + 1);                 // (above the band)
    mcAdd(g, 0.75f, 0.25f, 1, 0.34375f, MC_GLASS_OPAQUE - 1);   // (ends in the band: nothing left below it)
    mcAdd(g, 0.25f, 0.125f, 0.75f, 0.75f, MC_FAR);
    mcAdd(g, 0.5f, 0.25f, 0.75f, 0.5f, MC_GLASS_OPAQUE + 1); // (a window in the band's rows: left as it is)
    mcAdd(g, 0.5f, 0.25f, 0.75f, 0.5f, MC_FAR_SMALL);        // (a moved part: as well)
    mcWideOut(g, 0.3125f, 0.375f, 1);
    CHECK(g.n == 10);
    CHECK(g.rc[0][4] == MC_GLASS && g.rc[0][1] == 0 && g.rc[0][3] == 0.3125f);
    CHECK(g.rc[1][4] == MC_GLASS && g.rc[1][0] == 0 && g.rc[1][1] == 0.375f && g.rc[1][2] == 0.25f &&
          g.rc[1][3] == 0.5f);
    CHECK(g.rc[2][4] == MC_GLASS_OPAQUE && g.rc[2][1] == 0.4375f && g.rc[2][3] == 0.5f);
    CHECK(g.rc[3][4] == MC_GLASS + 1 && g.rc[3][1] == 0 && g.rc[3][3] == 0.25f);
    CHECK(g.rc[4][4] == MC_GLASS_OPAQUE - 1 && g.rc[4][1] == 0.25f && g.rc[4][3] == 0.3125f);
    CHECK(g.rc[5][4] == MC_FAR && g.rc[5][3] == 0.3125f);
    CHECK(g.rc[6][4] == MC_GLASS_OPAQUE + 1 && g.rc[6][1] == 0.25f && g.rc[6][3] == 0.5f);
    CHECK(g.rc[7][4] == MC_FAR_SMALL && g.rc[7][1] == 0.25f && g.rc[7][3] == 0.5f);
    CHECK(g.rc[8][4] == MC_FAR && g.rc[8][1] == 0.375f && g.rc[8][3] == 0.75f);
    CHECK(g.rc[9][4] == MC_FAR && g.rc[9][0] == 0 && g.rc[9][1] == 0.3125f && g.rc[9][2] == 1 && g.rc[9][3] == 0.375f);
    // (two parts on the glass one after the other, both cut: the second one is found behind the first one's rest)
    g = {};
    mcAdd(g, 0, 0, 0.25f, 0.5f, MC_GLASS), mcAdd(g, 0.75f, 0.25f, 1, 0.75f, MC_GLASS + 1);
    mcWideOut(g, 0.3125f, 0.375f, 1);
    CHECK(g.n == 5 && g.rc[0][4] == MC_GLASS && g.rc[1][4] == MC_GLASS && g.rc[2][4] == MC_GLASS + 1);
    CHECK(g.rc[3][4] == MC_GLASS + 1 && g.rc[2][3] == 0.3125f && g.rc[3][1] == 0.375f && g.rc[3][3] == 0.75f);
    CHECK(g.rc[1][3] == 0.5f && g.rc[4][4] == MC_FAR);
    // (the first window's kind is no part on the glass; and what lies behind the list's end is no part at all)
    g = {};
    mcAdd(g, 0, 0.25f, 0.25f, 0.5f, MC_GLASS_OPAQUE);
    const float staleGlass[5] = {0.5f, 0.25f, 0.75f, 0.5f, MC_GLASS};
    memcpy(g.rc[1], staleGlass, sizeof staleGlass);
    mcWideOut(g, 0.3125f, 0.375f, 1);
    CHECK(g.n == 2 && g.rc[0][4] == MC_GLASS_OPAQUE && g.rc[0][1] == 0.25f && g.rc[0][3] == 0.5f);
    CHECK(g.rc[1][4] == MC_FAR && g.rc[1][1] == 0.3125f && g.rc[1][3] == 0.375f);
    // (a part on the glass that only touches the band - ends where it begins, begins where it ends - is not met)
    g = {};
    mcAdd(g, 0, 0.125f, 0.25f, 0.3125f, MC_GLASS), mcAdd(g, 0, 0.375f, 0.25f, 0.5f, MC_GLASS);
    mcWideOut(g, 0.3125f, 0.375f, 1);
    CHECK(g.n == 3 && g.rc[0][3] == 0.3125f && g.rc[1][1] == 0.375f && g.rc[1][4] == MC_GLASS && g.rc[2][4] == MC_FAR);
    // (a part on the glass that begins in the band: nothing of it above, the rest below)
    g = {};
    mcAdd(g, 0, 0.34375f, 0.25f, 0.5f, MC_GLASS);
    mcWideOut(g, 0.3125f, 0.375f, 1);
    CHECK(g.n == 3 && g.rc[0][1] == 0.34375f && g.rc[0][3] == 0.34375f && g.rc[1][1] == 0.375f && g.rc[1][3] == 0.5f);
}
static void testFogCut() {
    // to a sixteenth beyond the fog's end
    CHECK(mcFogCut(195, 910, 4000) == 966.875f);
    CHECK(mcFogCut(0, 1024, 4000) == 1088);
    // not where the far plane is as near already, and never farther than it
    CHECK(mcFogCut(0, 1024, 1088) == 0 && mcFogCut(0, 1024, 1089) == 1088 && mcFogCut(0, 1024, 500) == 0);
    // no fog (mw4hook gives 0, 0), or what is no fog's values
    CHECK(mcFogCut(0, 0, 4000) == 0);
    CHECK(mcFogCut(-1, 1024, 4000) == 0 && mcFogCut(1024, 1024, 4000) == 0 && mcFogCut(1025, 1024, 4000) == 0);
    CHECK(mcFogCut(0, MC_FOG_LEAST, 4000) == 68 && mcFogCut(0, MC_FOG_LEAST - 1, 4000) == 0);
    CHECK(mcFogCut(8, 16, 4000) == 0 && mcFogCut(NAN, 1024, 4000) == 0 && mcFogCut(0, NAN, 4000) == 0);
    CHECK(mcFogCut(0, 1024, NAN) == 0);
}
static void testHold() {
    // a menu: nothing held, whatever the state was
    McHold h = {MC_HOLD_FADING, 7, 2, 5};
    CHECK(mcHoldStep(h, false, true, 100) == 0 && h.state == MC_HOLD_IDLE && h.n == 0 && h.ok == 0 && h.t0 == 0);
    // a battle begins: dark, until the complete world was drawn three frames in a row
    CHECK(mcHoldStep(h, true, false, 1000) == 1 && h.state == MC_HOLD_DARK && h.n == 1 && h.ok == 0 && h.t0 == 1000);
    CHECK(mcHoldStep(h, true, true, 1010) == 1 && h.n == 2 && h.ok == 1 && h.t0 == 1000);
    CHECK(mcHoldStep(h, true, true, 1020) == 1 && h.ok == 2);
    CHECK(mcHoldStep(h, true, false, 1030) == 1 && h.ok == 0 && h.state == MC_HOLD_DARK); // (not in a row)
    CHECK(mcHoldStep(h, true, true, 1040) == 1 && mcHoldStep(h, true, true, 1050) == 1 && h.state == MC_HOLD_DARK);
    CHECK(mcHoldStep(h, true, true, 2000) == 1 && h.state == MC_HOLD_FADING && h.t0 == 2000 && h.n == 7 && h.ok == 3);
    // ... then the picture comes up in half a second
    CHECK(mcHoldStep(h, true, false, 2125) == 0.75f && h.state == MC_HOLD_FADING && h.n == 7);
    CHECK(mcHoldStep(h, true, false, 2375) == 0.25f && h.t0 == 2000);
    CHECK(mcHoldStep(h, true, false, 2500) == 0 && h.state == MC_HOLD_SHOWN);
    CHECK(mcHoldStep(h, true, false, 2600) == 0 && h.state == MC_HOLD_SHOWN && h.t0 == 2000);
    CHECK(mcHoldStep(h, true, true, 9000) == 0 && h.state == MC_HOLD_SHOWN && h.n == 7);
    // a world complete from the first frame on (back from the options' screen): shown without the fade
    h = {};
    CHECK(mcHoldStep(h, true, true, 50) == 1 && mcHoldStep(h, true, true, 60) == 1);
    CHECK(mcHoldStep(h, true, true, 70) == 0 && h.state == MC_HOLD_SHOWN && h.t0 == 70);
    CHECK(mcHoldStep(h, true, false, 80) == 0);
    // a world that never says so: shown after four seconds, with the fade
    h = {};
    CHECK(mcHoldStep(h, true, false, 100) == 1 && mcHoldStep(h, true, false, 4099) == 1 && h.state == MC_HOLD_DARK);
    CHECK(mcHoldStep(h, true, false, 4100) == 1 && h.state == MC_HOLD_FADING && h.t0 == 4100 && h.n == 3);
    CHECK(mcHoldStep(h, true, false, 4350) == 0.5f);
    CHECK(mcHoldStep(h, true, false, 4601) == 0 && h.state == MC_HOLD_SHOWN);
    // ... complete in the very frame the time is up: the complete world's way
    h = {};
    CHECK(mcHoldStep(h, true, false, 0) == 1 && mcHoldStep(h, true, true, 10) == 1 &&
          mcHoldStep(h, true, true, 20) == 1);
    CHECK(mcHoldStep(h, true, true, 5000) == 1 && h.state == MC_HOLD_FADING && h.t0 == 5000);
    // the next battle is held anew
    CHECK(mcHoldStep(h, false, false, 6000) == 0 && mcHoldStep(h, true, false, 7000) == 1 && h.t0 == 7000 && h.n == 1);
    // mw4hook's interface: the longest time dark is told with each frame - longer while the renderer still loads
    h = {};
    CHECK(mcHoldStep(h, true, false, 100, 20000) == 1 && mcHoldStep(h, true, false, 4100, 20000) == 1 &&
          h.state == MC_HOLD_DARK);
    CHECK(mcHoldStep(h, true, false, 20099, 20000) == 1 && h.state == MC_HOLD_DARK);
    CHECK(mcHoldStep(h, true, false, 20100, 20000) == 1 && h.state == MC_HOLD_FADING && h.t0 == 20100);
    h = {};
    CHECK(mcHoldStep(h, true, false, 100, 20000) == 1 && mcHoldStep(h, true, false, 9000, 20000) == 1);
    CHECK(mcHoldStep(h, true, false, 9010, 4000) == 1 && h.state == MC_HOLD_FADING); // (the loading over, no word)
    CHECK(mcHoldMax(true) == 4000 && mcHoldMax(false) == 20000 && MC_HOLD_LOADING == 20000);
    // is the renderer done loading? Nothing made at all; the last thing made 300 ms ago and more; the clock wraps
    CHECK(mcLoadQuiet(5, 0, false) && mcLoadQuiet(1000, 990, false));
    CHECK(!mcLoadQuiet(1000, 1000, true) && !mcLoadQuiet(1299, 1000, true) && mcLoadQuiet(1300, 1000, true));
    CHECK(mcLoadQuiet(9000, 1000, true) && MC_HOLD_QUIET == 300);
    CHECK(!mcLoadQuiet(100, 0xFFFFFFF0u, true) && mcLoadQuiet(284, 0xFFFFFFF0u, true) &&
          !mcLoadQuiet(283, 0xFFFFFFF0u, true));
    CHECK(!mcLoadQuiet(1000, 1001, true) && !mcLoadQuiet(1000, 1400, true)); // (made after the frame's clock was read)
}
// the object's own method past a hook of the mod's (base.cpp)
static void testOrigOf() {
    g_test = "origOf";
    static int f[8]; // (addresses to stand for methods)
    void *const dev0 = &f[0], *const dev1 = &f[1], *const hookA = &f[2], *const ctx0 = &f[3], *const ctx1 = &f[4],
                *const hookB = &f[5], *const late = &f[6];
    void *devVt[3] = {dev0, hookA, dev0}, *ctxVt[3] = {ctx0, ctx1, ctx1}, *copyVt[3] = {ctx0, hookA, ctx1};
    static McVt t[2];
    t[0] = {};
    t[0].vt = devVt, t[0].o[1] = dev1, t[0].h[1] = hookA;
    // nothing hooked at all: the method as it stands
    CHECK(mcOrigOf(t, 0, devVt, 1) == hookA && mcOrigOf(t, 0, ctxVt, 0) == ctx0);
    // a hooked place of a known table: what the hook took the place of; a place without a hook: what stands there
    CHECK(mcOrigOf(t, 1, devVt, 1) == dev1);
    CHECK(mcOrigOf(t, 1, devVt, 0) == dev0 && mcOrigOf(t, 1, devVt, 2) == dev0);
    // another kind of object with no hook of ours: its own method, not the device's at the same number
    CHECK(mcOrigOf(t, 1, ctxVt, 1) == ctx1 && mcOrigOf(t, 1, ctxVt, 0) == ctx0);
    // a copy of a table with our hook in it: the hook's original; its other places as they stand
    CHECK(mcOrigOf(t, 1, copyVt, 1) == dev1 && mcOrigOf(t, 1, copyVt, 2) == ctx1);
    // the runtime wrote a hooked place anew, our hook is gone: what stands there now
    devVt[1] = late;
    CHECK(mcOrigOf(t, 1, devVt, 1) == late);
    devVt[1] = hookA;
    // two tables with hooks: each one's own - the known table first, whatever the other holds at that number
    t[1] = {};
    t[1].vt = ctxVt, t[1].o[1] = ctx1, t[1].h[1] = hookB, t[1].o[2] = ctx0, t[1].h[2] = hookB;
    ctxVt[1] = hookB;
    CHECK(mcOrigOf(t, 2, ctxVt, 1) == ctx1 && mcOrigOf(t, 2, devVt, 1) == dev1);
    CHECK(mcOrigOf(t, 2, ctxVt, 2) == ctx1); // (a hook recorded, another method in the place: that one)
    CHECK(mcOrigOf(t, 1, ctxVt, 1) == hookB); // (the second table not counted: not looked at)
    // a copy with the second table's hook: found past the first table, by the hook and not by the number alone
    void *copy2[3] = {dev0, hookB, hookA};
    CHECK(mcOrigOf(t, 2, copy2, 1) == ctx1);
    CHECK(mcOrigOf(t, 2, copy2, 2) == hookA); // (place 2 has a hook on record, but another one: as it stands)
    void *copy3[3] = {dev0, dev1, hookB};
    CHECK(mcOrigOf(t, 2, copy3, 2) == ctx0 && mcOrigOf(t, 2, copy3, 1) == dev1);
}
static void testShape() {
    g_test = "shape";
    const float m[12] = {0, 1, 0, 2, 0, 0, 1, 3, 1, 0, 0, 5}, want[12] = {0, 0, 1, -5, 1, 0, 0, -2, 0, 1, 0, -3};
    float o[13];
    o[12] = -77;
    mcInv34(m, o);
    for (int i = 0; i < 12; ++i) CHECK(o[i] == want[i]);
    CHECK(o[12] == -77);
    // the cockpit against the camera, in the view's axes
    const float base[12] = {0, 0, 1, 100, 1, 0, 0, 20, 0, 1, 0, -50}, A[9] = {0, 1, 0, 0, 0, 1, 1, 0, 0},
                shape[12] = {0, 0, 1, 102, 0.8, -0.6, 0, 20.5, 0.6, 0.8, 0, -50.25},
                rel[12] = {0, 0, 1, 2, 0.8, -0.6, 0, 0.5, 0.6, 0.8, 0, -0.25};
    float r[13];
    r[12] = -77;
    mcShapeInView(base, A, shape, r);
    for (int i = 0; i < 12; ++i) NEAR(r[i], rel[i]);
    CHECK(r[12] == -77);
    mcShapeInView(base, A, base, r); // the camera itself: no turn, no shift, the view's axes
    const float same[12] = {0, 0, 1, 0, 1, 0, 0, 0, 0, 1, 0, 0};
    for (int i = 0; i < 12; ++i) NEAR(r[i], same[i]);
    const float unit[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, A2[9] = {1, 2, 3, 4, 5, 6, 7, 8, 10};
    mcShapeInView(unit, A2, unit, r); // (axes that are all different: each is taken from its own place)
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) CHECK(r[i * 4 + j] == A2[j * 3 + i]);
        CHECK(r[i * 4 + 3] == 0);
    }
    // a step: the small turn and shift between two poses
    const float prev[12] = {0, 1, 0, 2, 0, 0, 1, 3, 1, 0, 0, 5},
                cur[12] = {-0.015625, 1,         -0.00390625, 1.92578125, -0.0078125, 0.00390625,
                           1,         2.9609375, 1,           0.015625,   0.0078125,  5.05859375};
    float w[3], d[3];
    CHECK(mcShapeStep(prev, cur, w, d));
    NEAR(w[0], 0.0078125f), NEAR(w[1], -0.015625f), NEAR(w[2], 0.00390625f);
    NEAR(d[0], 0.015625f), NEAR(d[1], -0.0078125f), NEAR(d[2], 0.00390625f);
    CHECK(mcShapeStep(prev, prev, w, d) && w[0] == 0 && w[1] == 0 && w[2] == 0 && d[0] == 0 && d[1] == 0 && d[2] == 0);
    // no step: a shift or a turn at the limit (under it: one)
    const float id[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    float far[12];
    for (int a = 0; a < 3; ++a) {
        memcpy(far, id, sizeof far), far[a * 4 + 3] = MC_STEP_MAX;
        CHECK(!mcShapeStep(id, far, w, d) && d[a] == MC_STEP_MAX);
        far[a * 4 + 3] = -MC_STEP_MAX;
        CHECK(!mcShapeStep(id, far, w, d));
        far[a * 4 + 3] = MC_STEP_MAX / 2;
        CHECK(mcShapeStep(id, far, w, d) && d[a] == MC_STEP_MAX / 2);
    }
    memcpy(far, id, sizeof far), far[3] = 0.04f; // (4 cm, whatever the constant says)
    CHECK(!mcShapeStep(id, far, w, d));
    far[3] = 0.03f;
    CHECK(mcShapeStep(id, far, w, d));
    const int up[3][2] = {{9, 6}, {2, 8}, {4, 1}}; // (the elements a turn about x, y, z shows in)
    for (int a = 0; a < 3; ++a) {
        memcpy(far, id, sizeof far), far[up[a][0]] = MC_STEP_MAX, far[up[a][1]] = -MC_STEP_MAX;
        CHECK(!mcShapeStep(id, far, w, d) && w[a] == MC_STEP_MAX);
        far[up[a][0]] = MC_STEP_MAX / 2, far[up[a][1]] = -MC_STEP_MAX / 2;
        CHECK(mcShapeStep(id, far, w, d) && w[a] == MC_STEP_MAX / 2 && w[(a + 1) % 3] == 0 && w[(a + 2) % 3] == 0);
        far[up[a][0]] = -MC_STEP_MAX, far[up[a][1]] = MC_STEP_MAX;
        CHECK(!mcShapeStep(id, far, w, d) && w[a] == -MC_STEP_MAX);
    }
}

// ---------------------------------------------------------------- the video of both eyes
static void testRec() {
    g_test = "rec";
    CHECK(mcRecTick(0, 60) == 0);
    CHECK(mcRecTick(0.5, 60) == 30);
    CHECK(mcRecTick(0.0166, 60) == 0 && mcRecTick(0.0167, 60) == 1);
    CHECK(mcRecTick(2.27, 50) == 113);
    CHECK(mcRecTick(-1, 60) == -1 && mcRecTick(-0.001, 60) == -1);
    // a quarter turn about z takes x to y; about x, y to z
    const float h = 0.70710678f, qz[4] = {0, 0, h, h}, qx[4] = {h, 0, 0, h}, ex[3] = {1, 0, 0}, ey[3] = {0, 1, 0};
    float o[4];
    o[3] = -77;
    mcQuatTurn(qz, ex, o);
    NEAR(o[0], 0), NEAR(o[1], 1), NEAR(o[2], 0);
    mcQuatTurn(qx, ey, o);
    NEAR(o[0], 0), NEAR(o[1], 0), NEAR(o[2], 1);
    // any turn, against its matrix
    const float q[4] = {0.1f, 0.2f, 0.3f, 0.92736185f}, v[3] = {1, -2, 3};
    mcQuatTurn(q, v, o);
    NEAR(o[0], 3.0656684f), NEAR(o[1], -1.2f), NEAR(o[2], 1.7781105f);
    CHECK(o[3] == -77);
    CHECK(mcTanPlace(-1.376f, -1.376f, 0.839f) == -1 && mcTanPlace(0.839f, -1.376f, 0.839f) == 1);
    NEAR(mcTanPlace(0, -1.376f, 0.839f), 0.2424379f);
    NEAR(mcTanPlace(0.5f, -1, 3), -0.25f);
    // an eye that looks straight ahead from the origin, its picture between tangents of 1: a point 2 m ahead
    const float none[4] = {0, 0, 0, 1}, zero[3] = {0, 0, 0}, sym[4] = {-1, 1, 1, -1}, a[3] = {1, 0.5f, -2};
    mcEyeClip(a, zero, none, sym, o);
    NEAR(o[0], 1), NEAR(o[1], 0.5f), NEAR(o[2], 2);
    CHECK(o[3] == -77);
    // a headset's own view (wider to the outside and downwards), the eye turned and not at the origin
    const float tn[4] = {-1.376f, 0.839f, 0.966f, -1.428f}, p[3] = {0.5f, 1.25f, -3}, pos[3] = {0.1f, -0.2f, 0.3f};
    mcEyeClip(p, pos, q, tn, o);
    NEAR(o[0], 2.6759133f), NEAR(o[1], 0.5125773f), NEAR(o[2], 2.8925570f);
    // behind the eye: no positive distance
    const float b[3] = {0, 0, 1};
    mcEyeClip(b, zero, none, sym, o);
    CHECK(o[2] == -1);
}

static void testPace() {
    const long long P = 13888889; // 72 Hz in nanoseconds
    CHECK(mcPaceStand(P, P) == 1 && mcPaceStand(2 * P, P) == 2 && mcPaceStand(0, P) == 0 && mcPaceStand(P, 0) == 0);
    CHECK(mcPaceStand(P + P / 3, P) == 1 && mcPaceStand(P + P * 2 / 3, P) == 2 && mcPaceStand(-P, P) == 0);
    const double ms = 13.9; // about 72 Hz: 72 of them are a second without doubt from rounding
    // every frame in time, jittering a little: no half rate, however long
    McPace p = {};
    for (int i = 0; i < 1000; ++i) CHECK(!mcPaceStep(p, i % 2 ? ms * 1.2 : ms * 0.8, 10, ms));
    // two late frames in a second: still full rate (one hitch is not a frame rate)
    p = {};
    for (int i = 0; i < 80; ++i) mcPaceStep(p, i == 10 || i == 40 ? 2 * ms : ms, 10, ms);
    CHECK(!p.half);
    // three late frames inside one second: half rate, from the frame that ends the second on
    p = {};
    bool any = false;
    for (int i = 0; i < 65; ++i) any |= mcPaceStep(p, i % 20 == 5 ? 2 * ms : ms, 13, ms);
    CHECK(!any && p.late == 3);
    NEAR((float)p.winMs, (float)(68 * ms));
    CHECK(!mcPaceStep(p, ms, 13, ms) && !mcPaceStep(p, ms, 13, ms) && !mcPaceStep(p, ms, 13, ms)); // 71 periods
    CHECK(mcPaceStep(p, ms, 13, ms));                                                             // 72: a second
    // late is more than 1.25 periods: an 80-frame game at 90 Hz (12.5 ms against 11.1) is not, a 70-frame one is
    p = {};
    for (int i = 0; i < 200; ++i) CHECK(!mcPaceStep(p, 12.5, 12, 11.111111));
    p = {};
    int n = 0;
    while (!mcPaceStep(p, 14.3, 13, 11.111111) && n < 200) ++n;
    CHECK(n == 69);
    // a 42-frame game at 72 Hz, its frames 20 to 28 ms apart: half rate after a second
    p = {};
    n = 0;
    while (!mcPaceStep(p, 20 + (n % 5) * 2, 23, ms) && n < 100) ++n;
    CHECK(n > 35 && n < 50);
    // at half rate: a game slower than 0.8 of a period stays there
    for (int i = 0; i < 1000; ++i) CHECK(mcPaceStep(p, 2 * ms, 12, ms));
    // a game fast again: back to full rate after two seconds (72 frames two periods apart), not before
    for (int i = 0; i < 71; ++i) CHECK(mcPaceStep(p, 2 * ms, 9, ms));
    CHECK(!mcPaceStep(p, 2 * ms, 9, ms) && p.winMs == 0 && p.late == 0);
    // a single slow frame in between starts the two seconds again
    p.half = true, p.fastMs = 0;
    for (int i = 0; i < 60; ++i) mcPaceStep(p, 2 * ms, 9, ms);
    CHECK(mcPaceStep(p, 2 * ms, 12, ms) && p.fastMs == 0);
    for (int i = 0; i < 71; ++i) CHECK(mcPaceStep(p, 2 * ms, 9, ms));
    CHECK(!mcPaceStep(p, 2 * ms, 9, ms));
    // no period known, or no time: nothing changes
    p = {};
    for (int i = 0; i < 100; ++i) CHECK(!mcPaceStep(p, 50, 50, 0) && !mcPaceStep(p, -1, 50, ms));
    // the time half rate ends the next frame at: two periods on, less the mod's own work (at most half a period)
    CHECK(mcPaceDue(1000, 100, 10) == 1190 && mcPaceDue(1000, 100, 0) == 1200);
    CHECK(mcPaceDue(1000, 100, -5) == 1200 && mcPaceDue(1000, 100, 80) == 1150);
}

static void testTurn() {
    float q[4], o[4];
    const float I[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    mcQuatFromM(I, q);
    CHECK(q[0] == 0 && q[1] == 0 && q[2] == 0 && q[3] == 1);
    // 90 degrees about y, about x, about z (row-major, column vectors); and half a turn about each axis
    const float Ry[9] = {0, 0, 1, 0, 1, 0, -1, 0, 0}, Rx[9] = {1, 0, 0, 0, 0, -1, 0, 1, 0},
                Rz[9] = {0, -1, 0, 1, 0, 0, 0, 0, 1};
    mcQuatFromM(Ry, q);
    NEAR(q[0], 0), NEAR(q[1], 0.70710678f), NEAR(q[2], 0), NEAR(q[3], 0.70710678f);
    mcQuatFromM(Rx, q);
    NEAR(q[0], 0.70710678f), NEAR(q[1], 0), NEAR(q[2], 0), NEAR(q[3], 0.70710678f);
    mcQuatFromM(Rz, q);
    NEAR(q[0], 0), NEAR(q[1], 0), NEAR(q[2], 0.70710678f), NEAR(q[3], 0.70710678f);
    const float Hx[9] = {1, 0, 0, 0, -1, 0, 0, 0, -1}, Hy[9] = {-1, 0, 0, 0, 1, 0, 0, 0, -1},
                Hz[9] = {-1, 0, 0, 0, -1, 0, 0, 0, 1};
    mcQuatFromM(Hx, q);
    NEAR(q[0], 1), NEAR(q[1], 0), NEAR(q[2], 0), NEAR(q[3], 0);
    mcQuatFromM(Hy, q);
    NEAR(q[0], 0), NEAR(q[1], 1), NEAR(q[2], 0), NEAR(q[3], 0);
    mcQuatFromM(Hz, q);
    NEAR(q[0], 0), NEAR(q[1], 0), NEAR(q[2], 1), NEAR(q[3], 0);
    // the camera turned by 0.2 rad about its y between two frames, the view's axes the camera's own
    const float c = cosf(0.2f), sn = sinf(0.2f);
    const float B0[12] = {1, 0, 0, 5, 0, 1, 0, 6, 0, 0, 1, 7}, B1[12] = {c, 0, sn, 9, 0, 1, 0, 8, -sn, 0, c, 7};
    mcTurnQuat(B1, B0, I, q);
    NEAR(q[0], 0), NEAR(q[1], 0.09983342f), NEAR(q[2], 0), NEAR(q[3], 0.99500417f);
    mcTurnQuat(B0, B1, I, q); // and back
    NEAR(q[1], -0.09983342f), NEAR(q[3], 0.99500417f);
    mcTurnQuat(B1, B1, I, q); // no turn
    NEAR(q[0], 0), NEAR(q[1], 0), NEAR(q[2], 0), NEAR(q[3], 1);
    // about the camera's x (a nod): the view's z is the other way round, the turn about x too
    const float B2[12] = {1, 0, 0, 0, 0, c, -sn, 0, 0, sn, c, 0};
    mcTurnQuat(B2, B0, I, q);
    NEAR(q[0], 0.09983342f), NEAR(q[1], 0), NEAR(q[2], 0), NEAR(q[3], 0.99500417f);
    // the view's axes not the camera's: view x = camera z, view y = camera x, view z = camera y (a column each)
    const float A[9] = {0, 1, 0, 0, 0, 1, 1, 0, 0};
    mcTurnQuat(B1, B0, A, q); // the camera's y is the view's z
    NEAR(q[0], 0), NEAR(q[1], 0), NEAR(q[2], -0.09983342f), NEAR(q[3], 0.99500417f);
    // a part of a turn, more of it, back
    const float t[4] = {0, 0.09983342f, 0, 0.99500417f};
    mcQuatPow(t, 0.5f, o);
    NEAR(o[0], 0), NEAR(o[1], 0.04997917f), NEAR(o[2], 0), NEAR(o[3], 0.99875026f);
    mcQuatPow(t, 2, o);
    NEAR(o[1], 0.19866933f), NEAR(o[3], 0.98006658f);
    mcQuatPow(t, -1, o);
    NEAR(o[1], -0.09983342f), NEAR(o[3], 0.99500417f);
    mcQuatPow(t, 0, o);
    CHECK(o[0] == 0 && o[1] == 0 && o[2] == 0 && o[3] == 1);
    const float neg[4] = {0, -0.09983342f, 0, -0.99500417f}; // the same turn, the quaternion's other sign
    mcQuatPow(neg, 0.5f, o);
    NEAR(o[1], 0.04997917f), NEAR(o[3], 0.99875026f);
    const float none[4] = {0, 0, 0, 1}, x3[4] = {0.6f, 0, 0.8f, 0};
    mcQuatPow(none, 3, o);
    CHECK(o[0] == 0 && o[1] == 0 && o[2] == 0 && o[3] == 1);
    mcQuatPow(x3, 0.5f, o); // half of a half turn about (0.6, 0, 0.8)
    NEAR(o[0], 0.6f * 0.70710678f), NEAR(o[1], 0), NEAR(o[2], 0.8f * 0.70710678f), NEAR(o[3], 0.70710678f);
    // a turn as a vector of degrees
    float rv[3];
    mcQuatRotVec(t, rv); // 0.2 rad about y
    NEAR(rv[0], 0), NEAR(rv[1], 11.459156f), NEAR(rv[2], 0);
    mcQuatRotVec(neg, rv); // the same turn, the quaternion's other sign
    NEAR(rv[0], 0), NEAR(rv[1], 11.459156f), NEAR(rv[2], 0);
    mcQuatRotVec(none, rv);
    CHECK(rv[0] == 0 && rv[1] == 0 && rv[2] == 0);
    mcQuatRotVec(x3, rv); // half a turn about (0.6, 0, 0.8)
    NEAR(rv[0], 108.0f), NEAR(rv[1], 0), NEAR(rv[2], 144.0f);
    const float back[4] = {-0.09983342f, 0, 0, 0.99500417f};
    mcQuatRotVec(back, rv);
    NEAR(rv[0], -11.459156f), NEAR(rv[1], 0), NEAR(rv[2], 0);
    // the camera's way between two frames, in the newer frame's view axes (z back)
    float way[3];
    const float W0[12] = {1, 0, 0, 10, 0, 1, 0, 20, 0, 0, 1, 30}, W1[12] = {1, 0, 0, 11, 0, 1, 0, 22, 0, 0, 1, 33};
    mcCamWay(W1, W0, I, way); // 1 to the right, 2 up, 3 forward
    NEAR(way[0], 1), NEAR(way[1], 2), NEAR(way[2], -3);
    mcCamWay(W0, W1, I, way);
    NEAR(way[0], -1), NEAR(way[1], -2), NEAR(way[2], 3);
    mcCamWay(W1, W1, I, way);
    CHECK(way[0] == 0 && way[1] == 0 && way[2] == 0);
    // a camera turned a quarter about y (its x axis along the world's -z, its z along the world's x) that went 5
    // along the world's x: 5 forward
    const float T0[12] = {0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0}, T1[12] = {0, 0, 1, 5, 0, 1, 0, 0, -1, 0, 0, 0};
    mcCamWay(T1, T0, I, way);
    NEAR(way[0], 0), NEAR(way[1], 0), NEAR(way[2], -5);
    // the view's axes not the camera's (view x = camera z, view y = camera x, view z = camera y)
    mcCamWay(W1, W0, A, way);
    NEAR(way[0], 3), NEAR(way[1], 1), NEAR(way[2], -2);
    // Has an object moved? A camera at the origin looking along z in this frame, a step to the right of it in the
    // last one (it went to the left); the projection with the near plane 1 in the depth. An object that stands 10
    // ahead: 0. One that went half a unit to the right since: 0.05 (half a unit over its distance).
    {
        const float Wn[16] = {1, 0, 0, 0, 0, 1.2f, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0};
        const float Wp[16] = {1, 0, 0, -1, 0, 1.2f, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0};
        McM4 inv;
        CHECK(mcM4InvView(Wn, &inv));
        const McM4 one = mcM4Mul(mcM4OfFloats(Wn), inv);
        for (int i = 0; i < 16; ++i) NEAR((float)one.m[i], i % 5 == 0 ? 1.0f : 0.0f);
        const McM4 k = mcM4Mul(mcM4OfFloats(Wp), inv);
        const float obj[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 10, 0, 0, 0, 1};
        const float was[16] = {1, 0, 0, -0.5f, 0, 1, 0, 0, 0, 0, 1, 10, 0, 0, 0, 1};
        float to[16], prevStood[16], prevWent[16];
        mcM4MulF(Wn, obj, to);
        mcM4MulF(Wp, obj, prevStood);
        mcM4MulF(Wp, was, prevWent);
        NEAR((float)mcObjMoved(k, to, prevStood), 0);
        NEAR((float)mcObjMoved(k, to, prevWent), 0.05f);
        const float none[16] = {};
        CHECK(!mcM4InvView(none, &inv));
    }
    // how far on: the time ahead in parts of the frames' time
    NEAR(mcTurnFactor(25, 12.5), 0.5f), NEAR(mcTurnFactor(25, 25), 1), NEAR(mcTurnFactor(25, -5), -0.2f);
    CHECK(mcTurnFactor(25, 0) == 0);
    CHECK(mcTurnFactor(25, 80) == 2 && mcTurnFactor(25, 50) == 2 && mcTurnFactor(25, -50) == -0.5f);
    NEAR(mcTurnFactor(25, 49), 1.96f), NEAR(mcTurnFactor(25, -12), -0.48f);
    // no rate to go by: a pause, a hitch, no time
    CHECK(mcTurnFactor(0, 10) == 0 && mcTurnFactor(-5, 10) == 0 && mcTurnFactor(101, 10) == 0);
    CHECK(mcTurnFactor(1.9, 1) == 0 && mcTurnFactor(2, 1) == 0.5f && mcTurnFactor(100, 50) == 0.5f);
}

// ---------------------------------------------------------------- the bounds themselves
// What the tests above leave open: a value that lies on a bound, a part that only one case reads, an array's
// element past the last. (tests/mutate.py plants such errors one at a time; each of these cases stops one.)
static void testPaceEdges() {
    g_test = "paceEdges";
    CHECK(mcPaceStand(5, 1) == 5 && mcPaceStand(1, 1) == 1); // a period of 1, a time of 1: both count
    CHECK(mcPaceDue(1000, 100, 40) == 1160);                 // the mod's own work under half a period: all of it
    // half rate ends when the game was fast for two seconds - at 2000 ms, not after
    McPace p = {};
    p.half = true;
    for (int i = 0; i < 99; ++i) CHECK(mcPaceStep(p, 20, 9, 16));
    CHECK(p.fastMs == 1980);
    CHECK(!mcPaceStep(p, 20, 9, 16));
    // a frame without time since the one before counts as a frame: a slow one starts the two seconds again
    p = {};
    p.half = true, p.fastMs = 500;
    CHECK(mcPaceStep(p, 0, 15, 16) && p.fastMs == 0);
    // work of 0.8 of a period exactly is not fast
    CHECK(0.8 * 10 == 8.0);
    p = {};
    p.half = true, p.fastMs = 100;
    CHECK(mcPaceStep(p, 20, 8, 10) && p.fastMs == 0);
    CHECK(mcPaceStep(p, 20, 7.9, 10) && p.fastMs == 20);
    // a period of 1 ms and a gap of half a millisecond are a period and a gap
    p = {};
    mcPaceStep(p, 2, 1, 1);
    CHECK(p.winMs == 2 && p.late == 1);
    p = {};
    mcPaceStep(p, 0.5, 1, 10);
    CHECK(p.winMs == 0.5 && p.late == 0);
    // 1.25 periods exactly is not late; a little more is
    p = {};
    mcPaceStep(p, 10, 1, 8);
    CHECK(p.late == 0);
    mcPaceStep(p, 10.5, 1, 8);
    CHECK(p.late == 1);
    // the window ends at 1000 ms exactly, and begins anew at nothing
    p = {};
    for (int i = 0; i < 8; ++i) mcPaceStep(p, 100, 1, 100);
    mcPaceStep(p, 150, 1, 100); // one late frame
    CHECK(p.winMs == 950 && p.late == 1);
    CHECK(!mcPaceStep(p, 50, 1, 100) && p.winMs == 0 && p.late == 0);
    // ten late frames in a second: half rate, with nothing counted yet towards its end
    p = {};
    p.fastMs = 7;
    for (int i = 0; i < 9; ++i) CHECK(!mcPaceStep(p, 100, 1, 50));
    CHECK(mcPaceStep(p, 100, 1, 50) && p.fastMs == 0 && p.winMs == 0 && p.late == 0);
}

// a unit quaternion's rotation matrix (3x3, row-major, on column vectors)
static void quatM(const float *q, float *m) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    m[0] = 1 - 2 * (y * y + z * z), m[1] = 2 * (x * y - z * w), m[2] = 2 * (x * z + y * w);
    m[3] = 2 * (x * y + z * w), m[4] = 1 - 2 * (x * x + z * z), m[5] = 2 * (y * z - x * w);
    m[6] = 2 * (x * z - y * w), m[7] = 2 * (y * z + x * w), m[8] = 1 - 2 * (x * x + y * y);
}
static void testQuatFromMAll() {
    g_test = "quatFromM";
    // Any turn, about any axis: the matrix's quaternion is the one it was made of. Of the two that are the same
    // turn (q and -q) it is the one with w above 0 where the matrix's trace is above 0; else the one whose part
    // of the largest of the diagonal is above 0 (x before y before z only where it is the larger).
    unsigned seed = 12345;
    auto rnd = [&seed]() {
        seed = seed * 1664525u + 1013904223u;
        return (float)(seed >> 8) / 8388608.0f - 1.0f; // -1 .. 1
    };
    int done = 0, kinds[4] = {};
    for (int n = 0; n < 4000; ++n) {
        float q[4] = {rnd(), rnd(), rnd(), rnd()}, m[9], got[5] = {9, 9, 9, 9, -77};
        const float l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        if (l < 0.2f) continue;
        for (float &v : q) v /= l;
        quatM(q, m);
        const float tr = m[0] + m[4] + m[8], e = 0.01f;
        if (fabsf(tr) < e || fabsf(m[0] - m[4]) < e || fabsf(m[0] - m[8]) < e || fabsf(m[4] - m[8]) < e)
            continue; // (too near a bound for the matrix's rounding: the bounds have cases of their own below)
        const int lead = tr > 0 ? 3 : m[0] > m[4] && m[0] > m[8] ? 0 : m[4] > m[8] ? 1 : 2;
        const float sg = q[lead] < 0 ? -1.0f : 1.0f;
        mcQuatFromM(m, got);
        bool same = got[4] == -77;
        for (int i = 0; i < 4; ++i) same = same && nearly(got[i], sg * q[i], 2e-4f);
        CHECK(same);
        ++done, ++kinds[lead];
    }
    CHECK(done > 3000 && kinds[0] > 200 && kinds[1] > 200 && kinds[2] > 200 && kinds[3] > 200);
    float q[5] = {9, 9, 9, 9, -77};
    // on the bounds: two of the diagonal alike - the later one's part is the one above 0
    const float xy[9] = {0, -1, 0, -1, 0, 0, 0, 0, -1}; // half a turn about (1, -1, 0)
    mcQuatFromM(xy, q);
    NEAR(q[0], -0.70710678f), NEAR(q[1], 0.70710678f), NEAR(q[2], 0), NEAR(q[3], 0);
    const float xz[9] = {0, 0, -1, 0, -1, 0, -1, 0, 0}; // about (1, 0, -1)
    mcQuatFromM(xz, q);
    NEAR(q[0], -0.70710678f), NEAR(q[1], 0), NEAR(q[2], 0.70710678f), NEAR(q[3], 0);
    const float yz[9] = {-1, 0, 0, 0, 0, -1, 0, -1, 0}; // about (0, 1, -1)
    mcQuatFromM(yz, q);
    NEAR(q[0], 0), NEAR(q[1], -0.70710678f), NEAR(q[2], 0.70710678f), NEAR(q[3], 0);
    // a trace of 0 (a third of a turn about -(1, 1, 1)) is not above 0: z's part above 0, w below
    const float third[9] = {0, 1, 0, 0, 0, 1, 1, 0, 0};
    mcQuatFromM(third, q);
    NEAR(q[0], 0.5f), NEAR(q[1], 0.5f), NEAR(q[2], 0.5f), NEAR(q[3], -0.5f);
    // a matrix that turns and is twice as large: the same turn, of length 1
    const float t[4] = {0.1f, 0.2f, 0.3f, 0.92736185f};
    float m[9];
    quatM(t, m);
    for (float &v : m) v *= 2;
    mcQuatFromM(m, q);
    NEAR(q[0], 0.11409634f), NEAR(q[1], 0.22819269f), NEAR(q[2], 0.34228903f), NEAR(q[3], 0.90429439f);
    // no numbers: no turn, and nothing past the four
    const float nan = std::numeric_limits<float>::quiet_NaN();
    for (float &v : m) v = nan;
    mcQuatFromM(m, q);
    CHECK(q[0] == 0 && q[1] == 0 && q[2] == 0 && q[3] == 1 && q[4] == -77);
}

static void testTurnEdges() {
    g_test = "turnEdges";
    volatile float tiny = 1e-9f; // the bound under which a turn is none
    CHECK(sqrtf(tiny * tiny) == tiny);
    const float none[4] = {0, 0, 0, 1}, least[4] = {tiny, 0, 0, 1};
    float o[5] = {7, 7, 7, 7, -77};
    mcQuatPow(none, 3, o); // no turn: all four are set, nothing past them
    CHECK(o[0] == 0 && o[1] == 0 && o[2] == 0 && o[3] == 1 && o[4] == -77);
    mcQuatPow(least, 1, o); // the least turn that is one
    CHECK(o[0] > 0 && o[1] == 0 && o[2] == 0 && o[4] == -77);
    float rv[4] = {7, 7, 7, -77};
    mcQuatRotVec(none, rv);
    CHECK(rv[0] == 0 && rv[1] == 0 && rv[2] == 0 && rv[3] == -77);
    mcQuatRotVec(least, rv);
    CHECK(rv[0] > 0 && rv[1] == 0 && rv[2] == 0 && rv[3] == -77);
    // the camera's way: three numbers, nothing past them
    const float I[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    const float W0[12] = {1, 0, 0, 10, 0, 1, 0, 20, 0, 0, 1, 30}, W1[12] = {1, 0, 0, 11, 0, 1, 0, 22, 0, 0, 1, 33};
    float way[4] = {7, 7, 7, -77};
    mcCamWay(W1, W0, I, way);
    CHECK(way[0] == 1 && way[1] == 2 && way[2] == -3 && way[3] == -77);
    // a world -> clip matrix whose view has no depth across (its x and y rows the same): no inverse
    const float flat[16] = {1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0};
    McM4 inv;
    CHECK(mcProjFrom(flat).ok && !mcM4InvView(flat, &inv));
    // Has an object moved? k times this frame's place (the fourth column of its matrix) against the last
    // frame's: the largest of the differences in x, y and w, over the last w (1 at least). Every other
    // number of the two matrices is nothing to it.
    const McM4 k = {{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 0.5, 0.25, 0.125, 2}};
    float to[16], prev[16];
    for (int i = 0; i < 16; ++i) to[i] = 100.0f + i, prev[i] = 300.0f + i;
    to[3] = 3, to[7] = -2, to[11] = 5, to[15] = 4; // k times it: 30, 70, 110, 9.625
    prev[3] = 20, prev[7] = 70, prev[15] = 10;      // x differs by 10
    NEAR((float)mcObjMoved(k, to, prev), 1.0f);
    prev[3] = 30, prev[7] = 40; // y by 30
    NEAR((float)mcObjMoved(k, to, prev), 3.0f);
    prev[7] = 70, prev[15] = 0.5f; // w by 9.125, and under 1
    NEAR((float)mcObjMoved(k, to, prev), 9.125f);
    prev[15] = -4; // w behind the camera: its size counts
    NEAR((float)mcObjMoved(k, to, prev), 3.40625f);
}

static void testListEdges() {
    g_test = "listEdges";
    // a part is the given one when each of its four numbers is: the first too, below as well as above
    const float def[4] = {0.716f, 0, 1.0f, 0.124f}, first[4] = {0.816f, 0, 1.0f, 0.124f};
    const float below[4] = {0.716f, 0, 0.9f, 0.124f}, zero[4] = {}, edge[4] = {0.002f, 0, 0, 0};
    CHECK(!mcRectIs(first, def) && !mcRectIs(below, def));
    CHECK(mcRectIs(zero, zero) && !mcRectIs(edge, zero)); // 0.002 off exactly is off
    const float five[5] = {0.716f, 0, 1.0f, 0.124f, 5}, six[5] = {0.716f, 0, 1.0f, 0.124f, 6};
    CHECK(mcRectIs(five, six)); // four numbers: what lies after them is nothing to it
    // a span that goes before all the others: nothing before the list is read or written
    float spans[MC_SPANS + 1][2] = {{9, 9}, {0.5f, 0.6f}};
    int n = 1;
    const float part[4] = {0.2f, 0, 0.3f, 0.1f};
    mcTopSpan(spans + 1, n, part, 0.05f);
    CHECK(n == 2 && spans[0][0] == 9 && spans[0][1] == 9);
    CHECK(spans[1][0] == 0.2f && spans[1][1] == 0.3f && spans[2][0] == 0.5f && spans[2][1] == 0.6f);
    // the list's end as shown, on its bounds (0.004 is what counts as the same end)
    volatile float up = 0.5f + 0.004f, down = 0.5f - 0.004f;
    float cand = 0.25f;
    int count = 2;
    CHECK(mcListSettle(0.5f, 0, &cand, &count, 3) == 0.5f && cand == 0.25f && count == 2); // no list: all as it was
    cand = 0.9f, count = 2;
    CHECK(mcListSettle(0.5f, up, &cand, &count, 3) == 0.5f && count == 0); // 0.004 longer exactly: the same end
    count = 2;
    CHECK(mcListSettle(0, 0.002f, &cand, &count, 3) == 0.002f && count == 0); // nothing shown yet: the first, at once
    count = 2;
    CHECK(mcListSettle(0.2f, 0.3f, &cand, &count, 3) == 0.3f && count == 0); // longer: counted anew
    cand = down, count = 1;
    CHECK(mcListSettle(0.5f, down, &cand, &count, 3) == 0.5f && count == 0); // 0.004 shorter exactly: the same end
    cand = 0, count = 1;
    CHECK(mcListSettle(0.9f, 0.004f, &cand, &count, 3) == 0.9f && cand == 0.004f && count == 1); // 0.004 from the
    cand = 0.6f, count = 1;                                                                      // last: another end
    CHECK(mcListSettle(0.9f, 0.2f, &cand, &count, 3) == 0.9f && cand == 0.2f && count == 1); // far below the last
    // a part turned by a quarter hangs at the top; 0.0001 of a turn's other part is still a quarter turn
    const float a[4] = {0, 0, 1e-4f, 2}, b[4] = {0, 0, 2, 1e-4f}, both[4] = {0, 0, 1, -1}, neg[4] = {0, 0, 0, -2};
    NEAR(mcTurnTop(a), 0.50005f), NEAR(mcTurnTop(b), 0.50005f);
    CHECK(mcTurnTop(both) == 0); // both parts, whatever their signs: in the middle
    CHECK(mcTurnTop(neg) == 0.5f);
    // a table of ours whose place has no hook: what stands there - not another table's original for a hook that
    // happens to be the same method
    static int f[4];
    void *const dev0 = &f[0], *const ctx0 = &f[1], *const other = &f[2];
    void *devVt[1] = {dev0}, *ctxVt[1] = {ctx0};
    static McVt t[2];
    t[0] = {}, t[1] = {};
    t[0].vt = devVt;
    t[1].vt = ctxVt, t[1].o[0] = other, t[1].h[0] = dev0;
    CHECK(mcOrigOf(t, 2, devVt, 0) == dev0);
}

#ifdef __MSVC_RUNTIME_CHECKS
#include <cstdlib>
#include <rtcapi.h>
// (tests\core_test.bat builds with /RTCsu) a local array written past its end, a variable read before it was set
static int __cdecl rtcStop(int, const char *, int, const char *, const char *, ...) {
    printf("FAIL %s: a run-time check (an array written past its end, or a variable read unset)\n", g_test);
    fflush(stdout);
    _exit(3);
}
#endif

// a sound that plays on by the clock
static void testSoundAt() {
    bool e = true;
    CHECK(mcSoundAt(100, 0, 88200, 1000, 4, false, &e) == 100 && !e);
    CHECK(mcSoundAt(100, 1, 88000, 1000, 4, false, &e) == 188 && !e);
    CHECK(mcSoundAt(2, 0, 88000, 1000, 4, false, &e) == 0 && !e); // the sample's start
    CHECK(mcSoundAt(103, 0, 88000, 1000, 4, false, &e) == 100 && !e);
    CHECK(mcSoundAt(0, 1000, 1000, 1000, 4, false, &e) == 0 && e); // through: just at the end
    CHECK(mcSoundAt(0, 999, 1000, 1000, 1, false, &e) == 999 && !e);
    CHECK(mcSoundAt(0, 5000, 1000, 1000, 1, false, &e) == 0 && e);
    CHECK(mcSoundAt(0, 1000, 1000, 1000, 1, true, &e) == 0 && !e); // a loop begins anew
    CHECK(mcSoundAt(10, 100000, 1000, 1000000, 1, true, &e) == 100010 && !e);
    CHECK(mcSoundAt(600, 700, 1000, 1000, 1, true, &e) == 300 && !e);
    CHECK(mcSoundAt(5, 1, 1000, 0, 4, true, &e) == 0 && !e);
    CHECK(mcSoundAt(5, 1, 1000, 10, 0, true, &e) == 0 && !e);
    e = true;
    CHECK(mcSoundAt(5, 1, 1000, 0, 4, false, &e) == 0 && !e);
}

static void testIniSet() {
    g_test = "iniSet";
    size_t a = 99, b = 99;
    const std::string t = "; ssgi=9 is a note\r\n[d3d11]\r\nssgi_radius=12.0\r\n ssgi = 1 \r\nempty=\nlast=3";
    CHECK(mcIniFind(t, "ssgi", &a, &b) && t.substr(a, b - a) == "1");
    CHECK(mcIniFind(t, "ssgi_radius", &a, &b) && t.substr(a, b - a) == "12.0");
    CHECK(mcIniFind(t, "empty", &a, &b) && a == b);
    CHECK(mcIniFind(t, "last", &a, &b) && t.substr(a, b - a) == "3" && b == t.size());
    a = b = 99;
    CHECK(!mcIniFind(t, "las", &a, &b) && !mcIniFind(t, "radius", &a, &b) && !mcIniFind("", "x", &a, &b));
    CHECK(!mcIniFind("x", "x", &a, &b) && !mcIniFind("x \ny=1", "x", &a, &b) && a == 99 && b == 99);
    CHECK(mcIniFind("\tx\t=\t5\t", "x", &a, &b) && a == 5 && b == 6);
    CHECK(mcIniFind("a\n \n\nx=  \r\ny=1", "x", &a, &b) && a == 7 && b == 7);
    CHECK(mcIniFind("xx=2\nx x=3\nx=4 5", "x", &a, &b) && a == 13 && b == 16);
    std::string n = t;
    CHECK(mcIniApply(n, "ssgi=0 ssgi_radius=4"));
    CHECK(n == "; ssgi=9 is a note\r\n[d3d11]\r\nssgi_radius=4\r\n ssgi = 0 \r\nempty=\nlast=3");
    CHECK(mcIniApply(n, "ssgi=7 ssgi_radius=7", &t) && n == t);
    CHECK(mcIniApply(n, "empty=5 last=") && n.substr(n.size() - 13) == "empty=5\nlast=");
    n = t;
    CHECK(mcIniApply(n, "last=1 empty=2 ssgi=3") && n.substr(n.size() - 26) == " ssgi = 3 \r\nempty=2\nlast=1");
    n = t;
    CHECK(!mcIniApply(n, "last=4 none=1") && n == t);
    CHECK(!mcIniApply(n, "last=4 none") && n == t);
    CHECK(!mcIniApply(n, "last last=4") && n == t);
    const std::string other = "last=8";
    CHECK(!mcIniApply(n, "last=4 ssgi=0", &other) && n == t);
    CHECK(mcIniApply(n, "") && n == t);
}

static void testQuality() {
    g_test = "quality";
    const std::string t = "ssgi=1\r\nssao = 1.0\r\nx=0.50\r\n";
    CHECK(mcIniValues(t, "ssao=9 x=9") == "ssao=1.0 x=0.50" && mcIniValues(t, "x=") == "x=0.50");
    CHECK(mcIniValues(t, "ssao=9 y=9 x=1").empty() && mcIniValues(t, "").empty());
    CHECK(mcIniValues(t, "ssgi=1 ssao=1 x=1") == "ssgi=1 ssao=1.0 x=0.50");
    CHECK(mcIniSame(t, "ssgi=1 ssao=1 x=0.5") && mcIniSame(t, "x=.5"));
    CHECK(!mcIniSame(t, "ssgi=0 ssao=1 x=0.5") && !mcIniSame(t, "ssgi=1 ssao=1 x=0.6") && !mcIniSame(t, "y=0"));
    std::string ini = "clutter=1\nclutter_density=1.0\nssao=1\nssgi=0\nwater_reflection=1.0\nwater_reflection_scale=1.0\n";
    CHECK(mcQualityOf(ini) == MC_QUALITIES && mcQualityOf("") == MC_QUALITIES); // (the player's own)
    // (the table of docs/PERFORMANCE.md: SSGI, the water's mirror image, SSAO, the ground clutter)
    static const char *const want[MC_QUALITIES][6] = {{"1", "1.0", "1.0", "1", "1", "1.0"},
                                                      {"0", "1.0", "0.5", "1", "1", "1.0"},
                                                      {"0", "1.0", "0.5", "0", "1", "0.5"},
                                                      {"0", "0", "0.5", "0", "0", "0.5"}};
    static const char *const keys[6] = {"ssgi", "water_reflection", "water_reflection_scale",
                                        "ssao", "clutter",          "clutter_density"};
    for (int q = 0; q < MC_QUALITIES; ++q) {
        std::string l;
        for (int k = 0; k < 6; ++k) l += std::string(k ? " " : "") + keys[k] + "=" + want[q][k];
        CHECK(l == MC_QUALITY[q].set);
    }
    for (int q = 0; q < MC_QUALITIES; ++q) {
        CHECK(mcIniApply(ini, MC_QUALITY[q].set) && mcQualityOf(ini) == q);
        CHECK(mcQualityNext(q, true) == q + 1 && mcQualityNext(q, false) == (q == 3 ? 0 : q + 1));
    }
    CHECK(mcQualityNext(MC_QUALITIES, true) == 0);
    // the steps for a headset of its own: sizes of the eyes' pictures, settings of mw4vr.ini
    static const char *const quest[MC_QUALITIES] = {
        "inset_wide=650 inset_height=1120 inset_auto=0", "inset_wide=500 inset_height=960 inset_auto=30",
        "inset_wide=500 inset_height=800 inset_auto=36", "inset_wide=400 inset_height=640 inset_auto=36"};
    std::string own = "[vr]\ninset_wide=500\ninset_height=700\ninset_auto=36\n[quality]\nown=inset_wide=1 inset_auto=2\n";
    CHECK(mcQualityOf(own, MC_QUALITY_QUEST) == MC_QUALITIES);
    for (int q = 0; q < MC_QUALITIES; ++q) {
        CHECK(std::string(MC_QUALITY_QUEST[q].set) == quest[q] && !strcmp(MC_QUALITY_QUEST[q].name, MC_QUALITY[q].name));
        CHECK(mcIniApply(own, MC_QUALITY_QUEST[q].set) && mcQualityOf(own, MC_QUALITY_QUEST) == q);
    }
    CHECK(own.find("\nown=inset_wide=1 inset_auto=2\n") != std::string::npos); // (the kept values are no settings)
}

static void testBench() {
    g_test = "bench";
    // every step twice, the second time in the opposite order
    static const int want[] = {0, 1, 2, 3, 3, 2, 1, 0};
    CHECK(MC_BENCHES == 8);
    for (int i = 0; i < 8; ++i) CHECK(MC_BENCH[i] == want[i]);
    NEAR(mcBenchTarget(90), 51.75f);
    NEAR(mcBenchTarget(120), 69);
    NEAR(mcBenchTarget(1), 0.575f);
    CHECK(mcBenchTarget(0) == 60);
    CHECK(mcBenchTarget(72, 36) == 36 && mcBenchTarget(0, 1) == 1 && mcBenchTarget(0, -5) == 60);
    const float fps[] = {39.7f, 59.3f, 65.3f, 71.3f}; // (a laptop's)
    CHECK(mcBenchPick(fps, 30) == 0 && mcBenchPick(fps, 39.7f) == 0 && mcBenchPick(fps, 51.75f) == 1);
    CHECK(mcBenchPick(fps, 60) == 2 && mcBenchPick(fps, 69) == 3 && mcBenchPick(fps, 80) == 3);
    // the target out of reach: what is as good as the fastest
    const float same[] = {41.2f, 41.2f, 41.3f, 41.6f}, near5[] = {93, 95, 100, 98}, none[] = {0, 0, 0, 0};
    CHECK(mcBenchPick(same, 52) == 0 && mcBenchPick(near5, 200) == 1 && mcBenchPick(none, 52) == 0);
}

static void testMiddleMean() {
    g_test = "middleMean";
    CHECK(mcMiddleMean({}) == 0);
    NEAR(mcMiddleMean({5}), 5);
    NEAR(mcMiddleMean({9, 1, 2}), 4);
    NEAR(mcMiddleMean({200, 10, 11, 12, 13, 14, 15, 16, 17, 1}), 13.5f);                // one off each end
    NEAR(mcMiddleMean({200, 10, 11, 12, 13, 14, 15, 16, 1}), 292.0f / 9);              // nine: none
}

int main() {
#ifdef __MSVC_RUNTIME_CHECKS
    _RTC_SetErrorFunc(rtcStop);
#endif
    testRec();
    testM4(), testM4Inv(), testProj(), testEyeStep(), testStereo(), testAuto(), testAutoLimits(), testAutoChange(),
        testAutoMission(), testShape(), testHold(), testBand(), testHangs(), testListBottom(), testListBox(), testRadarAlone(), testGlanceOnly(), testBoxShare(), testAltBottom(), testFogCut();
    testHolds(), testTurnNorm(), testTurnFit(), testEyeInMesh(), testHudCross(), testHudGlass(), testGlassPose(),
        testGlassScale(), testGlassAim();
    testGridMark(), testGridPlace(), testGridTri(), testGridCells(), testGridFree(), testGridRim(), testGridFit();
    testMul34(), testViewAxis();
    testFrustum(), testFrustumSameView(), testFrustumTangent(), testFrustumNear(), testFrustumLayout();
    testWide();
    testAdd(), testMeet(), testAddCut(), testMoveOut(), testMark(), testSpans(), testLeftAlt(), testRightAlt();
    testHudPlain(), testHudTurned(), testHudZoom(), testHudZoomEdges(), testHudScreens(), testHudScreensZoom();
    testSeat();
    testSheet();
    testCockpitFile();
    testPace();
    testTurn();
    testOrigOf();
    testPaceEdges(), testQuatFromMAll(), testTurnEdges(), testListEdges();
    testSoundAt();
    testIniSet(), testQuality(), testBench(), testMiddleMean();
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
