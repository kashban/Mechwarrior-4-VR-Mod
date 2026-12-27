// The headset's hand controllers as the game's keys and mouse.
//
// On a PC the pilot has keyboard, mouse and joystick beside the headset. A headset on its own (the game in Wine on
// the headset itself) has its two controllers and nothing else, and in VR mode they are OpenXR controllers: no
// pointer, no keys reach the game. So the controllers are read through OpenXR here and told to the game as what
// it knows - keys and the mouse.
// Where the renderer's interface takes a client's input (SetInputState, the build of 2026-12-18 on) the renderer
// tells the game all of it: keys, the mouse, a menu's pointer. Else, or with host_input=0:
//   keys:  SendInput (what GetAsyncKeyState answers) and the key messages posted to the game's window, which need
//          not be the one in front
//   mouse: handed to the mod's dinput.dll (MW4VR_MouseFeed), which adds it to what the game reads from its mouse
//          device - the game's own mouse stays as it is
// [controllers] in mw4vr.ini: enabled=1 turns it on, the rest names a key for each stick direction and button.
#include "mod.h"
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

static bool g_hudMode;      // the controllers work the mod's HUD keys (see padFrame)
static DWORD g_hudKey[256]; // a key of the HUD mode's is held until this tick; 0: not held
namespace {

enum { L = 0, R = 1 };
// what a controller has: the buttons in the order of their ini keys
enum Btn {
    B_LTRIG, B_RTRIG, B_LGRIP, B_RGRIP, B_X, B_Y, B_A, B_B, B_LSTICK, B_RSTICK, B_MENU,
    B_LUP, B_LDOWN, B_LLEFT, B_LRIGHT, // the left stick's four directions as buttons
    B_RUP, B_RDOWN, B_RLEFT, B_RRIGHT, // the right stick's, when it is not the mouse
    B_COUNT
};
struct BtnDef {
    const wchar_t *key; // its key in [controllers]
    const wchar_t *def; // what it is by default
    const wchar_t *def2; // and while the second layer's button is held (its ini key: "shift_" before the name)
};
// The defaults: fire groups one to three on the triggers and a grip (mouse buttons 1 to 3), jump jets, next enemy,
// zoom, radar range, searchlight, coolant. X is the second layer's button: while it is held (the left thumb is on
// it, so the left stick is out) the right hand and the left hand's trigger and grip are the lance's keys F1..F9,
// crouch and the outside view. A pilot with other keys names them in the ini.
const BtnDef kBtn[B_COUNT] = {
    {L"left_trigger", L"MOUSE2", L"F9"},  {L"right_trigger", L"MOUSE1", L"F7"},
    {L"left_grip", L"SPACE", L"C"},       {L"right_grip", L"MOUSE3", L"F8"},
    {L"x", L"LAYER", L""},                {L"y", L"R", L""},
    {L"a", L"E", L"F5"},                  {L"b", L"Y", L"F6"},
    {L"left_stick_click", L"L", L""},     {L"right_stick_click", L"F", L"V"},
    {L"menu", L"ESC", L""},
    {L"left_stick_up", L"W", L""},        {L"left_stick_down", L"S", L""},
    {L"left_stick_left", L"A", L""},      {L"left_stick_right", L"D", L""},
    {L"right_stick_up", L"", L"F1"},      {L"right_stick_down", L"", L"F3"},
    {L"right_stick_left", L"", L"F4"},    {L"right_stick_right", L"", L"F2"},
};

// a button's target: a virtual key (1..255), a mouse button (256 + 0..2), a button of the joystick the game is shown
// (512 + 0..7: JOY1 to JOY8, with [input] controller_stick=1) or nothing (0); a key may come with
// Shift and / or Ctrl held ("SHIFT+E"): two bits above. LAYER is no key: while held, every button is its second one.
enum { T_NONE = 0, T_MOUSE = 256, T_JOY = 512, T_KEY = 0xff, T_SHIFT = 0x1000, T_CTRL = 0x2000, T_LAYER = 0x4000 };
static const struct {
    const wchar_t *n;
    int vk;
} kNames[] = {{L"SPACE", VK_SPACE},  {L"ESC", VK_ESCAPE},  {L"ENTER", VK_RETURN},  {L"TAB", VK_TAB},
              {L"CTRL", VK_CONTROL}, {L"SHIFT", VK_SHIFT}, {L"ALT", VK_MENU},      {L"BACKSPACE", VK_BACK},
              {L"UP", VK_UP},        {L"DOWN", VK_DOWN},   {L"LEFT", VK_LEFT},     {L"RIGHT", VK_RIGHT},
              {L"INS", VK_INSERT},   {L"DEL", VK_DELETE},  {L"HOME", VK_HOME},     {L"END", VK_END},
              {L"PGUP", VK_PRIOR},   {L"PGDN", VK_NEXT},   {L"PLUS", VK_OEM_PLUS}, {L"MINUS", VK_OEM_MINUS}};
int parseTarget(const wchar_t *s) {
    std::wstring t;
    for (; *s; ++s)
        if (*s != L' ') t += (wchar_t)towupper(*s);
    if (t.empty() || t == L"NONE") return T_NONE;
    if (t == L"LAYER") return T_LAYER;
    int mod = 0;
    for (bool more = true; more;) {
        more = false;
        if (t.rfind(L"SHIFT+", 0) == 0) mod |= T_SHIFT, t.erase(0, 6), more = true;
        if (t.rfind(L"CTRL+", 0) == 0) mod |= T_CTRL, t.erase(0, 5), more = true;
    }
    if (mod) {
        const int k = parseTarget(t.c_str());
        return k > 0 && k < T_MOUSE ? k | mod : -1;
    }
    if (t.size() == 4 && t.rfind(L"NUM", 0) == 0 && t[3] >= L'0' && t[3] <= L'9') return VK_NUMPAD0 + (t[3] - L'0');
    if (t == L"NUMDEL") return VK_DECIMAL;
    if (t == L"[") return VK_OEM_4;
    if (t == L"]") return VK_OEM_6;
    if (t == L"MOUSE1" || t == L"LMB") return T_MOUSE + 0;
    if (t == L"MOUSE2" || t == L"RMB") return T_MOUSE + 1;
    if (t == L"MOUSE3" || t == L"MMB") return T_MOUSE + 2;
    if (t.size() == 4 && t.rfind(L"JOY", 0) == 0 && t[3] >= L'1' && t[3] <= L'8') return T_JOY + (t[3] - L'1');
    for (auto &n : kNames)
        if (t == n.n) return n.vk;
    if (t.size() == 1 && ((t[0] >= L'A' && t[0] <= L'Z') || (t[0] >= L'0' && t[0] <= L'9'))) return (int)t[0];
    if (t.size() >= 2 && t[0] == L'F') { // F1..F12
        int n = _wtoi(t.c_str() + 1);
        if (n >= 1 && n <= 12) return VK_F1 + n - 1;
    }
    return -1; // not understood
}

struct Pad {
    bool on = false, ready = false, failed = false;
    int target[B_COUNT] = {};
    int target2[B_COUNT] = {}; // while the second layer's button is held; none: the first one
    int sent[B_COUNT] = {};    // what a held button was told as - let go as the same, whatever the layer is then
    bool layer = false;
    bool down[B_COUNT] = {};
    float mouseSpeed = 900.0f; // mouse counts a second at the right stick's full throw
    float dead = 0.15f;        // the sticks' dead zone
    float aimSpeed = 900.0f;   // as mouseSpeed, outside a menu; the curve there (core.h: mcStickAim)
    float aimCurve = 0;
    float stickPress = 0.5f;   // as press, for the sticks' directions
    float press = 0.5f, release = 0.35f; // a stick direction or trigger counts as pressed above / released below
    bool rightMouse = true;    // the right stick moves the mouse
    bool onlyBehind = false;   // only while the game's window is not in front (see readIni)
    float accX = 0, accY = 0;  // mouse movement not handed over yet (fractions of a count)
    DWORD last = 0;
    XrActionSet set = XR_NULL_HANDLE;
    XrAction stick[2] = {}, trig[2] = {}, grip[2] = {}, click[2] = {}, btn[2][2] = {}, menu = XR_NULL_HANDLE;
    PFN_xrSyncActions Sync = nullptr;
    PFN_xrGetActionStateFloat GetFloat = nullptr;
    PFN_xrGetActionStateBoolean GetBool = nullptr;
    PFN_xrGetActionStateVector2f GetVec = nullptr;
    void(WINAPI *feed)(long, long, unsigned, unsigned) = nullptr; // dinput.dll: MW4VR_MouseFeed
    void(WINAPI *stick4)(long, long, long, long) = nullptr; // ... MW4VR_StickFeed ([input] controller_stick), else null
    void(WINAPI *stickButtons)(unsigned) = nullptr; // ... MW4VR_StickButtons
    unsigned joyDown = 0;                           // ... what it was told last
    int axis[4] = {};      // the joystick's X, Y, Z, Rz: 1..4 the left stick's x, y, the right one's x, y; below 0: reversed
    float axisCurve = 0;   // core.h: mcStickAim, the right stick's
    float turnCurve = 2;   // core.h: mcStickAxis, the left stick's sideways
    float pitchCurve = 0;  // ... the right stick's up and down; 0: with axisCurve, as its sideways
    float stickFull = 1;   // ... where both are at their end
    float axisStart[4] = {}, axisMost[4] = {1, 1, 1, 1}; // core.h: mcAxisSpan (the throttle's are not used)
    float throttleRate = 0; // core.h: mcLeverStep; 0: the throttle goes back with the stick
    McLever lever;
    bool host = false;          // the renderer tells the game what is pressed and moved
    MW4InputState in = {};      // ... what it was told last
    bool told = false;          // ... and it holds something of ours
    float px = 0.5f, py = 0.5f; // a menu's pointer, parts of the game's picture
    bool pointRay = false;      // [controllers] menu_point: the right controller points at a menu
    XrSpace aim = XR_NULL_HANDLE;
    McPoint point;
    unsigned mouseDown = 0;
    DWORD minHold = 150;       // a press lasts at least this long (ms): the game looks once a frame, see set
    DWORD downAt[B_COUNT] = {};
} s;

template <class F> bool get(F &fn, const char *name) {
    PFN_xrVoidFunction f = nullptr;
    if (!g_vr.gipa || XR_FAILED(g_vr.gipa(g_vr.instance, name, &f)) || !f) {
        logf("controllers: %s not available", name);
        return false;
    }
    fn = (F)f;
    return true;
}

void readIni() {
    const std::wstring ini = g_dir + L"mw4vr.ini";
    s.on = GetPrivateProfileIntW(L"controllers", L"enabled", 0, ini.c_str()) != 0;
    s.host = apiInputKnown() && GetPrivateProfileIntW(L"controllers", L"host_input", 1, ini.c_str()) != 0;
    wchar_t b[64];
    GetPrivateProfileStringW(L"controllers", L"mouse_speed", L"900", b, 64, ini.c_str());
    s.mouseSpeed = (float)_wtof(b);
    s.minHold = (DWORD)GetPrivateProfileIntW(L"controllers", L"min_hold_ms", 150, ini.c_str());
    if (s.minHold > 1000) s.minHold = 150;
    GetPrivateProfileStringW(L"controllers", L"dead_zone", L"0.15", b, 64, ini.c_str());
    s.dead = (float)_wtof(b);
    if (!(s.dead >= 0.0f && s.dead < 0.9f)) s.dead = 0.15f;
    s.rightMouse = GetPrivateProfileIntW(L"controllers", L"right_stick_mouse", 1, ini.c_str()) != 0;
    // only_behind=1: the controllers count only while another window is in front of the game's. A headset on its
    // own shows VR exactly then; while the game's window is in front it shows the flat screen and makes pointer and
    // keys of the controllers itself - both at once would be every click twice.
    s.onlyBehind = GetPrivateProfileIntW(L"controllers", L"only_behind", 0, ini.c_str()) != 0;
    s.pointRay = GetPrivateProfileIntW(L"controllers", L"menu_point", 0, ini.c_str()) != 0;
    for (int i = 0; i < B_COUNT; ++i) {
        GetPrivateProfileStringW(L"controllers", kBtn[i].key, kBtn[i].def, b, 64, ini.c_str());
        int t = parseTarget(b);
        if (t < 0) {
            logf("controllers: %ls=%ls is not a key this knows - left out", kBtn[i].key, b);
            t = T_NONE;
        }
        s.target[i] = t;
        const std::wstring k2 = std::wstring(L"shift_") + kBtn[i].key;
        GetPrivateProfileStringW(L"controllers", k2.c_str(), kBtn[i].def2, b, 64, ini.c_str());
        t = parseTarget(b);
        if (t < 0 || t == T_LAYER) {
            logf("controllers: %ls=%ls is not a key this knows - left out", k2.c_str(), b);
            t = T_NONE;
        }
        s.target2[i] = t;
    }
}

// the sticks' feel ([controllers]), read again while the game runs with [vr] ini_watch
void readFeel() {
    const std::wstring ini = g_dir + L"mw4vr.ini";
    auto num = [&](const wchar_t *key, float def, float lo, float hi) {
        wchar_t b[64];
        GetPrivateProfileStringW(L"controllers", key, L"", b, 64, ini.c_str());
        const float v = b[0] ? (float)_wtof(b) : def;
        return v >= lo && v <= hi ? v : def;
    };
    const float was[3] = {s.aimSpeed, s.aimCurve, s.stickPress};
    s.aimSpeed = num(L"aim_speed", s.mouseSpeed, 1, 10000); // counts a second at the full throw (none: mouse_speed)
    s.aimCurve = num(L"aim_curve", 0, 0, 6);                // 0: each axis squared; 1 to 6: the whole throw's power
    s.stickPress = num(L"stick_press", s.press, 0.2f, 0.95f); // how far a stick goes before its direction's key is pressed
    // The joystick the game is shown: which way of which stick each of its axes is.
    static const wchar_t *const key[4] = {L"axis_x", L"axis_y", L"axis_throttle", L"axis_rudder"};
    static const wchar_t *const def[4] = {L"left_x", L"right_y", L"left_y", L"right_x"};
    static const wchar_t *const way[4] = {L"left_x", L"left_y", L"right_x", L"right_y"};
    for (int i = 0; i < 4; ++i) {
        wchar_t b[64];
        GetPrivateProfileStringW(L"controllers", key[i], def[i], b, 64, ini.c_str());
        const bool back = b[0] == L'-';
        s.axis[i] = 0;
        for (int k = 0; k < 4; ++k)
            if (!_wcsicmp(b + (back ? 1 : 0), way[k])) s.axis[i] = back ? -(k + 1) : k + 1;
    }
    s.axisCurve = num(L"axis_curve", 1.5f, 0, 6);
    s.turnCurve = num(L"turn_curve", 2, 0.5f, 6);
    s.pitchCurve = num(L"pitch_curve", 0, 0.5f, 6);
    s.stickFull = num(L"stick_full", 1, 0.92f, 1); // (above any dead_zone)
    s.throttleRate = num(L"throttle_rate", 0.7f, 0, 10);
    for (int i = 0; i < 4; ++i) { // where an axis begins and ends (axis_x_start, axis_x_max and so on)
        s.axisStart[i] = num((std::wstring(key[i]) + L"_start").c_str(), 0, 0, 0.5f);
        s.axisMost[i] = num((std::wstring(key[i]) + L"_max").c_str(), 1, 0.05f, 1);
        if (s.axisStart[i] > s.axisMost[i]) s.axisStart[i] = s.axisMost[i];
    }
    static std::wstring toldAxes; // (each change once)
    wchar_t now[200];
    swprintf_s(now, L"turn %.2f..%.2f curve %.2f, pitch %.2f..%.2f curve %.2f, torso %.2f..%.2f curve %.2f", s.axisStart[0], s.axisMost[0],
               s.turnCurve, s.axisStart[1], s.axisMost[1], s.pitchCurve, s.axisStart[3], s.axisMost[3], s.axisCurve);
    if (toldAxes != now) toldAxes = now, logf("controllers: joystick axes: %ls", now);
    if (was[0] != s.aimSpeed || was[1] != s.aimCurve || was[2] != s.stickPress)
        logf("controllers: aim_speed=%.0f, aim_curve=%.1f, stick_press=%.2f", s.aimSpeed, s.aimCurve, s.stickPress);
}

void hostKey(int vk, bool down) {
    // The renderer passes a key of the number pad on only by its name without Num Lock (seen in a battle: VK_DELETE
    // fires group 4, which the game has on the pad's decimal key, VK_DECIMAL does nothing).
    static const int pad[10] = {VK_INSERT, VK_END, VK_DOWN, VK_NEXT, VK_LEFT, VK_CLEAR, VK_RIGHT, VK_HOME, VK_UP, VK_PRIOR};
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) vk = pad[vk - VK_NUMPAD0];
    if (vk == VK_DECIMAL) vk = VK_DELETE;
    const uint8_t bit = (uint8_t)(1u << (vk & 7));
    uint8_t &b = s.in.keys[(vk >> 3) & 31];
    b = down ? (uint8_t)(b | bit) : (uint8_t)(b & ~bit);
}
// the frame's keys and movement to the renderer; a menu's pointer is told as a place, not as a movement
void hostTell(long dx, long dy, bool pointer) {
    s.in.size = sizeof s.in;
    s.in.dx = (int32_t)dx, s.in.dy = (int32_t)dy, s.in.wheel = 0;
    s.in.pointerValid = pointer ? 1 : 0, s.in.pointerX = s.px, s.in.pointerY = s.py;
    const bool ok = apiInput(&s.in);
    s.told = true;
    static int said = -1;
    if (said != (int)ok) {
        said = ok;
        logf("controllers: keys and mouse go to the game through the renderer - %s", ok ? "taken" : "NOT TAKEN");
    }
}

