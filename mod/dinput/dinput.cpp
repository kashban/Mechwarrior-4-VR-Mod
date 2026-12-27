// MW4VR: dinput.dll for the game folder, in front of the system's.
//
// The game asks the old DirectInput (version 7) for every input device there is. For the class "other HID devices"
// (light controllers, receivers, head sets' buttons - nothing a game steers with) the system's dinput.dll damages
// the heap on some PCs while it describes them: the game then dies at start-up or a little later, four times out
// of five. A test program of fifty lines that only lists the devices does the same, so it is not the game's fault.
// Mice, keyboards and joysticks listed on their own are safe.
//
// So: "every device" becomes mice, then keyboards, then joysticks, and the class of the other devices is empty.
// Everything else goes to the system's dinput.dll untouched. What was asked is written to mw4vr_dinput.log.
#define DIRECTINPUT_VERSION 0x0700
#define INITGUID
#include <windows.h>
#include <dinput.h>
#include <cstdarg>
#include <cstdio>
#include <share.h>

static HMODULE g_real;
static char g_log[MAX_PATH];
static int g_lines;

static void say(const char *fmt, ...) {
    if (!g_log[0] || g_lines >= 200) return; // a game that asks every frame must not fill the disk
    FILE *f = _fsopen(g_log, g_lines++ ? "a" : "w", _SH_DENYNO);
    if (!f) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "%02d:%02d:%02d.%03d  ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list a;
    va_start(a, fmt);
    vfprintf(f, fmt, a);
    va_end(a);
    fputc('\n', f);
    fclose(f);
}

static FARPROC real(const char *name) {
    if (!g_real) {
        char p[MAX_PATH];
        UINT n = GetSystemDirectoryA(p, sizeof p - 16); // of a 32-bit process: SysWOW64
        if (!n || n >= sizeof p - 16) return 0;
        lstrcatA(p, "\\dinput.dll");
        g_real = LoadLibraryA(p);
        say(g_real ? "the system's DirectInput: %s" : "the system's DirectInput not loaded: %s", p);
    }
    return g_real ? GetProcAddress(g_real, name) : 0;
}

// the game's callback, and whether it has said "enough"
struct Each {
    LPDIENUMDEVICESCALLBACKA cb;
    void *ref;
    bool stopped;
    int n;
};

static BOOL CALLBACK each(const DIDEVICEINSTANCEA *d, void *p) {
    Each *e = (Each *)p;
    if (e->n++ < 24) say("  device: type %08lx '%s'", d->dwDevType, d->tszInstanceName);
    if (e->cb(d, e->ref) == DIENUM_CONTINUE) return DIENUM_CONTINUE;
    e->stopped = true;
    return DIENUM_STOP;
}

// [input] in mw4vr.ini, read when the game makes its first device:
//   joysticks=0   the game is shown no joysticks and gamepads (a headset's Wine dies in its own DirectInput when the
//                 game opens the virtual gamepad it offers); 1 = as they are
//   controller_stick=1  the game is shown a joystick made of the headset's hand controllers (see Stick); 0 = it is not
//   background=1  the game's devices read while its window is not in front too (see [vr] run_behind); 0 = as the game
//                 asks
static char g_ini[MAX_PATH];
static int g_joysticks = 1, g_background = 0, g_controllers = 0, g_stickOn = 0;
static void settings() {
    static bool done;
    if (done || !g_ini[0]) return;
    done = true;
    g_joysticks = (int)GetPrivateProfileIntA("input", "joysticks", 1, g_ini);
    g_background = (int)GetPrivateProfileIntA("input", "background", 0, g_ini);
    g_controllers = (int)GetPrivateProfileIntA("controllers", "enabled", 0, g_ini);
    g_stickOn = (int)GetPrivateProfileIntA("input", "controller_stick", 0, g_ini);
    if (g_stickOn) say("[input] controller_stick=1: the headset's controllers are shown to the game as a joystick");
    if (!g_joysticks) say("[input] joysticks=0: the game is shown the mouse and the keyboard alone");
    if (g_background) say("[input] background=1: the game's devices read behind another window too");
}

