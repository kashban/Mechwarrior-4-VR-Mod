// ---------------------------------------------------------------------------------------------
// A line of text in the headset for a few seconds (which cockpit was just chosen): drawn with GDI
// into a small bitmap and put into the HUD layer's picture above the cross-hair, over what the game
// drew there.

#include "mod.h"

#define NOTE_W 960
#define NOTE_H 64
static uint32_t g_noteBits[NOTE_W * NOTE_H]; // BGRA, top row first
static ULONGLONG g_noteUntil;

// the text in the middle of w x h pixels (BGRA, top row first), on a dark ground of the alpha `ground`. false: no GDI
static bool noteText(const wchar_t *text, int w, int h, int size, uint32_t ground, uint32_t *out) {
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w, bi.bmiHeader.biHeight = -h; // top-down
    bi.bmiHeader.biPlanes = 1, bi.bmiHeader.biBitCount = 32, bi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bm = dc ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (!bm || !bits) {
        if (dc) DeleteDC(dc);
        return false;
    }
    HFONT font =
        CreateFontW(-size, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
    HGDIOBJ oldBm = SelectObject(dc, bm), oldFont = font ? SelectObject(dc, font) : nullptr;
    RECT r = {0, 0, w, h};
    HBRUSH back = CreateSolidBrush(RGB(16, 24, 16));
    FillRect(dc, &r, back);
    DeleteObject(back);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(120, 255, 120));
    DrawTextW(dc, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    GdiFlush();
    const uint32_t *src = (const uint32_t *)bits;
    for (int i = 0; i < w * h; ++i) { // GDI leaves the alpha at 0; a pixel's alpha is at least its green
        const uint32_t green = src[i] >> 8 & 0xff;
        out[i] = (src[i] & 0xffffffu) | (green > ground ? green : ground) << 24;
    }
    if (oldFont) SelectObject(dc, oldFont);
    SelectObject(dc, oldBm);
    if (font) DeleteObject(font);
    DeleteObject(bm);
    DeleteDC(dc);
    return true;
}

void noteShow(const wchar_t *text, int seconds) {
    if (noteText(text, NOTE_W, NOTE_H, 44, 255, g_noteBits)) g_noteUntil = GetTickCount64() + (ULONGLONG)seconds * 1000;
}

// into the picture tex (w x h used of it, 8-bit BGRA), while a note is due
void noteDraw(ID3D11DeviceContext *ctx, ID3D11Texture2D *tex, UINT w, UINT h) {
    if (!g_noteUntil || !ctx || !tex) return;
    if (GetTickCount64() > g_noteUntil) {
        g_noteUntil = 0;
        return;
    }
    if (w < NOTE_W || h < NOTE_H * 8) return;
    UINT x = (w - NOTE_W) / 2, y = h / 5; // above the cross-hair, in the far middle of the HUD
    D3D11_BOX box = {x, y, 0, x + NOTE_W, y + NOTE_H, 1};
    ctx->UpdateSubresource(tex, 0, &box, g_noteBits, NOTE_W * 4, 0);
}

// ---- the game's own frames a second, in the headset (Ctrl+F6, [vr] show_fps) ----
// What a headset's app shows is the rate the pictures reach it at: with world_turn always the headset's own, for the
// pictures between the game's are the mod's. This is the rate the game draws at.
enum { FPS_W = 176, FPS_H = 52 };
static int g_fpsOn = -1; // -1: not read yet

void fpsKey() {
    static bool was;
    const std::wstring ini = g_dir + L"mw4vr.ini";
    if (g_fpsOn < 0) g_fpsOn = GetPrivateProfileIntW(L"vr", L"show_fps", 0, ini.c_str()) != 0;
    const bool down = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000) &&
                      (GetAsyncKeyState(VK_F6) & 0x8000);
    if (down && !was) {
        g_fpsOn = !g_fpsOn;
        WritePrivateProfileStringW(L"vr", L"show_fps", g_fpsOn ? L"1" : L"0", ini.c_str());
        logf("fps: the game's frames a second are %s", g_fpsOn ? "shown" : "not shown");
        Beep(g_fpsOn ? 1000 : 600, 40);
    }
    was = down;
}

// as noteDraw, over the place of a note; the number is the mean of half a second
void fpsDraw(ID3D11DeviceContext *ctx, ID3D11Texture2D *tex, UINT w, UINT h) {
    static uint32_t bits[FPS_W * FPS_H];
    static LONGLONG t0;
    static unsigned f0;
    static bool have;
    if (g_fpsOn <= 0 || !ctx || !tex || w < FPS_W || h < FPS_H * 8) return;
    const LONGLONG now = perfNow();
    const double s = (double)(now - t0) / (double)perfFreq();
    if (s >= 0.5) {
        if (s < 2) { // (longer: it was not drawn for a while - a menu, another view)
            wchar_t b[16];
            swprintf(b, 16, L"%.0f fps", (double)(g_frame - f0) / s);
            have = noteText(b, FPS_W, FPS_H, 40, 150, bits);
        } else
            have = false;
        t0 = now, f0 = g_frame;
    }
    if (!have) return;
    const UINT x = (w - FPS_W) / 2, y = h / 5 - FPS_H - 4;
    const D3D11_BOX box = {x, y, 0, x + FPS_W, y + FPS_H, 1};
    ctx->UpdateSubresource(tex, 0, &box, bits, FPS_W * 4, 0);
}