// one key or mouse button down or up, told to the game
void send(int target, bool down) {
    if (target == T_NONE) return;
    if (target >= T_JOY && target < T_SHIFT) {
        const unsigned bit = 1u << (target - T_JOY);
        s.joyDown = down ? (s.joyDown | bit) : (s.joyDown & ~bit);
        if (s.stickButtons) s.stickButtons(s.joyDown);
        return;
    }
    if (target >= T_MOUSE && target < T_SHIFT) {
        const unsigned bit = 1u << (target - T_MOUSE);
        s.mouseDown = down ? (s.mouseDown | bit) : (s.mouseDown & ~bit);
        if (s.host) {
            static const int vk[3] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON};
            if (target - T_MOUSE < 3) hostKey(vk[target - T_MOUSE], down);
            return;
        }
        // (handed over with the movement, see padFrame.) A menu takes its clicks as the window's messages, at
        // the system cursor's place:
        HWND mw = *(HWND *)GM_HWND;
        POINT c;
        const int n = target - T_MOUSE;
        // In a battle the game may take a button from the system's mouse and not from its device's state: the
        // system is told too (what GetAsyncKeyState answers), and the game's window gets the button's message.
        static const DWORD ev[3][2] = {{MOUSEEVENTF_LEFTUP, MOUSEEVENTF_LEFTDOWN},
                                       {MOUSEEVENTF_RIGHTUP, MOUSEEVENTF_RIGHTDOWN},
                                       {MOUSEEVENTF_MIDDLEUP, MOUSEEVENTF_MIDDLEDOWN}};
        if (n < 3) { // (a menu too: its pointer is the system's, its click the system's button)
            INPUT in = {};
            in.type = INPUT_MOUSE;
            in.mi.dwFlags = ev[n][down ? 1 : 0];
            SendInput(1, &in, sizeof in);
        }
        if (mw && n < 3 && GetCursorPos(&c) && ScreenToClient(mw, &c)) {
            static const UINT msg[3][2] = {{WM_LBUTTONUP, WM_LBUTTONDOWN},
                                           {WM_RBUTTONUP, WM_RBUTTONDOWN},
                                           {WM_MBUTTONUP, WM_MBUTTONDOWN}};
            static const WPARAM mk[3] = {MK_LBUTTON, MK_RBUTTON, MK_MBUTTON};
            const WPARAM held = down ? mk[n] : 0;
            if (g_menuMode) PostMessageA(mw, WM_MOUSEMOVE, held, MAKELPARAM(c.x, c.y));
            PostMessageA(mw, msg[n][down ? 1 : 0], held, MAKELPARAM(c.x, c.y));
        }
        return;
    }
    if (target & (T_SHIFT | T_CTRL)) { // the modifiers go down before the key and come up after it
        const int key = target & T_KEY;
        if (down) {
            if (target & T_CTRL) send(VK_CONTROL, true);
            if (target & T_SHIFT) send(VK_SHIFT, true);
            send(key, true);
        } else {
            send(key, false);
            if (target & T_SHIFT) send(VK_SHIFT, false);
            if (target & T_CTRL) send(VK_CONTROL, false);
        }
        return;
    }
    if (s.host) {
        hostKey(target, down);
        return;
    }
    const UINT scan = MapVirtualKeyW((UINT)target, MAPVK_VK_TO_VSC);
    INPUT in = {};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = (WORD)target;
    in.ki.wScan = (WORD)scan;
    in.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    SendInput(1, &in, sizeof in);
    // the key's messages go to the window in front; the game's need not be that one
    HWND w = *(HWND *)GM_HWND;
    if (w && GetForegroundWindow() != w) {
        LPARAM lp = 1 | ((LPARAM)scan << 16);
        if (!down) lp |= (LPARAM)0xC0000000;
        PostMessageA(w, down ? WM_KEYDOWN : WM_KEYUP, (WPARAM)target, lp);
    }
}