// What the mod (d3d11.dll, pad.cpp) adds to the game's mouse: a headset's hand controllers moved as a mouse.
// Added to what the game reads from its mouse device; the real mouse stays as it is.
static volatile LONG g_feedX, g_feedY;
static volatile LONG g_feedButtons; // bit 0..2: the buttons held by the mod
static volatile LONG g_feedTick;    // when it was fed last (GetTickCount); 0 = never
extern "C" void WINAPI MW4VR_MouseFeed(long dx, long dy, unsigned buttons, unsigned mask) {
    InterlockedExchangeAdd(&g_feedX, dx);
    InterlockedExchangeAdd(&g_feedY, dy);
    LONG was = g_feedButtons;
    InterlockedExchange(&g_feedButtons, (LONG)((was & ~mask) | (buttons & mask)));
    InterlockedExchange(&g_feedTick, (LONG)(GetTickCount() | 1));
}

// The game's devices are the system's own objects; three entries of their table go through here (the table is
// one per kind of device and patched once): 9 GetDeviceState, 10 GetDeviceData, 13 SetCooperativeLevel.
typedef HRESULT(STDMETHODCALLTYPE *SetCoop)(void *self, HWND w, DWORD flags);
typedef HRESULT(STDMETHODCALLTYPE *GetState)(void *self, DWORD cb, void *data);
typedef HRESULT(STDMETHODCALLTYPE *GetData)(void *self, DWORD cb, DIDEVICEOBJECTDATA *d, DWORD *n, DWORD flags);
static struct { void **tab; SetCoop coop; GetState state; GetData data; } g_tab[8];
static void *g_mice[4]; // the mouse devices the game made
static HRESULT STDMETHODCALLTYPE coopOurs(void *self, HWND w, DWORD flags) {
    SetCoop was = nullptr;
    for (auto &t : g_tab)
        if (t.tab == *(void ***)self) was = t.coop;
    DWORD f = flags;
    if (g_background) f = (flags & ~(DWORD)(DISCL_FOREGROUND | DISCL_EXCLUSIVE)) | DISCL_BACKGROUND | DISCL_NONEXCLUSIVE;
    HRESULT hr = was ? was(self, w, f) : DIERR_GENERIC;
    if (f != flags) say("a device's cooperative level %08lx -> %08lx (background): %08lx", flags, f, hr);
    return hr;
}
static HRESULT STDMETHODCALLTYPE stateOurs(void *self, DWORD cb, void *data) {
    GetState was = nullptr;
    for (auto &t : g_tab)
        if (t.tab == *(void ***)self) was = t.state;
    HRESULT hr = was ? was(self, cb, data) : DIERR_GENERIC;
    bool mouse = false;
    for (void *m : g_mice) mouse = mouse || m == self;
    static int saidState;
    if (mouse && saidState++ < 1) say("the game reads its mouse's state (%lu bytes): %08lx", cb, hr);
    // (a DIMOUSESTATE is 16 bytes, a DIMOUSESTATE2 20: three axes, then the buttons)
    const LONG tick = g_feedTick;
    if (!mouse || !data || cb < 16 || !tick || GetTickCount() - (DWORD)tick > 500) return hr;
    DIMOUSESTATE *m = (DIMOUSESTATE *)data;
    if (FAILED(hr)) { // the real mouse gives nothing (not acquired, lost): the fed one alone
        memset(data, 0, cb);
        hr = DI_OK;
    }
    m->lX += InterlockedExchange(&g_feedX, 0);
    m->lY += InterlockedExchange(&g_feedY, 0);
    const LONG held = g_feedButtons;
    for (int i = 0; i < 3; ++i)
        if (held & (1 << i)) m->rgbButtons[i] |= 0x80;
    static int saidHeld;
    if (held && saidHeld++ < 3) say("a mouse button of the controllers' in the state the game reads: %lx (%lu bytes)", held, cb);
    return hr;
}
// The game may take its mouse buttons as events (GetDeviceData) and not from the state: a button the mod holds or
// lets go is added to the events as one, once.
static LONG g_dataButtons; // the fed buttons as the game's events have them so far
static HRESULT STDMETHODCALLTYPE dataOurs(void *self, DWORD cb, DIDEVICEOBJECTDATA *d, DWORD *n, DWORD flags) {
    GetData was = nullptr;
    for (auto &t : g_tab)
        if (t.tab == *(void ***)self) was = t.data;
    const DWORD room = n ? *n : 0;
    HRESULT hr = was ? was(self, cb, d, n, flags) : DIERR_GENERIC;
    static int saidData;
    if (saidData++ < 1) say("the game reads a device's events (%lu bytes each, room for %lu, flags %lx): %08lx", cb, room, flags, hr);
    bool mouse = false;
    for (void *m : g_mice) mouse = mouse || m == self;
    const LONG tick = g_feedTick;
    if (!mouse || !d || !n || room == INFINITE || cb < sizeof(DIDEVICEOBJECTDATA) || !tick ||
        GetTickCount() - (DWORD)tick > 500)
        return hr;
    DWORD got = SUCCEEDED(hr) ? *n : 0;
    const LONG held = g_feedButtons;
    LONG told = g_dataButtons;
    static DWORD seq = 0x40000000;
    for (int i = 0; i < 3 && got < room; ++i) {
        if (((held ^ told) & (1 << i)) == 0) continue;
        DIDEVICEOBJECTDATA *e = (DIDEVICEOBJECTDATA *)((BYTE *)d + got * cb);
        memset(e, 0, cb);
        e->dwOfs = (DWORD)(DIMOFS_BUTTON0 + i);
        e->dwData = (held & (1 << i)) ? 0x80 : 0;
        e->dwTimeStamp = GetTickCount();
        e->dwSequence = ++seq;
        told ^= 1 << i;
        ++got;
        static int said;
        if (said++ < 4) say("a mouse button of the controllers' as an event: button %d %s", i + 1, e->dwData ? "down" : "up");
    }
    if (!(flags & DIGDD_PEEK)) g_dataButtons = told;
    if (got != (SUCCEEDED(hr) ? *n : 0)) {
        *n = got;
        if (FAILED(hr)) hr = DI_OK;
    }
    return hr;
}
static void ours(REFGUID g, void *dev) {
    if (!dev) return;
    settings();
    if (g == GUID_SysMouse)
        for (void *&m : g_mice)
            if (!m || m == dev) {
                m = dev;
                break;
            }
    // The devices' tables are touched for a headset on its own alone ([input] background, [controllers]): on a PC
    // the game's devices stay the system's, untouched.
    if (!g_background && !g_controllers) return;
    void **tab = *(void ***)dev;
    for (auto &t : g_tab) {
        if (t.tab == tab) return;
        if (t.tab) continue;
        DWORD old = 0;
        if (!VirtualProtect(&tab[9], 5 * sizeof(void *), PAGE_READWRITE, &old)) {
            say("a device's table cannot be written (%lu) - no background reading, no mouse from the controllers",
                GetLastError());
            return;
        }
        t.coop = (SetCoop)tab[13], t.state = (GetState)tab[9], t.data = (GetData)tab[10], t.tab = tab;
        tab[13] = (void *)coopOurs, tab[9] = (void *)stateOurs, tab[10] = (void *)dataOurs;
        VirtualProtect(&tab[9], 5 * sizeof(void *), old, &old);
        return;
    }
}

