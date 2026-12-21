// ---------------------------------------------------------------------------------------------
// The sound decoders kept at hand ([vr] acm_cache=1; off as the mod comes).
//
// The game's sounds are packed (ADPCM, MP3). When one is played for the first time the system's audio compression
// manager asks every decoder it knows whether it can read it: each is opened, asked and closed again. In Wine
// opening one means: look for a library by the decoder's alias ("msacm.msadpcm" - no such file exists) in the
// game's folder, the system's and every folder of PATH, then load the decoder's real file, and unload it after.
// On a headset on its own (the game in Wine, its folder on Android's shared storage) that took a quarter of a
// second for every new sound, with the game standing still: each weapon's first shot, 80 to 150 times a mission.
//
// So the system's winmm.dll, which opens the decoders, gets its LoadLibraryW from here: a name that was not found
// once is not looked for again, and a decoder that was loaded once stays loaded. Only names of decoders are
// answered here, everything else goes on as it was.

#include "mod.h"

typedef HMODULE(WINAPI *AcmPFN_LoadLibraryW)(LPCWSTR);
static AcmPFN_LoadLibraryW g_acmReal;
static std::mutex g_acmMx;
static std::unordered_map<std::wstring, HMODULE> g_acmKnown; // by the name asked for, small letters; null: not there
static volatile LONG g_acmAsked, g_acmAnswered;

static bool acmName(const std::wstring &n) {
    return n.compare(0, 6, L"msacm.") == 0 || (n.size() > 4 && n.compare(n.size() - 4, 4, L".acm") == 0);
}

static HMODULE WINAPI acmLoad(LPCWSTR name) {
    if (!name) return g_acmReal(name);
    std::wstring n = name;
    for (wchar_t &ch : n) ch = (wchar_t)towlower(ch);
    if (!acmName(n)) return g_acmReal(name);
    InterlockedIncrement(&g_acmAsked);
    {
        std::lock_guard<std::mutex> lk(g_acmMx);
        auto it = g_acmKnown.find(n);
        if (it != g_acmKnown.end()) {
            InterlockedIncrement(&g_acmAnswered);
            HMODULE m = nullptr;
            // (one more hold on it, as LoadLibraryW takes one: who asked gives it back)
            if (it->second && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)it->second, &m)) return m;
            if (!it->second) {
                SetLastError(ERROR_MOD_NOT_FOUND);
                return nullptr;
            }
        }
    }
    HMODULE m = g_acmReal(name);
    const DWORD error = GetLastError();
    HMODULE held = nullptr;
    // (a hold of our own, never given back: it stays loaded)
    if (m) GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)m, &held);
    if (!m || held) {
        std::lock_guard<std::mutex> lk(g_acmMx);
        g_acmKnown[n] = m;
    }
    SetLastError(error);
    return m;
}

// winmm.dll's own import of LoadLibraryW, changed; how many places
static int acmHook(HMODULE m) {
    int n = 0;
    __try {
        BYTE *base = (BYTE *)m;
        const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
        if (!m || dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
        const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
        const IMAGE_DATA_DIRECTORY &dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (!dir.VirtualAddress || !dir.Size) return 0;
        HMODULE k32 = GetModuleHandleW(L"kernel32.dll"), kb = GetModuleHandleW(L"kernelbase.dll");
        void *real[2] = {(void *)GetProcAddress(k32, "LoadLibraryW"), kb ? (void *)GetProcAddress(kb, "LoadLibraryW") : nullptr};
        for (const IMAGE_IMPORT_DESCRIPTOR *d = (const IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress);
             d->Name && d->FirstThunk; ++d)
            for (void **slot = (void **)(base + d->FirstThunk); *slot; ++slot) {
                if (*slot != real[0] && *slot != real[1]) continue;
                DWORD old = 0;
                if (!VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) continue;
                *slot = (void *)acmLoad;
                VirtualProtect(slot, sizeof *slot, old, &old);
                ++n;
            }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
    return n;
}

// the decoders Wine and Windows have, asked for once in the menus: not even the first sound waits for them then
static DWORD WINAPI acmWarm(void *) {
    static const wchar_t *const names[] = {L"msacm.imaadpcm", L"msacm.msadpcm", L"msacm.msg711",  L"msacm.msgsm610",
                                           L"msacm.l3acm",    L"imaadp32.acm",  L"msadp32.acm",   L"msg711.acm",
                                           L"msgsm32.acm",    L"l3codeca.acm",  L"winemp3.acm"};
    const LONGLONG t0 = perfNow();
    int there = 0;
    for (const wchar_t *n : names) {
        HMODULE m = acmLoad(n);
        if (m) ++there, FreeLibrary(m);
    }
    logf("acm: %d of the sound decoders are loaded and stay so (%.0f ms)", there,
         (double)(perfNow() - t0) * 1000.0 / (double)perfFreq());
    return 0;
}

void acmStart() {
    static int state; // 0: not looked at yet, 1: on, -1: off
    static DWORD told;
    if (!state) {
        state = -1;
        if (!GetPrivateProfileIntW(L"vr", L"acm_cache", 0, (g_dir + L"mw4vr.ini").c_str())) return;
        HMODULE w = GetModuleHandleW(L"winmm.dll");
        g_acmReal = LoadLibraryW;
        const int n = acmHook(w);
        logf("acm: [vr] acm_cache - the sound decoders are kept at hand, winmm.dll asks here in %d places%s", n,
             n > 0 ? "" : " (NOT: its import was not found)");
        if (n <= 0) return;
        state = 1;
        HANDLE t = CreateThread(nullptr, 0, acmWarm, nullptr, 0, nullptr);
        if (t) CloseHandle(t);
        told = GetTickCount();
    }
    if (state == 1 && GetTickCount() - told > 60000) {
        told = GetTickCount();
        static LONG was;
        const LONG asked = g_acmAsked;
        if (asked != was) logf("acm: decoders asked for %ld times so far, %ld answered without a search", asked, (long)g_acmAnswered);
        was = asked;
    }
}