void set(Btn b, bool down) {
    if (s.down[b] == down) return;
    // The game reads its keys and its mouse once a frame, and a menu's frames are slow: a short press that is
    // over before the next reading was never there for it. So a press is held for a while at least (the release
    // is asked for again with the next frame).
    if (!down && s.target[b] != T_LAYER && GetTickCount() - s.downAt[b] < s.minHold) return;
    if (down) s.downAt[b] = GetTickCount();
    s.down[b] = down;
    if (s.target[b] == T_LAYER) {
        s.layer = down;
        static int toldLayer;
        if (down && toldLayer++ < 2) logf("controllers: %ls held - the second layer's keys count", kBtn[b].key);
        return;
    }
    if (!down) {
        send(s.sent[b], false);
        s.sent[b] = T_NONE;
        return;
    }
    const bool second = s.layer && s.target2[b] != T_NONE;
    const int t = second ? s.target2[b] : s.target[b];
    s.sent[b] = t;
    static int told[B_COUNT][2]; // each input's first presses are logged: what arrived, what the game was told
    if (told[b][second]++ < 2) {
        const wchar_t *lay = second ? L" (second layer)" : L"";
        if (t >= T_JOY && t < T_SHIFT)
            logf("controllers: %ls%ls pressed - the game is told joystick button %d%s", kBtn[b].key, lay, t - T_JOY + 1,
                 s.stickButtons ? "" : ", which it does not have");
        else if (t >= T_MOUSE && t < T_JOY)
            logf("controllers: %ls%ls pressed - the game is told mouse button %d", kBtn[b].key, lay, t - T_MOUSE + 1);
        else if (t)
            logf("controllers: %ls%ls pressed - the game is told key 0x%02x%s%s", kBtn[b].key, lay, t & T_KEY,
                 t & T_SHIFT ? " with Shift" : "", t & T_CTRL ? " with Ctrl" : "");
        else
            logf("controllers: %ls pressed - no key is set for it", kBtn[b].key);
    }
    send(t, true);
}
// a value in 0..1 as a button, with a gap between pressing and releasing so it does not chatter at the edge
void setAnalog(Btn b, float v) {
    const float over = b >= B_LUP ? s.stickPress - s.press : 0; // (a stick's direction)
    set(b, s.down[b] ? v > s.release + over : v > s.press + over);
}