// The keyboard the game made, kept (with a reference of ours, so it stays valid) for MW4VR_FlushKeys.
static IDirectInputDeviceA *g_keys;
static void keep(REFGUID g, void *dev) {
    if (!dev || g != GUID_SysKeyboard) return;
    IDirectInputDeviceA *d = (IDirectInputDeviceA *)dev; // every version's table begins with this one's
    d->AddRef();
    if (g_keys) g_keys->Release();
    g_keys = d;
    say("the game's keyboard device is known");
}

// d3d11.dll (MW4VR) calls this when its keys' page closes: what was typed while the game waited is thrown
// away, so the game does not act on it afterwards. -> how many key events, -1 none thrown away
extern "C" int WINAPI MW4VR_FlushKeys(void) {
    if (!g_keys) return -1;
    DWORD n = INFINITE;
    HRESULT hr = g_keys->GetDeviceData(sizeof(DIDEVICEOBJECTDATA), 0, &n, 0);
    return SUCCEEDED(hr) ? (int)n : -1; // (a keyboard read without a buffer: nothing to throw away)
}

// ---- a joystick made of a headset's hand controllers ([input] controller_stick=1; 0 as it comes) ----
// The game knows a joystick by DirectInput alone. This one has the four axes it has names for - X, Y, Z (its throttle)
// and Rz (its rudder) - and stands where d3d11.dll (pad.cpp) puts them. The system's DirectInput knows nothing of it.
// Its eight buttons are the ones the pilot's keys in the game call joystick buttons 1 to 8.
static const GUID g_stickId = {0x6d773476, 0x7273, 0x7469, {0x63, 0x6b, 0x4d, 0x57, 0x34, 0x56, 0x52, 0x01}};
static volatile LONG g_stick[4]; // X, Y, Z, Rz: -1000 to 1000
extern "C" void WINAPI MW4VR_StickFeed(long x, long y, long z, long rz) {
    const long v[4] = {x, y, z, rz};
    for (int i = 0; i < 4; ++i) InterlockedExchange(&g_stick[i], v[i] < -1000 ? -1000 : v[i] > 1000 ? 1000 : v[i]);
}
static volatile LONG g_stickButtons; // bit 0: button 1
extern "C" void WINAPI MW4VR_StickButtons(unsigned held) { InterlockedExchange(&g_stickButtons, (LONG)(held & 0xff)); }
static void stickInfo(DIDEVICEINSTANCEA *d) {
    const DWORD size = d->dwSize;
    memset(d, 0, size);
    d->dwSize = size;
    d->guidInstance = d->guidProduct = g_stickId;
    d->dwDevType = DIDEVTYPE_JOYSTICK | (DIDEVTYPEJOYSTICK_FLIGHTSTICK << 8);
    lstrcpyA(d->tszInstanceName, "MW4VR controllers");
    lstrcpyA(d->tszProductName, "MW4VR controllers");
}
struct Stick : IDirectInputDevice7A {
    LONG refs = 1;
    STDMETHOD(QueryInterface)(REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        if (iid == IID_IUnknown || iid == IID_IDirectInputDeviceA || iid == IID_IDirectInputDevice2A ||
            iid == IID_IDirectInputDevice7A) {
            *out = this;
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return InterlockedIncrement(&refs); }
    STDMETHOD_(ULONG, Release)() override {
        const LONG n = InterlockedDecrement(&refs);
        if (!n) delete this;
        return n;
    }
    STDMETHOD(GetCapabilities)(DIDEVCAPS *c) override {
        if (!c) return E_POINTER;
        const DWORD size = c->dwSize;
        if (size < sizeof(DIDEVCAPS_DX3) || size > sizeof(DIDEVCAPS)) return DIERR_INVALIDPARAM;
        memset(c, 0, size);
        c->dwSize = size;
        c->dwFlags = DIDC_ATTACHED;
        c->dwDevType = DIDEVTYPE_JOYSTICK | (DIDEVTYPEJOYSTICK_FLIGHTSTICK << 8);
        c->dwAxes = 4, c->dwButtons = 8;
        return DI_OK;
    }
    STDMETHOD(EnumObjects)(LPDIENUMDEVICEOBJECTSCALLBACKA, void *, DWORD) override { return DI_OK; }
    STDMETHOD(GetProperty)(REFGUID, DIPROPHEADER *) override { return DIERR_UNSUPPORTED; }
    STDMETHOD(SetProperty)(REFGUID, const DIPROPHEADER *h) override {
        if (!h) return DIERR_INVALIDPARAM;
        if (h->dwHow != DIPH_BYOFFSET) return DI_OK;
        // (the game asks for a range this way and knows by the answer which axes there are)
        const DWORD o = h->dwObj;
        return o == DIJOFS_X || o == DIJOFS_Y || o == DIJOFS_Z || o == DIJOFS_RZ ? DI_OK : DIERR_OBJECTNOTFOUND;
    }
    STDMETHOD(Acquire)() override { return DI_OK; }
    STDMETHOD(Unacquire)() override { return DI_OK; }
    STDMETHOD(GetDeviceState)(DWORD cb, void *data) override {
        if (!data || cb < sizeof(DIJOYSTATE)) return DIERR_INVALIDPARAM;
        memset(data, 0, cb);
        DIJOYSTATE *j = (DIJOYSTATE *)data;
        j->lX = g_stick[0], j->lY = g_stick[1], j->lZ = g_stick[2], j->lRz = g_stick[3];
        for (DWORD &p : j->rgdwPOV) p = (DWORD)-1;
        const LONG held = g_stickButtons;
        for (int i = 0; i < 8; ++i) j->rgbButtons[i] = held & (1 << i) ? 0x80 : 0;
        static int saidHeld;
        if (held && saidHeld++ < 3) say("a button of the controllers' joystick is held as the game reads it: %lx", held);
        static int said;
        if (said++ < 1) say("the game reads the controllers' joystick");
        return DI_OK;
    }
    STDMETHOD(GetDeviceData)(DWORD, DIDEVICEOBJECTDATA *, DWORD *n, DWORD) override {
        if (n) *n = 0;
        return DI_OK;
    }
    STDMETHOD(SetDataFormat)(const DIDATAFORMAT *) override { return DI_OK; }
    STDMETHOD(SetEventNotification)(HANDLE) override { return DI_OK; }
    STDMETHOD(SetCooperativeLevel)(HWND, DWORD) override { return DI_OK; }
    STDMETHOD(GetObjectInfo)(DIDEVICEOBJECTINSTANCEA *, DWORD, DWORD) override { return DIERR_OBJECTNOTFOUND; }
    STDMETHOD(GetDeviceInfo)(DIDEVICEINSTANCEA *d) override {
        if (!d || d->dwSize < sizeof(DIDEVICEINSTANCE_DX3A) || d->dwSize > sizeof(DIDEVICEINSTANCEA))
            return DIERR_INVALIDPARAM;
        stickInfo(d);
        return DI_OK;
    }
    STDMETHOD(RunControlPanel)(HWND, DWORD) override { return DI_OK; }
    STDMETHOD(Initialize)(HINSTANCE, DWORD, REFGUID) override { return DI_OK; }
    STDMETHOD(CreateEffect)(REFGUID, const DIEFFECT *, IDirectInputEffect **, IUnknown *) override {
        return DIERR_UNSUPPORTED;
    }
    STDMETHOD(EnumEffects)(LPDIENUMEFFECTSCALLBACKA, void *, DWORD) override { return DI_OK; }
    STDMETHOD(GetEffectInfo)(DIEFFECTINFOA *, REFGUID) override { return DIERR_UNSUPPORTED; }
    STDMETHOD(GetForceFeedbackState)(DWORD *) override { return DIERR_UNSUPPORTED; }
    STDMETHOD(SendForceFeedbackCommand)(DWORD) override { return DIERR_UNSUPPORTED; }
    STDMETHOD(EnumCreatedEffectObjects)(LPDIENUMCREATEDEFFECTOBJECTSCALLBACK, void *, DWORD) override { return DI_OK; }
    STDMETHOD(Escape)(DIEFFESCAPE *) override { return DIERR_UNSUPPORTED; }
    STDMETHOD(Poll)() override { return DI_OK; }
    STDMETHOD(SendDeviceData)(DWORD, const DIDEVICEOBJECTDATA *, DWORD *, DWORD) override { return DIERR_UNSUPPORTED; }
    STDMETHOD(EnumEffectsInFile)(LPCSTR, LPDIENUMEFFECTSINFILECALLBACK, void *, DWORD) override {
        return DIERR_UNSUPPORTED;
    }
    STDMETHOD(WriteEffectToFile)(LPCSTR, DWORD, DIFILEEFFECT *, DWORD) override { return DIERR_UNSUPPORTED; }
};

struct Input : IDirectInput7A {
    IDirectInput7A *r;
    LONG refs;
    explicit Input(IDirectInput7A *real) : r(real), refs(1) {}

