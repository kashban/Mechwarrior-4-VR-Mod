// ---------------------------------------------------------------------------------------------
// Ctrl+F1 in a battle: the mod's keys as a page in the headset, the game waiting behind it.
// The page is drawn with GDI into a bitmap and put into the far middle of the HUD layer's picture
// (as note.cpp does with its line). While it shows, Present does not return: the same frame is
// handed to the headset again and again, so the game does nothing - and so that it does not see
// one very long frame afterwards, the clock functions the game and mw4hook call are wrapped and
// the time the page was up is taken off what they return ([vr] help_pause=0: the game goes on
// behind the page; help_clock=0: the clocks are left alone).
// helpPause() is called from onPresent.
// Opened with the headset's controllers (pad.cpp) the page tells what their buttons do instead (padHelp).

#include "mod.h"

volatile bool g_helpOn;
bool g_helpPause = true, g_helpClock = true;
static int g_helpSize = 60; // [vr] help_size: the page's size, per cent of the far middle of the HUD's picture
static std::vector<uint32_t> g_helpBits; // BGRA, top row first
static UINT g_helpW, g_helpH;
static UINT g_helpBox[4]; // where the page was last drawn in the HUD layer's picture (nothing: right = 0)

struct HelpLine {
    const wchar_t *key; // nullptr: a heading
    const wchar_t *what;
};
static const HelpLine g_helpText[] = {
    {nullptr, L"MW4VR keys   -   Ctrl+F1 or Esc closes this page, the game waits"},
    {nullptr, L"View and seat"},
    {L"Ctrl+Home", L"recentre the view"},
    {L"Ctrl+Up / Down", L"seat forward / back"},
    {L"Ctrl+Right / Left", L"seat higher / lower"},
    {L"Ctrl+Ins / Del", L"the cockpit's size (with Shift: the world's)"},
    {L"Ctrl+F10", L"this cockpit fits: remember it for this mech"},
    {L"Ctrl+PgUp / PgDn / End", L"cross-hair and target marks farther / nearer / far"},
    {nullptr, L"The HUD's parts:  1 radar  2 target  3 damage  4 lance list  5 weapons  6 top strip"},
    {L"Ctrl+Alt+1..6", L"put that part where you look"},
    {L"Ctrl+Alt+Shift+1..6", L"choose a part, then with Ctrl+Alt+Shift held:"},
    {L"      arrows", L"move it"},
    {L"      PgUp / PgDn", L"larger / smaller"},
    {L"      Ins / Del", L"farther / nearer"},
    {L"      0", L"hide it"},
    {L"      1 again", L"the radar on a monitor: its heat and coolant, again its speed - parts of their own"},
    {L"Ctrl+Alt+Shift+8", L"all parts together (no cockpit of ours): then the same keys"},
    {L"Ctrl+Alt+7", L"all parts back to their automatic places"},
    {nullptr, L"MechWarrior 5 cockpits"},
    {L"Ctrl+F11", L"the cockpits on / off"},
    {L"Ctrl+Alt+F11", L"the next cockpit for this mech (with Shift: the one before)"},
    {L"Ctrl+Alt+arrows", L"your eye's place in the cockpit"},
    {L"Ctrl+Alt+PgUp / PgDn", L"the cockpit mesh's size"},
    {L"Ctrl+Alt+1..5", L"looking at a monitor: it shows that part"},
    {L"Ctrl+Alt+0", L"the monitor you look at goes dark"},
    {L"Ctrl+Alt+9", L"this cockpit's monitors off / on"},
    {L"Ctrl+Alt+Shift+9", L"the chosen part leaves its monitor and floats"},
    {L"      on a monitor", L"arrows move what it shows, PgUp / PgDn nearer / more, Ins / Del longer / shorter"},
    {L"      on a monitor", L"Home / End turn the picture left / right (a monitor that hangs askew)"},
    {nullptr, L"Other"},
    {L"the game's glance keys", L"the arm of that side turns out and aims there - in the headset look there yourself"},
    {L"Ctrl+F2", L"calm leaves and grass on / off (with Shift: smooth edges)"},
    {L"Ctrl+F3 / F4", L"the calmed picture less / more sharpened (with Shift: softer / crisper)"},
    {L"Ctrl+F6", L"the game's own frames a second on / off"},
    {L"Ctrl+F7", L"benchmark: finds and sets the best quality for this computer (stand still for 50 s)"},
    {L"Ctrl+F8", L"the renderer's quality: Max, High, Medium, Low, your own (with Shift: measure what it costs)"},
    {L"Ctrl+F12", L"a picture of both eyes into mw4vr_shots"},
    {L"Ctrl+F5", L"a video of both eyes with sound into mw4vr_videos: begin / end"},
    {L"Ctrl+F1", L"this page"},
};