XrAction make(XrActionType type, const char *name, const XrPath *hands, uint32_t n) {
    static PFN_xrCreateAction create;
    if (!create && !get(create, "xrCreateAction")) return XR_NULL_HANDLE;
    XrActionCreateInfo ci = {XR_TYPE_ACTION_CREATE_INFO};
    ci.actionType = type;
    strcpy_s(ci.actionName, name);
    strcpy_s(ci.localizedActionName, name);
    ci.countSubactionPaths = n;
    ci.subactionPaths = hands;
    XrAction a = XR_NULL_HANDLE;
    XrResult r = create(s.set, &ci, &a);
    if (XR_FAILED(r)) {
        logf("controllers: xrCreateAction(%s) failed (%d)", name, (int)r);
        return XR_NULL_HANDLE;
    }
    return a;
}

} // namespace

void padInit() {
    if (s.ready || s.failed) return;
    readIni();
    readFeel();
    if (!s.on) {
        logf("controllers: off ([controllers] enabled=0) - the game is played with keyboard, mouse and joystick");
        s.failed = true;
        return;
    }
    s.failed = true; // until all is made
    PFN_xrStringToPath toPath = nullptr;
    PFN_xrCreateActionSet createSet = nullptr;
    PFN_xrSuggestInteractionProfileBindings suggest = nullptr;
    PFN_xrAttachSessionActionSets attach = nullptr;
    if (!get(toPath, "xrStringToPath") || !get(createSet, "xrCreateActionSet") ||
        !get(suggest, "xrSuggestInteractionProfileBindings") || !get(attach, "xrAttachSessionActionSets") ||
        !get(s.Sync, "xrSyncActions") || !get(s.GetFloat, "xrGetActionStateFloat") ||
        !get(s.GetBool, "xrGetActionStateBoolean") || !get(s.GetVec, "xrGetActionStateVector2f"))
        return;
    auto path = [&](const char *p) {
        XrPath x = XR_NULL_PATH;
        toPath(g_vr.instance, p, &x);
        return x;
    };
    XrActionSetCreateInfo si = {XR_TYPE_ACTION_SET_CREATE_INFO};
    strcpy_s(si.actionSetName, "mw4vr");
    strcpy_s(si.localizedActionSetName, "MW4VR");
    XrResult r = createSet(g_vr.instance, &si, &s.set);
    if (XR_FAILED(r)) {
        logf("controllers: xrCreateActionSet failed (%d)", (int)r);
        return;
    }
    const XrPath hands[2] = {path("/user/hand/left"), path("/user/hand/right")};
    static const char *hn[2] = {"left", "right"};
    static const char *bn[2][2] = {{"x", "y"}, {"a", "b"}};
    std::vector<XrActionSuggestedBinding> bind;
    auto add = [&](XrAction a, const std::string &p) {
        if (a) bind.push_back({a, path(p.c_str())});
    };
    for (int h = 0; h < 2; ++h) {
        const std::string base = std::string("/user/hand/") + hn[h] + "/input/";
        const std::string n = hn[h];
        s.stick[h] = make(XR_ACTION_TYPE_VECTOR2F_INPUT, (n + "_stick").c_str(), &hands[h], 1);
        s.trig[h] = make(XR_ACTION_TYPE_FLOAT_INPUT, (n + "_trigger").c_str(), &hands[h], 1);
        s.grip[h] = make(XR_ACTION_TYPE_FLOAT_INPUT, (n + "_grip").c_str(), &hands[h], 1);
        s.click[h] = make(XR_ACTION_TYPE_BOOLEAN_INPUT, (n + "_stick_click").c_str(), &hands[h], 1);
        add(s.stick[h], base + "thumbstick");
        add(s.trig[h], base + "trigger/value");
        add(s.grip[h], base + "squeeze/value");
        add(s.click[h], base + "thumbstick/click");
        for (int k = 0; k < 2; ++k) {
            s.btn[h][k] = make(XR_ACTION_TYPE_BOOLEAN_INPUT, (std::string("button_") + bn[h][k]).c_str(), &hands[h], 1);
            add(s.btn[h][k], base + bn[h][k] + "/click");
        }
    }
    s.menu = make(XR_ACTION_TYPE_BOOLEAN_INPUT, "menu", &hands[L], 1);
    add(s.menu, "/user/hand/left/input/menu/click");
    if (bind.size() < 13) {
        logf("controllers: only %u of 13 actions could be made - the controllers stay off", (unsigned)bind.size());
        return;
    }
    XrAction aim = XR_NULL_HANDLE;
    if (s.pointRay) {
        aim = make(XR_ACTION_TYPE_POSE_INPUT, "right_aim", &hands[R], 1);
        add(aim, "/user/hand/right/input/aim/pose");
    }
    XrInteractionProfileSuggestedBinding sb = {XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    sb.interactionProfile = path("/interaction_profiles/oculus/touch_controller");
    sb.countSuggestedBindings = (uint32_t)bind.size();
    sb.suggestedBindings = bind.data();
    r = suggest(g_vr.instance, &sb);
    if (XR_FAILED(r)) {
        logf("controllers: the runtime takes no bindings for the Touch controllers (%d)", (int)r);
        return;
    }
    XrSessionActionSetsAttachInfo ai = {XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    ai.countActionSets = 1;
    ai.actionSets = &s.set;
    r = attach(g_vr.session, &ai);
    if (XR_FAILED(r)) {
        logf("controllers: xrAttachSessionActionSets failed (%d)", (int)r);
        return;
    }
    PFN_xrCreateActionSpace space = nullptr;
    if (aim && get(space, "xrCreateActionSpace")) {
        XrActionSpaceCreateInfo ci = {XR_TYPE_ACTION_SPACE_CREATE_INFO};
        ci.action = aim, ci.subactionPath = hands[R], ci.poseInActionSpace.orientation.w = 1;
        r = space(g_vr.session, &ci, &s.aim);
        if (XR_FAILED(r)) s.aim = XR_NULL_HANDLE;
        logf(s.aim ? "controllers: the right one points at the menus" : "controllers: no aim to point with (%d)", (int)r);
    }
    HMODULE d = GetModuleHandleW(L"dinput.dll");
    s.feed = d ? (void(WINAPI *)(long, long, unsigned, unsigned))GetProcAddress(d, "MW4VR_MouseFeed") : nullptr;
    const bool asStick = GetPrivateProfileIntW(L"input", L"controller_stick", 0, (g_dir + L"mw4vr.ini").c_str()) != 0;
    s.stick4 = d && asStick ? (void(WINAPI *)(long, long, long, long))GetProcAddress(d, "MW4VR_StickFeed") : nullptr;
    s.stickButtons = s.stick4 ? (void(WINAPI *)(unsigned))GetProcAddress(d, "MW4VR_StickButtons") : nullptr;
    if (asStick)
        logf(s.stick4 ? "controllers: their sticks are the game's joystick (axes %d %d %d %d)"
                      : "controllers: no joystick for the game - the mod's dinput.dll is not there, or an older one",
             s.axis[0], s.axis[1], s.axis[2], s.axis[3]);
    s.failed = false;
    s.ready = true;
    logf("controllers: on - the headset's controllers are the game's keys and mouse (13 inputs bound; mouse %s, "
         "right stick %s, %.0f counts a second)",
         s.host ? "and keys through the renderer" : s.feed ? "through the mod's dinput.dll" : "NOT there: the mod's dinput.dll is not loaded",
         s.rightMouse ? "moves the mouse" : "is four keys", s.mouseSpeed);
}

bool padPress(int vk, bool down) {
    if (!s.ready || !s.host || !g_vr.running) return false;
    send(vk <= -11 ? T_JOY + (-11 - vk) : vk == -10 ? T_MOUSE + 2 : vk < 0 ? T_MOUSE + (-1 - vk) : vk, down);
    return true;
}

static DWORD g_pointAt; // when the renderer was last told a menu's pointer
bool padPointer(float *x, float *y) {
    if (!s.ready || !s.host || !g_menuMode || !g_pointAt || GetTickCount() - g_pointAt > 2000) return false;
    *x = s.px, *y = s.py;
    return true;
}
bool padPoint(float x, float y) {
    float was[2];
    if (!padPointer(&was[0], &was[1])) return false;
    s.px = fminf(fmaxf(x, 0.0f), 0.999f), s.py = fminf(fmaxf(y, 0.0f), 0.999f);
    s.point.stick = true, s.point.from[0] = s.point.ray[0], s.point.from[1] = s.point.ray[1]; // (as the stick would)
    return true;
}

void padRead() {
    if (s.ready) readFeel();
}

void padFrame() {
    if (!s.ready || !g_vr.running) return;
    if (s.onlyBehind && !g_e2eOn) { // (a test run's keys go this way whatever is in front)
        HWND w = *(HWND *)GM_HWND;
        if (w && GetForegroundWindow() == w) { // the flat screen: everything held is let go, nothing is read
            for (int i = 0; i < B_COUNT; ++i) set((Btn)i, false);
            if (s.host) {
                if (s.told && !s.mouseDown) apiInput(nullptr), s.told = false, s.in = {};
                return;
            }
            if (s.feed && s.mouseDown == 0 && s.last) s.feed(0, 0, 0, 7), s.last = 0;
            return;
        }
    }
    XrActiveActionSet as = {s.set, XR_NULL_PATH};
    XrActionsSyncInfo sync = {XR_TYPE_ACTIONS_SYNC_INFO};
    sync.countActiveActionSets = 1;
    sync.activeActionSets = &as;
    XrResult r = s.Sync(g_vr.session, &sync);
    static int told;
    if (r != XR_SUCCESS) { // (also "session not focused": nothing is read then)
        if (told++ < 5) logf("controllers: xrSyncActions %d - nothing read this frame", (int)r);
        return;
    }
    auto fl = [&](XrAction a) {
        XrActionStateFloat st = {XR_TYPE_ACTION_STATE_FLOAT};
        XrActionStateGetInfo gi = {XR_TYPE_ACTION_STATE_GET_INFO};
        gi.action = a;
        return a && XR_SUCCEEDED(s.GetFloat(g_vr.session, &gi, &st)) && st.isActive ? st.currentState : 0.0f;
    };
    auto bo = [&](XrAction a) {
        XrActionStateBoolean st = {XR_TYPE_ACTION_STATE_BOOLEAN};
        XrActionStateGetInfo gi = {XR_TYPE_ACTION_STATE_GET_INFO};
        gi.action = a;
        return a && XR_SUCCEEDED(s.GetBool(g_vr.session, &gi, &st)) && st.isActive && st.currentState;
    };
    auto ve = [&](XrAction a) {
        XrActionStateVector2f st = {XR_TYPE_ACTION_STATE_VECTOR2F};
        XrActionStateGetInfo gi = {XR_TYPE_ACTION_STATE_GET_INFO};
        gi.action = a;
        XrVector2f v = {0, 0};
        if (a && XR_SUCCEEDED(s.GetVec(g_vr.session, &gi, &st)) && st.isActive) v = st.currentState;
        return v;
    };
    const XrVector2f ls = ve(s.stick[L]), rs = ve(s.stick[R]);
    // The page that tells what the controllers do: X and Y kept held for a while. Any button goes on to its second
    // part and then closes it, and until all
    // are let go again none of them is the game's: closed with the trigger, the page would fire the weapons.
    const bool xy = bo(s.btn[L][0]) && bo(s.btn[L][1]);
    static bool wasXY, hudBefore, helpWas, helpWait;
    static DWORD xyAt;
    const DWORD t = GetTickCount();
    if (xy && !wasXY) xyAt = t, hudBefore = g_hudMode;
    if (xy && xyAt && t - xyAt > 800 && !g_helpOn && !g_menuMode) {
        xyAt = 0;
        g_hudMode = hudBefore; // (the press had changed it)
        helpShow(true, true);
        logf("controllers: X and Y held - the page of what they do is up");
    }
    bool any = bo(s.menu);
    for (int h = 0; h < 2; ++h)
        any = any || bo(s.btn[h][0]) || bo(s.btn[h][1]) || bo(s.click[h]) || fl(s.trig[h]) > s.release ||
              fl(s.grip[h]) > s.release;
    if (g_helpOn && !helpWas) helpWait = true;
    if (!any) helpWait = false;
    if (g_helpOn && any && !helpWait) helpNext(), helpWait = true;
    helpWas = g_helpOn;
    static long axes[4]; // (what the joystick was last told: the throttle stays there while the game gets nothing)
    auto nothing = [&] {
        for (int i = 0; i < B_COUNT; ++i) set((Btn)i, false);
        if (s.stick4) s.stick4(0, 0, axes[2], 0);
        if (s.host)
            hostTell(0, 0, false);
        else if (s.feed)
            s.feed(0, 0, s.mouseDown, 7);
        s.last = 0;
    };
    if (g_helpOn || helpWait) {
        wasXY = xy;
        nothing();
        return;
    }
    static bool hinted;
    static int seatFrames;
    // (a second in the seat: a battle's very first frame has the cockpit too, before the flight around the mech)
    static DWORD seatAt;
    if (!g_mechSeated || g_mechSeat.outside || g_menuMode)
        seatAt = 0;
    else if (!seatAt)
        seatAt = GetTickCount() | 1;
    else if (!hinted && g_frame - g_vrEyesFrame <= 2 && GetTickCount() - seatAt > 1000 && ++seatFrames > 30)
        hinted = true, noteShow(L"Help: hold X and Y", 8);
    if (!seatAt) seatFrames = 0;
    static bool seen;
    if (!seen && (fabsf(ls.x) > 0.5f || fabsf(ls.y) > 0.5f || fabsf(rs.x) > 0.5f || fabsf(rs.y) > 0.5f ||
                  fl(s.trig[L]) > 0.5f || fl(s.trig[R]) > 0.5f)) {
        seen = true;
        logf("controllers: the first input arrived (left stick %.2f %.2f, right stick %.2f %.2f)", ls.x, ls.y, rs.x,
             rs.y);
    }
    // The HUD mode (X and Y together: on / off): the controllers work the mod's own HUD keys instead of the game's.
    // A: the next part (radar, target, damage, lance list, weapons, top strip) is chosen and framed. Right trigger:
    // the chosen part goes onto the monitor or the glass looked at. B: it leaves its monitor for the glass. Right
    // stick: its place; left stick up / down: its size, left / right: nearer / farther. Left trigger: the quality's
    // next step (Ctrl+F8), left grip: the benchmark (Ctrl+F7), the left stick pressed: the frame rate (Ctrl+F6).
    {
        static bool was[6];
        static int part = 5; // (weapons)
        static DWORD nextRep;
        if (xy && !wasXY) {
            g_hudMode = !g_hudMode;
            logf("controllers: HUD mode %s", g_hudMode ? "on" : "off");
            noteShow(g_hudMode ? L"HUD mode on - keep X and Y held for the help" : L"HUD mode off", 6);
        }
        wasXY = xy;
        if (g_hudMode) {
            auto chord = [&](bool shift, int vk) {
                g_hudKey[VK_CONTROL] = g_hudKey[VK_MENU] = g_hudKey[vk] = t + 120;
                g_hudKey[VK_SHIFT] = shift ? t + 120 : 0;
            };
            const bool now[6] = {bo(s.btn[R][0]),         fl(s.trig[R]) > s.press, bo(s.btn[R][1]),
                                 fl(s.trig[L]) > s.press, fl(s.grip[L]) > s.press, bo(s.click[L])};
            auto ctrl = [&](int vk) {
                g_hudKey[VK_CONTROL] = g_hudKey[vk] = t + 120;
                g_hudKey[VK_MENU] = g_hudKey[VK_SHIFT] = 0;
            };
            if (!xy) {
                if (now[0] && !was[0]) part = part % 6 + 1, chord(true, '0' + part);
                if (now[1] && !was[1]) chord(false, '0' + part);
                if (now[2] && !was[2]) chord(true, '9');
                if (now[3] && !was[3]) ctrl(VK_F8);
                if (now[4] && !was[4]) ctrl(VK_F7);
                if (now[5] && !was[5]) ctrl(VK_F6);
                if (t >= nextRep) { // (the keys count once a press: a held stick presses again and again)
                    int vk = 0;
                    if (rs.y > s.press) vk = VK_UP;
                    else if (rs.y < -s.press) vk = VK_DOWN;
                    else if (rs.x > s.press) vk = VK_RIGHT;
                    else if (rs.x < -s.press) vk = VK_LEFT;
                    else if (ls.y > s.press) vk = VK_PRIOR;
                    else if (ls.y < -s.press) vk = VK_NEXT;
                    else if (ls.x > s.press) vk = VK_DELETE;
                    else if (ls.x < -s.press) vk = VK_INSERT;
                    if (vk) chord(true, vk), g_hudKey[vk] = t + 60, nextRep = t + 180;
                }
            }
            for (int i = 0; i < 6; ++i) was[i] = now[i];
            nothing(); // the game gets nothing meanwhile
            return;
        }
    }
    setAnalog(B_LTRIG, fl(s.trig[L]));
    setAnalog(B_RTRIG, fl(s.trig[R]));
    setAnalog(B_LGRIP, fl(s.grip[L]));
    setAnalog(B_RGRIP, fl(s.grip[R]));
    set(B_X, bo(s.btn[L][0]));
    set(B_Y, bo(s.btn[L][1]));
    set(B_A, bo(s.btn[R][0]));
    set(B_B, bo(s.btn[R][1]));
    set(B_LSTICK, bo(s.click[L]));
    set(B_RSTICK, bo(s.click[R]));
    set(B_MENU, bo(s.menu));
    // as the game's joystick: in a battle, and the right stick not while it is the lance's keys
    const bool asAxes = s.stick4 && !g_menuMode;
    bool used[4] = {};
    for (int a : s.axis)
        if (a && asAxes) used[abs(a) - 1] = true;
    if (s.stick4) {
        float v[4] = {}; // (left x, y, right x, y)
        mcStickAim(ls.x, ls.y, s.dead, 0, &v[0], &v[1]); // (each axis for itself: who walks on does not turn)
        v[0] = mcStickAxis(ls.x, s.dead, s.turnCurve, s.stickFull);
        if (!s.layer) mcStickAim(rs.x, rs.y, s.dead, s.axisCurve, &v[2], &v[3]);
        if (!s.layer && s.pitchCurve > 0) v[3] = mcStickAxis(rs.y, s.dead, s.pitchCurve, s.stickFull);
        long out[4];
        for (int i = 0; i < 4; ++i) {
            const int a = asAxes ? s.axis[i] : 0;
            float to = a ? v[abs(a) - 1] * (a < 0 ? -1.0f : 1.0f) : 0;
            if (i == 2 && s.axis[2]) { // (the throttle: it stays as it is in a paused battle, and is down before one)
                static DWORD was;
                const DWORD at = GetTickCount();
                const float dt = was && at - was < 200 ? (float)(at - was) / 1000.0f : 0;
                was = at;
                if (!g_mechSeated) s.lever = McLever{};
                else if (s.throttleRate > 0) to = mcLeverStep(s.lever, to, s.throttleRate, dt);
                to = mcThrottleAxis(g_mechSeated ? to : 0);
            }
            if (i != 2) to = mcAxisSpan(to, s.axisStart[i], s.axisMost[i]);
            out[i] = lroundf(to * 1000.0f);
            float plan;
            if (e2eAxis(i, &plan)) out[i] = lroundf(plan * 1000.0f);
        }
        s.stick4(out[0], out[1], out[2], out[3]);
        memcpy(axes, out, sizeof axes);
    }
    setAnalog(B_LUP, used[1] ? 0 : ls.y);
    setAnalog(B_LDOWN, used[1] ? 0 : -ls.y);
    setAnalog(B_LLEFT, used[0] ? 0 : -ls.x);
    setAnalog(B_LRIGHT, used[0] ? 0 : ls.x);
    const DWORD now = GetTickCount();
    float dt = s.last ? (float)(now - s.last) / 1000.0f : 0.0f;
    if (dt > 0.1f) dt = 0.1f;
    s.last = now;
    long mx = 0, my = 0;
    const bool stickKeys = !s.rightMouse || s.layer;
    if (!stickKeys) {
        for (int i = B_RUP; i <= B_RRIGHT; ++i) set((Btn)i, false);
        float ax, ay;
        mcStickAim(rs.x, rs.y, s.dead, g_menuMode ? 0 : s.aimCurve, &ax, &ay);
        if (used[2]) ax = 0;
        if (used[3]) ay = 0;
        const float speed = g_menuMode ? s.mouseSpeed : s.aimSpeed;
        s.accX += ax * speed * dt;
        s.accY += -ay * speed * dt; // stick up = mouse up = a smaller y
        mx = (long)s.accX, my = (long)s.accY;
        s.accX -= (float)mx, s.accY -= (float)my;
        // In a menu (the shell, the paused battle) the game takes the pointer from the system's cursor, not from
        // its mouse device: there the stick moves the cursor itself, inside the game's window.
        HWND w = *(HWND *)GM_HWND;
        RECT rc;
        POINT o = {0, 0}, c;
        // (not while the left button is held: a click is a press and a release on the same spot)
        if (g_menuMode && (s.mouseDown & 1)) mx = my = 0;
        static bool menuWas;
        if (g_menuMode && !menuWas) s.px = s.py = 0.5f; // (a menu comes up: its pointer begins in the middle)
        menuWas = g_menuMode;
        if (s.host && g_menuMode) {
            if (w && GetClientRect(w, &rc) && rc.right > 0 && rc.bottom > 0) {
                s.px = fminf(fmaxf(s.px + (float)mx * 0.667f / (float)rc.right, 0.0f), 0.999f);
                s.py = fminf(fmaxf(s.py + (float)my * 0.667f / (float)rc.bottom, 0.0f), 0.999f);
            }
            if (s.aim) {
                float hit[2], at[2] = {s.px, s.py};
                const bool there = vrMenuPoint(s.aim, &hit[0], &hit[1]);
                // (and a moment longer: the game takes the click a frame or two after it was let go)
                static DWORD pulled;
                if ((s.mouseDown & 1) || fl(s.trig[R]) > 0.15f) pulled = now | 1;
                const bool pull = pulled && now - pulled < 150;
                if (mcPointStep(s.point, there ? hit : nullptr, mx || my, pull, at)) {
                    static bool said;
                    if (!said) said = true, logf("controllers: the right one's aim moves the menu's pointer (%.2f, %.2f)", at[0], at[1]);
                    s.px = at[0], s.py = at[1];
                }
            }
            mx = my = 0;
        } else if (g_menuMode && (mx || my) && w && GetClientRect(w, &rc) && ClientToScreen(w, &o) && GetCursorPos(&c)) {
            static bool said;
            if (!said) said = true, logf("controllers: in a menu the right stick moves the pointer");
            long x = c.x + mx * 2 / 3, y = c.y + my * 2 / 3; // (a pointer wants less speed than a torso)
            if (x < o.x) x = o.x;
            if (y < o.y) y = o.y;
            if (x > o.x + rc.right - 1) x = o.x + rc.right - 1;
            if (y > o.y + rc.bottom - 1) y = o.y + rc.bottom - 1;
            SetCursorPos((int)x, (int)y);
            mx = my = 0;
        }
    } else {
        setAnalog(B_RUP, rs.y);
        setAnalog(B_RDOWN, -rs.y);
        setAnalog(B_RLEFT, -rs.x);
        setAnalog(B_RRIGHT, rs.x);
    }
    if (s.host)
        hostTell(mx, my, g_menuMode), g_pointAt = g_menuMode ? GetTickCount() : 0;
    else if (s.feed) s.feed(mx, my, s.mouseDown, 7);
}

// what a target does in the game as it comes, and its key: a pilot with other keys sees the key at least
static std::wstring padMeans(int t) {
    static const struct {
        int target;
        const wchar_t *what;
    } known[] = {{T_MOUSE + 0, L"fire group 1"}, {T_MOUSE + 1, L"fire group 2"},  {T_MOUSE + 2, L"fire group 3"},
                 {T_JOY + 1, L"fire group 3"},   {VK_DECIMAL, L"fire group 4"},
                 {VK_SPACE, L"jump jets"},       {'E', L"target the next enemy"}, {'Y', L"zoom window"},
                 {'R', L"radar range"},          {'L', L"searchlight"},           {'F', L"flush coolant"},
                 {'C', L"crouch / stand up"},    {'V', L"seen from outside"},     {VK_ESCAPE, L"pause menu"}};
    if (t == T_NONE) return L"";
    std::wstring key;
    if (t & T_CTRL) key += L"Ctrl+";
    if (t & T_SHIFT) key += L"Shift+";
    const int k = t & (T_KEY | T_MOUSE | T_JOY);
    const wchar_t *name = nullptr;
    for (auto &n : kNames)
        if (n.vk == k) name = n.n;
    if (k >= T_JOY)
        key += L"joystick " + std::to_wstring(k - T_JOY + 1);
    else if (k >= T_MOUSE)
        key += L"mouse " + std::to_wstring(k - T_MOUSE + 1);
    else if (name)
        key += name;
    else if (k >= VK_F1 && k <= VK_F12)
        key += L"F" + std::to_wstring(k - VK_F1 + 1);
    else if (k >= VK_NUMPAD0 && k <= VK_NUMPAD9)
        key += L"Num" + std::to_wstring(k - VK_NUMPAD0);
    else if (k == VK_DECIMAL)
        key += L"NumDel";
    else if (k == VK_OEM_4 || k == VK_OEM_6)
        key += k == VK_OEM_4 ? L"[" : L"]";
    else
        key += (wchar_t)k;
    for (auto &n : known)
        if (n.target == t) return std::wstring(n.what) + L"  (" + key + L")";
    if (k >= VK_F1 && k <= VK_F12 && t == k) return L"lance: " + key;
    return L"the game's key " + key;
}

std::vector<HelpText> padHelp(int page) {
    static const wchar_t *const name[B_COUNT] = {
        L"Left trigger",       L"Right trigger",       L"Left grip",  L"Right grip", L"X", L"Y", L"A", L"B",
        L"Left stick pressed", L"Right stick pressed", L"Menu button"};
    static const Btn order[] = {B_RTRIG, B_LTRIG, B_RGRIP, B_LGRIP, B_A, B_B, B_X, B_Y, B_LSTICK, B_RSTICK, B_MENU};
    std::vector<HelpText> v;
    // a stick's four ways as keys: "up F1, right F2, ..."
    auto ways = [](const int *t, Btn up) {
        static const wchar_t *const way[4] = {L"up: ", L"right: ", L"down: ", L"left: "};
        const int at[4] = {up, up + 3, up + 1, up + 2};
        std::wstring all;
        for (int i = 0; i < 4; ++i)
            if (t[at[i]]) all += (all.empty() ? L"" : L",  ") + std::wstring(way[i]) + padMeans(t[at[i]]);
        return all;
    };
    auto line = [&](const std::wstring &key, const std::wstring &what) {
        if (!what.empty()) v.push_back({key, what});
    };
    auto head = [&](const std::wstring &what) { v.push_back({L"", what}); };
    int layer = -1;
    for (Btn b : order)
        if (s.target[b] == T_LAYER) layer = b;
    if (page == 0) {
        head(L"MW4VR controllers, 1 of 2   -   any button: the next page (the game waits)");
        head(L"In the mech");
        line(L"Left stick", s.stick4 ? L"turn the mech; the throttle (it stays there)" : ways(s.target, B_LUP));
        line(L"Right stick", s.rightMouse ? L"turn the torso and aim" : ways(s.target, B_RUP));
        for (Btn b : order)
            if (b != layer) line(name[b], padMeans(s.target[b]));
        head(L"Menus");
        line(L"Right stick", L"move the pointer");
        line(L"Right trigger", L"click");
        return v;
    }
    head(L"MW4VR controllers, 2 of 2   -   any button: back to the game");
    if (layer >= 0) {
        head(std::wstring(name[layer]) + L" held:  the lance and more");
        line(L"Right stick", ways(s.target2, B_RUP));
        for (Btn b : order)
            if (b != layer) line(name[b], padMeans(s.target2[b]));
    }
    head(L"HUD mode:  X and Y together begin and end it");
    line(L"A", L"choose the next part of the HUD");
    line(L"Right trigger", L"put it where you look (on a monitor or free)");
    line(L"B", L"take it off its monitor");
    line(L"Right stick", L"move it");
    line(L"Left stick", L"up / down: its size,  left / right: farther / nearer");
    line(L"Left trigger", L"picture quality: Max, High, Medium, Low, your own");
    line(L"Left grip", L"benchmark for the best quality (stand still, 50 s)");
    line(L"Left stick pressed", L"frames a second on / off");
    head(L"X and Y held for a second:  this help");
    return v;
}

// the mouse buttons the controllers hold now (bit 0: left, 1: right, 2: middle)
// (through the renderer: the game has them already, nothing else is to tell it of them)
unsigned padMouseDown() { return s.host ? 0 : s.mouseDown; }
short padGameKey(int vk) {
    return s.host && vk > 0 && vk < 256 && (s.in.keys[vk >> 3] >> (vk & 7) & 1) ? (short)0x8000 : (short)0;
}
short padHudKey(int vk) { return vk >= 0 && vk < 256 && g_hudKey[vk] && GetTickCount() < g_hudKey[vk] ? (short)0x8000 : 0; }