    STDMETHOD(QueryInterface)(REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        // the three versions' tables begin alike, so this object answers for all of them
        if (iid == IID_IUnknown || iid == IID_IDirectInputA || iid == IID_IDirectInput2A || iid == IID_IDirectInput7A) {
            *out = this;
            AddRef();
            return S_OK;
        }
        return r->QueryInterface(iid, out);
    }
    STDMETHOD_(ULONG, AddRef)() override { return InterlockedIncrement(&refs); }
    STDMETHOD_(ULONG, Release)() override {
        LONG n = InterlockedDecrement(&refs);
        if (!n) {
            r->Release();
            delete this;
        }
        return n;
    }
    STDMETHOD(CreateDevice)(REFGUID g, IDirectInputDeviceA **dev, IUnknown *outer) override {
        if (g_stickOn && g == g_stickId && dev) {
            *dev = new Stick;
            return DI_OK;
        }
        HRESULT hr = r->CreateDevice(g, dev, outer);
        if (SUCCEEDED(hr) && dev && !outer) keep(g, *dev);
        if (SUCCEEDED(hr) && dev && !outer) ours(g, *dev);
        return hr;
    }
    STDMETHOD(EnumDevices)(DWORD type, LPDIENUMDEVICESCALLBACKA cb, void *ref, DWORD flags) override {
        say("the game lists devices: type %lu, flags %08lx", type, flags);
        if (!cb) return DIERR_INVALIDPARAM;
        Each e = {cb, ref, false, 0};
        if (type == DIDEVTYPE_DEVICE) return DI_OK; // the class that damages the heap: none
        if (type != 0) return r->EnumDevices(type, each, &e, flags);
        static const DWORD safe[3] = {DIDEVTYPE_MOUSE, DIDEVTYPE_KEYBOARD,
                                      DIDEVTYPE_JOYSTICK}; // the order DirectInput lists in
        settings();
        for (int i = 0; i < (g_joysticks ? 3 : 2) && !e.stopped; ++i) {
            HRESULT hr = r->EnumDevices(safe[i], each, &e, flags);
            if (FAILED(hr)) return hr;
        }
        if (g_stickOn && !e.stopped) {
            DIDEVICEINSTANCEA d = {sizeof d};
            stickInfo(&d);
            each(&d, &e);
        }
        return DI_OK;
    }
    STDMETHOD(GetDeviceStatus)(REFGUID g) override { return r->GetDeviceStatus(g); }
    STDMETHOD(RunControlPanel)(HWND w, DWORD flags) override { return r->RunControlPanel(w, flags); }
    STDMETHOD(Initialize)(HINSTANCE inst, DWORD version) override { return r->Initialize(inst, version); }
    STDMETHOD(FindDevice)(REFGUID cls, LPCSTR name, GUID *instance) override {
        return r->FindDevice(cls, name, instance);
    }
    STDMETHOD(CreateDeviceEx)(REFGUID g, REFIID iid, void **dev, IUnknown *outer) override {
        if (g_stickOn && g == g_stickId && dev) {
            Stick *s = new Stick;
            const HRESULT hr = s->QueryInterface(iid, dev);
            s->Release();
            say("the game opens the controllers' joystick: %08lx", hr);
            return hr;
        }
        HRESULT hr = r->CreateDeviceEx(g, iid, dev, outer);
        if (SUCCEEDED(hr) && dev && !outer &&
            (iid == IID_IDirectInputDeviceA || iid == IID_IDirectInputDevice2A || iid == IID_IDirectInputDevice7A))
            keep(g, *dev);
        if (SUCCEEDED(hr) && dev && !outer) ours(g, *dev);
        return hr;
    }
};

extern "C" HRESULT WINAPI MW4VR_DirectInputCreateEx(HINSTANCE inst, DWORD version, REFIID iid, void **out,
                                                    IUnknown *outer) {
    typedef HRESULT(WINAPI * Fn)(HINSTANCE, DWORD, REFIID, void **, IUnknown *);
    Fn fn = (Fn)real("DirectInputCreateEx");
    if (!fn) return DIERR_GENERIC;
    bool ours = !outer && out && (iid == IID_IDirectInputA || iid == IID_IDirectInput2A || iid == IID_IDirectInput7A);
    if (!ours) {
        say("DirectInputCreateEx version %lx with another interface: passed on as it is", version);
        return fn(inst, version, iid, out, outer);
    }
    IDirectInput7A *r = 0;
    HRESULT hr = fn(inst, version, IID_IDirectInput7A, (void **)&r, 0);
    say("DirectInputCreateEx version %lx: %08lx", version, hr);
    if (FAILED(hr)) return hr;
    *out = new Input(r);
    return hr;
}

// the older ways in: passed on (the game does not use them)
extern "C" HRESULT WINAPI MW4VR_DirectInputCreateA(HINSTANCE inst, DWORD version, IDirectInputA **out,
                                                   IUnknown *outer) {
    typedef HRESULT(WINAPI * Fn)(HINSTANCE, DWORD, IDirectInputA **, IUnknown *);
    Fn fn = (Fn)real("DirectInputCreateA");
    say("DirectInputCreateA version %lx: passed on as it is", version);
    return fn ? fn(inst, version, out, outer) : DIERR_GENERIC;
}

extern "C" HRESULT WINAPI MW4VR_DirectInputCreateW(HINSTANCE inst, DWORD version, IDirectInputW **out,
                                                   IUnknown *outer) {
    typedef HRESULT(WINAPI * Fn)(HINSTANCE, DWORD, IDirectInputW **, IUnknown *);
    Fn fn = (Fn)real("DirectInputCreateW");
    say("DirectInputCreateW version %lx: passed on as it is", version);
    return fn ? fn(inst, version, out, outer) : DIERR_GENERIC;
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD why, void *) {
    if (why == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        DWORD n = GetModuleFileNameA(self, g_log, sizeof g_log);
        char *slash = n && n < sizeof g_log ? strrchr(g_log, '\\') : 0;
        if (slash && slash - g_log + 20 < (int)sizeof g_log)
            lstrcpyA(slash + 1, "mw4vr_dinput.log");
        else
            g_log[0] = 0;
        // mw4vr.ini lies beside it
        lstrcpyA(g_ini, g_log);
        char *s2 = strrchr(g_ini, '\\');
        if (s2 && g_log[0])
            lstrcpyA(s2 + 1, "mw4vr.ini");
        else
            g_ini[0] = 0;
    }
    return TRUE;
}