static bool g_helpPads; // the page is the controllers'
static int g_helpPage;  // ... which of its two

static std::vector<HelpText> helpLines() {
    if (g_helpPads) return padHelp(g_helpPage);
    std::vector<HelpText> v;
    for (const HelpLine &t : g_helpText) v.push_back({t.key ? t.key : L"", t.what});
    return v;
}

void helpShow(bool on, bool pads) {
    if (on) g_helpPads = pads, g_helpPage = 0, g_helpW = g_helpH = 0; // (written anew)
    g_helpOn = on;
}

void helpNext() {
    if (g_helpPads && g_helpPage == 0)
        g_helpPage = 1, g_helpW = g_helpH = 0;
    else
        g_helpOn = false;
}

// A headset of its own has a HUD picture of 800 lines, and the keys' page takes a third of it: too few for letters.
// The controllers' page has the whole picture and is shown as a board (through the renderer's interface alone: the
// mod's own way knows no such place).
float helpWide() { return g_helpOn && g_helpPads && g_apiMode ? 3.0f : 0; }
static const float HELP_WIDE = 0.96f;

static void helpBuild(UINT w, UINT h) {
    g_helpW = g_helpH = 0;
    const std::vector<HelpText> text = helpLines();
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = (LONG)w, bi.bmiHeader.biHeight = -(LONG)h; // top-down
    bi.bmiHeader.biPlanes = 1, bi.bmiHeader.biBitCount = 32, bi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bm = dc ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (!bm || !bits) {
        if (dc) DeleteDC(dc);
        return;
    }
    int line = (int)h / ((int)text.size() + 2), size = line * 3 / 4;
    int left = (int)w / 28, mid = (int)w * 34 / 100, y = line;
    HGDIOBJ oldBm = SelectObject(dc, bm), oldFont = GetCurrentObject(dc, OBJ_FONT);
    HFONT font = nullptr, bold = nullptr;
    for (int tries = 0; tries < 6; ++tries) { // the font so small that no line is cut off
        font =
            CreateFontW(-size, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
        bold =
            CreateFontW(-size, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
        if (!font || !bold) break;
        float over = 1;
        for (const HelpText &t : text) {
            const bool head = t.key.empty();
            SIZE s;
            SelectObject(dc, head ? bold : font);
            if (GetTextExtentPoint32W(dc, t.what.c_str(), (int)t.what.size(), &s))
                over = max(over, (float)s.cx / (float)((int)w - left - (head ? left : mid)));
            if (!head && GetTextExtentPoint32W(dc, t.key.c_str(), (int)t.key.size(), &s))
                // NOLINTNEXTLINE(bugprone-integer-division): whole pixels
                over = max(over, (float)s.cx / (float)(mid - left - left / 2 - 6));
        }
        if (over <= 1 || size < 9) break;
        SelectObject(dc, oldFont);
        DeleteObject(font), DeleteObject(bold);
        font = bold = nullptr;
        size = max(8, (int)(size / over) - 1);
    }
    SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    RECT all = {0, 0, (LONG)w, (LONG)h};
    HBRUSH back = CreateSolidBrush(RGB(10, 18, 10));
    FillRect(dc, &all, back);
    DeleteObject(back);
    SetBkMode(dc, TRANSPARENT);
    for (size_t i = 0; i < text.size(); ++i, y += line) {
        const HelpText &t = text[i];
        if (t.key.empty()) {
            if (bold) SelectObject(dc, bold);
            SetTextColor(dc, i ? RGB(255, 220, 110) : RGB(255, 255, 255));
            RECT r = {left, y, (LONG)w - left, y + line};
            DrawTextW(dc, t.what.c_str(), -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            if (font) SelectObject(dc, font);
            continue;
        }
        SetTextColor(dc, RGB(150, 255, 150));
        RECT k = {left + left / 2, y, mid, y + line};
        DrawTextW(dc, t.key.c_str(), -1, &k, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SetTextColor(dc, RGB(215, 235, 215));
        RECT d = {mid, y, (LONG)w - left, y + line};
        DrawTextW(dc, t.what.c_str(), -1, &d, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    GdiFlush();
    g_helpBits.resize((size_t)w * h);
    const uint32_t *src = (const uint32_t *)bits;
    for (size_t i = 0; i < (size_t)w * h; ++i) g_helpBits[i] = src[i] | 0xff000000u; // GDI leaves the alpha at 0
    SelectObject(dc, oldFont);
    SelectObject(dc, oldBm);
    if (font) DeleteObject(font);
    if (bold) DeleteObject(bold);
    DeleteObject(bm);
    DeleteDC(dc);
    g_helpW = w, g_helpH = h;
}

// the page's place in the HUD's picture (u0 v0 u1 v1, parts of it): about the middle of the far middle
void helpRect(float L, float R, float T, float B, float *rc) {
    if (helpWide() > 0) {
        rc[0] = rc[1] = 0.5f - 0.5f * HELP_WIDE, rc[2] = rc[3] = 0.5f + 0.5f * HELP_WIDE;
        return;
    }
    const float part = g_helpSize / 100.0f, cu = 0.5f * (L + R), cv = 0.5f * (T + B);
    rc[0] = cu - 0.5f * (R - L) * part, rc[2] = cu + 0.5f * (R - L) * part;
    rc[1] = cv - 0.5f * (B - T) * part, rc[3] = cv + 0.5f * (B - T) * part;
}

// into the HUD layer's picture tex (w x h used of it), while the page is up: its far middle
void helpDraw(ID3D11DeviceContext *ctx, ID3D11Texture2D *tex, UINT w, UINT h, float L, float R, float T, float B) {
    if (!g_helpOn || !ctx || !tex || w < 400 || h < 400) return;
    if (helpWide() > 0) L = T = 0, R = B = 1;
    float part = helpWide() > 0 ? HELP_WIDE : g_helpSize / 100.0f; // of the far middle's width and height
    UINT bw = (UINT)((R - L) * w * part) & ~1u, bh = (UINT)((B - T) * h * part) & ~1u;
    if (bw < 300 || bh < 300) return;
    if (bw != g_helpW || bh != g_helpH) helpBuild(bw, bh);
    if (!g_helpW) return;
    UINT x = (UINT)((L + R) * 0.5f * w) - bw / 2, y = (UINT)((T + B) * 0.5f * h) - bh / 2;
    if (x + bw > w || y + bh > h) return;
    D3D11_BOX box = {x, y, 0, x + bw, y + bh, 1};
    ctx->UpdateSubresource(tex, 0, &box, g_helpBits.data(), bw * 4, 0);
    g_helpBox[0] = x, g_helpBox[1] = y, g_helpBox[2] = x + bw, g_helpBox[3] = y + bh;
}

bool helpBox(UINT *box) {
    if (!g_helpOn) g_helpBox[2] = 0; // (the next time it is up it has to be drawn first)
    if (!g_helpBox[2]) return false;
    memcpy(box, g_helpBox, sizeof g_helpBox);
    return true;
}

// ---- the game's clocks -----------------------------------------------------------------------

typedef BOOL(WINAPI *HelpPFN_Qpc)(LARGE_INTEGER *);
typedef DWORD(WINAPI *HelpPFN_Ms)(void);
static HelpPFN_Qpc g_helpQpc;
static HelpPFN_Ms g_helpTgt, g_helpGtc;
static bool g_helpHost;         // the renderer's interface slows the game's time: no clock of ours is in between
volatile LONGLONG g_helpOffQpc; // what the page's time adds up to, in the counter's units
volatile DWORD g_helpOffMs;     // and in milliseconds
// The game's clocks alone are behind by this as well (helpSlow: its time nearly stands still while the page is up
// on mw4hook's own interface). Not mw4hook's: its frame limiter reads them - slowed with the game's, it let 20
// pictures a second through.
static volatile LONGLONG g_helpSlowQpc;
static volatile DWORD g_helpSlowGtc, g_helpSlowTgt;
static BOOL WINAPI helpW_Qpc(LARGE_INTEGER *p) {
    BOOL r = g_helpQpc(p);
    if (r && p) p->QuadPart -= g_helpOffQpc + g_helpSlowQpc;
    return r;
}
static DWORD WINAPI helpW_Tgt() { return g_helpTgt() - g_helpOffMs - g_helpSlowTgt; }
static DWORD WINAPI helpW_Gtc() { return g_helpGtc() - g_helpOffMs - g_helpSlowGtc; }
// mw4hook's: without the game's own lag
static BOOL WINAPI helpH_Qpc(LARGE_INTEGER *p) {
    BOOL r = g_helpQpc(p);
    if (r && p) p->QuadPart -= g_helpOffQpc;
    return r;
}
static DWORD WINAPI helpH_Tgt() { return g_helpTgt() - g_helpOffMs; }
static DWORD WINAPI helpH_Gtc() { return g_helpGtc() - g_helpOffMs; }

// every place in the module's image that holds one of the three clock functions' addresses (its import slots,
// pointers it keeps) gets our wrapper instead; -> how many
static int helpClockModule(HMODULE m, bool game) {
    if (!m) return 0;
    int n = 0;
    __try {
        const uint8_t *base = (const uint8_t *)m;
        const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(base + ((const IMAGE_DOS_HEADER *)base)->e_lfanew);
        const uint8_t *end = base + nt->OptionalHeader.SizeOfImage;
        const uintptr_t from[3] = {(uintptr_t)g_helpQpc, (uintptr_t)g_helpTgt, (uintptr_t)g_helpGtc};
        const uintptr_t to[3] = {(uintptr_t)(game ? helpW_Qpc : helpH_Qpc), (uintptr_t)(game ? helpW_Tgt : helpH_Tgt),
                                 (uintptr_t)(game ? helpW_Gtc : helpH_Gtc)};
        for (const uint8_t *p = base; p < end;) {
            MEMORY_BASIC_INFORMATION mi;
            if (!VirtualQuery(p, &mi, sizeof mi)) break;
            const uint8_t *re = (const uint8_t *)mi.BaseAddress + mi.RegionSize;
            if (re > end) re = end;
            bool readable = mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
                            (mi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                                           PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
            // (not the code itself: an address in an instruction is not a slot)
            bool data =
                readable && !(mi.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
            if (data)
                for (uintptr_t *q = (uintptr_t *)(((uintptr_t)p + 3) & ~(uintptr_t)3); (const uint8_t *)(q + 1) <= re;
                     ++q)
                    for (int k = 0; k < 3; ++k)
                        if (from[k] && *q == from[k]) {
                            DWORD old;
                            if (VirtualProtect(q, sizeof *q, PAGE_READWRITE, &old)) {
                                *q = to[k];
                                VirtualProtect(q, sizeof *q, old, &old);
                                ++n;
                            }
                        }
            p = re;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return n;
}

// once, in the first battle frame (the game is unpacked and mw4hook loaded by then)
void helpClocks() {
    static bool done;
    if (done) return;
    done = true;
    std::wstring ini = g_dir + L"mw4vr.ini";
    g_helpPause = GetPrivateProfileIntW(L"vr", L"help_pause", 1, ini.c_str()) != 0;
    g_helpClock = g_helpPause && GetPrivateProfileIntW(L"vr", L"help_clock", 1, ini.c_str()) != 0;
    g_helpSize = min(96, max(30, (int)GetPrivateProfileIntW(L"vr", L"help_size", 60, ini.c_str())));
    if (!g_helpClock) return;
    if (apiGameTimeKnown()) {
        g_helpHost = true;
        logf("help: the renderer slows the game's own time while the keys' page is up - no clock is wrapped");
        return;
    }
    HMODULE k32 = GetModuleHandleW(L"kernel32.dll"), mm = GetModuleHandleW(L"winmm.dll");
    g_helpQpc = k32 ? (HelpPFN_Qpc)GetProcAddress(k32, "QueryPerformanceCounter") : nullptr;
    g_helpGtc = k32 ? (HelpPFN_Ms)GetProcAddress(k32, "GetTickCount") : nullptr;
    g_helpTgt = mm ? (HelpPFN_Ms)GetProcAddress(mm, "timeGetTime") : nullptr;
    int game = helpClockModule(GetModuleHandleW(nullptr), true),
        hook = helpClockModule(GetModuleHandleW(L"mw4hook.dll"), false);
    logf("help: the clocks of the game (%d places) and of mw4hook (%d places) are wrapped - time stands still for them "
         "while the keys' page is up%s",
         game, hook, game ? "" : " (none found in the game: it will see the page's time as one long frame)");
}

// What was typed while the game waited is thrown away, so the game does not act on it afterwards (Esc: its own
// pause menu): the key-down messages in the window's queue, and the keyboard's buffer in DirectInput (through
// our dinput.dll, if it is the one loaded). The releases stay, so no key the game knew as held stays held -
// only in DirectInput's buffer they go too: a key held before the page and let go while it was up counts as
// held until it is pressed again.
void helpForgetKeys(bool tell) {
    MSG m, ups[64];
    int n = 0, dropped = 0;
    for (int i = 0; i < 4096 && PeekMessageW(&m, nullptr, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE); ++i) {
        if ((m.message == WM_KEYUP || m.message == WM_SYSKEYUP) && n < 64)
            ups[n++] = m;
        else
            ++dropped;
    }
    for (int i = 0; i < n; ++i) PostMessageW(ups[i].hwnd, ups[i].message, ups[i].wParam, ups[i].lParam);
    int di = -2;
    HMODULE d = GetModuleHandleW(L"dinput.dll");
    typedef int(WINAPI * Fn)(void);
    Fn fn = d ? (Fn)GetProcAddress(d, "MW4VR_FlushKeys") : nullptr;
    if (fn) di = fn();
    if (!tell) return;
    logf("help: keys typed meanwhile forgotten: %d window messages, DirectInput %s (%d)", dropped,
         di == -2 ? "not ours - nothing done"
         : di < 0 ? "has no buffer to empty"
                  : "events",
         di);
}

// mw4hook's own interface (api.cpp), at every frame's end: while the page is up the game goes on drawing - the
// picture follows the head, nothing stands still before the eyes - but its clocks hardly move: each is set back to
// where it stood when the page came up, plus a twentieth of the time since. So the battle runs at a twentieth of
// its speed behind the page. (Held outright, as on the mod's own way, the whole picture froze: turning the head
// in a frozen world is hard to bear. The clocks not moving at all could show the game a frame of no length, or
// one that ran backwards.)
void helpSlow(bool on) {
    static bool was;
    static LONGLONG q0, w0; // the real counter and the wrapped one when the page came up
    static DWORD g0, gw0, t0, tw0;
    if (g_helpHost) { // (the renderer's interface has the game's time itself: the same twentieth, asked of it)
        if (on != was) {
            const bool ok = apiGameTime(on ? 0.05f : 1.0f);
            logf("help: the keys' page is %s - the game's time %s%s", on ? "up" : "closed",
                 on ? "runs at a twentieth of its speed" : "runs on", ok ? "" : " (THE RENDERER DID NOT TAKE THAT)");
        }
        was = on;
        return;
    }
    if (!g_helpClock || !g_helpQpc || !g_helpGtc) return;
    LARGE_INTEGER q;
    g_helpQpc(&q);
    const DWORD g = g_helpGtc(), t = g_helpTgt ? g_helpTgt() : g;
    if (on && !was) {
        q0 = q.QuadPart, w0 = q.QuadPart - g_helpSlowQpc;
        g0 = g, gw0 = g - g_helpSlowGtc;
        t0 = t, tw0 = t - g_helpSlowTgt;
        logf("help: the keys' page is up - the game's clocks run at a twentieth of their speed");
    }
    if (on) {
        g_helpSlowQpc = q.QuadPart - (w0 + (q.QuadPart - q0) / 20);
        g_helpSlowGtc = g - (gw0 + (g - g0) / 20);
        g_helpSlowTgt = t - (tw0 + (t - t0) / 20);
    }
    if (!on && was) logf("help: the page is closed - the clocks run on");
    was = on;
}

// Ctrl+F1, once a frame: the page on / off (on only in a battle, where it can be seen); Esc closes it too
void helpKey(bool battle) {
    static bool was, wasEsc;
    bool down = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000) &&
                (GetAsyncKeyState(VK_F1) & 0x8000);
    bool esc = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
    if (esc && !wasEsc && g_helpOn) g_helpOn = false, Beep(400, 40);
    wasEsc = esc;
    if (down && !was) {
        if (g_helpOn)
            g_helpOn = false;
        else if (battle)
            helpShow(true, false);
        if (g_helpOn || !battle) Beep(g_helpOn ? 1000 : 400, 40);
    }
    was = down;
}
