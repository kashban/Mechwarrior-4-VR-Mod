// ---------------------------------------------------------------------------------------------
// What costs nothing on Windows and much under Wine on a headset of its own. Each behind a switch that is off as the
// mod comes; without them nothing here is done.
//
// [vr] fast_clock=1: QueryPerformanceCounter is a call into the system there, some microseconds each time, and mw4hook
// asks for the time at every step it measures - two thirds of an eye's pass went into it (sampled, 2026-12-19). The
// game's thread is answered from the processor's own counter instead, set by the real clock every 2 ms (core.h:
// McClock). Other threads, and a counter that does not go evenly, get the real clock.
//
// [vr] quiet_pump=1: the OpenXR runtime empties its thread's message queue in every xrWaitFrame, 2 ms a frame. Its
// window belongs to the game's thread, whose own loop empties the queue as well: the runtime's question goes to the
// system 20 times a second and is answered "nothing there" in between.
//
// [vr] unstick=1: the game froze now and then as a mission loaded - its thread slept for ever on a lock in the Direct3D
// translation that no thread held any more (every thread's place was read, 2026-12-20): a wake-up lost, in two of
// eight loadings. Where the thread has not moved for half a second every thread that sleeps so is woken once for no reason. Who waits on an
// address has to reckon with that (WaitOnAddress, SleepConditionVariableSRW say so), looks again, and sleeps on or goes on.

#include "mod.h"
#include <intrin.h>
#include <tlhelp32.h>

typedef BOOL(WINAPI *FastPFN_Qpc)(LARGE_INTEGER *);
typedef BOOL(WINAPI *FastPFN_Peek)(MSG *, HWND, UINT, UINT, UINT);
static FastPFN_Qpc g_fastQpc;
static FastPFN_Peek g_fastPeek[2]; // A, W
static DWORD g_fastThread;
static McClock g_fastClock;
static LONGLONG g_fastFreq;

static BOOL WINAPI fastQpc(LARGE_INTEGER *out) {
    if (!out || GetCurrentThreadId() != g_fastThread) return g_fastQpc(out);
    long long q;
    if (mcClockRead(g_fastClock, __rdtsc(), g_fastFreq, &q)) {
        out->QuadPart = q;
        return TRUE;
    }
    const unsigned long long before = __rdtsc();
    if (!g_fastQpc(out)) return FALSE;
    const unsigned long long after = __rdtsc();
    McClock &c = g_fastClock;
    // (the thread was put aside in between: the two readings do not belong together, the clock is not set by them)
    if (c.state == 1 && c.pace > 0 && (double)(after - before) * c.pace * 5000 > (double)g_fastFreq) {
        if (out->QuadPart > c.last) c.last = out->QuadPart;
        out->QuadPart = c.last;
        return TRUE;
    }
    out->QuadPart = mcClockSet(c, after, out->QuadPart, g_fastFreq);
    static bool told;
    if (c.state < 0 && !told) told = true, logf("fast: the processor's counter does not go evenly - the real clock is asked again");
    return TRUE;
}

static BOOL fastPeek(int w, MSG *m, HWND h, UINT a, UINT b, UINT how) {
    static DWORD last;
    static bool more; // the queue was not empty: it is emptied first
    const DWORD now = GetTickCount();
    if (GetCurrentThreadId() == g_fastThread) {
        if (!more && now - last < 50) return FALSE;
        last = now;
        return more = g_fastPeek[w](m, h, a, b, how) != FALSE;
    }
    return g_fastPeek[w](m, h, a, b, how);
}
static BOOL WINAPI fastPeekA(MSG *m, HWND h, UINT a, UINT b, UINT how) { return fastPeek(0, m, h, a, b, how); }
static BOOL WINAPI fastPeekW(MSG *m, HWND h, UINT a, UINT b, UINT how) { return fastPeek(1, m, h, a, b, how); }

// a module's import slots that hold one of `real` get `ours`; how many (-1: the module cannot be read)
static int fastSlots(HMODULE m, void *const *real, int nReal, void *ours) {
    int n = 0;
    __try {
        BYTE *base = (BYTE *)m;
        const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
        if (!m || dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
        const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
        const IMAGE_DATA_DIRECTORY &dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (!dir.VirtualAddress || !dir.Size) return 0;
        for (const IMAGE_IMPORT_DESCRIPTOR *d = (const IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress);
             d->Name && d->FirstThunk; ++d)
            for (void **slot = (void **)(base + d->FirstThunk); *slot; ++slot) {
                bool hit = false;
                for (int i = 0; i < nReal; ++i) hit = hit || (real[i] && *slot == real[i]);
                DWORD old = 0;
                if (!hit || !VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) continue;
                *slot = ours;
                VirtualProtect(slot, sizeof *slot, old, &old);
                ++n;
            }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
    return n;
}

static volatile LONG g_fastFrames;
static HANDLE g_fastMain; // the game's thread
static DWORD WINAPI fastUnstick(void *) {
    typedef LONG(NTAPI * Alert)(HANDLE);
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    const Alert alert = nt ? (Alert)GetProcAddress(nt, "NtAlertThreadByThreadId") : nullptr;
    logf("fast: [vr] unstick - a game's thread that sleeps too long is woken%s", alert ? "" : " NOT: the system has no such call");
    if (!alert) return 0;
    LONG frames = -1;
    DWORD ip = 0, sp = 0, since = GetTickCount();
    int woken = 0;
    std::vector<uint32_t> stack(2048);
    for (;;) {
        Sleep(200);
        if (g_fastFrames != frames) {
            frames = g_fastFrames, ip = sp = 0, since = GetTickCount(), woken = 0;
            continue;
        }
        CONTEXT c = {};
        c.ContextFlags = CONTEXT_CONTROL;
        if (SuspendThread(g_fastMain) == (DWORD)-1) continue;
        const BOOL ok = GetThreadContext(g_fastMain, &c);
        size_t have = 0;
        SIZE_T got = 0;
        while (ok && have < stack.size() &&
               ReadProcessMemory(GetCurrentProcess(), (const void *)(uintptr_t)(c.Esp + 4 * have), stack.data() + have, 1024, &got) && got == 1024)
            have += 256;
        ResumeThread(g_fastMain);
        if (!ok) continue;
        if (c.Eip != ip || c.Esp != sp) {
            if (woken) logf("fast: the game's thread goes on after %d wake-up(s)", woken);
            ip = c.Eip, sp = c.Esp, since = GetTickCount(), woken = 0;
            continue;
        }
        if (GetTickCount() - since < 500u + 1000u * woken) continue;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap == INVALID_HANDLE_VALUE) continue;
        int n = 0;
        THREADENTRY32 te = {sizeof te};
        for (BOOL more = Thread32First(snap, &te); more; more = Thread32Next(snap, &te))
            if (te.th32OwnerProcessID == GetCurrentProcessId() && te.th32ThreadID != GetCurrentThreadId())
                alert((HANDLE)(ULONG_PTR)te.th32ThreadID), ++n;
        CloseHandle(snap);
        static int told;
        if (!woken && told++ < 12)
            perfWhere(c.Eip, std::vector<uint32_t>(stack.begin(), stack.begin() + (ptrdiff_t)have), g_fastThread);
        if (++woken <= 3) logf("fast: frame %u: the game's thread has not moved for %lu ms - %d threads woken", g_frame, GetTickCount() - since, n);
    }
}

void fastFrame() {
    static int clock = -1, pump = -1;
    ++g_fastFrames;
    if (clock < 0) {
        const std::wstring ini = g_dir + L"mw4vr.ini";
        clock = GetPrivateProfileIntW(L"vr", L"fast_clock", 0, ini.c_str()) != 0;
        pump = GetPrivateProfileIntW(L"vr", L"quiet_pump", 0, ini.c_str()) != 0;
        g_fastThread = GetCurrentThreadId(); // (the game's: it presents)
        if (GetPrivateProfileIntW(L"vr", L"unstick", 0, ini.c_str()) &&
            DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_fastMain,
                            THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, 0)) {
            HANDLE t = CreateThread(nullptr, 0, fastUnstick, nullptr, 0, nullptr);
            if (t) CloseHandle(t);
        }
        if (clock) {
            HMODULE k32 = GetModuleHandleW(L"kernel32.dll"), kb = GetModuleHandleW(L"kernelbase.dll"),
                    nt = GetModuleHandleW(L"ntdll.dll");
            void *real[3] = {k32 ? (void *)GetProcAddress(k32, "QueryPerformanceCounter") : nullptr,
                             kb ? (void *)GetProcAddress(kb, "QueryPerformanceCounter") : nullptr,
                             nt ? (void *)GetProcAddress(nt, "RtlQueryPerformanceCounter") : nullptr};
            g_fastQpc = (FastPFN_Qpc)real[0];
            g_fastFreq = perfFreq();
            int hook = 0, own = 0;
            if (g_fastQpc && g_fastFreq > 0) {
                hook = fastSlots(GetModuleHandleW(L"mw4hook.dll"), real, 3, (void *)fastQpc);
                own = fastSlots(g_self, real, 3, (void *)fastQpc);
            }
            logf("fast: [vr] fast_clock - the time comes from the processor's counter, for mw4hook in %d places, for this mod "
                 "in %d%s", hook, own, hook > 0 ? "" : " (NOT for mw4hook: its import was not found)");
        }
    }
    if (pump == 1) {
        HMODULE rt = GetModuleHandleW(L"openxr_wxr32.dll"), u = GetModuleHandleW(L"user32.dll");
        if (rt && u) { // (the runtime is loaded with the first frame for the headset)
            pump = 2;
            void *a = (void *)GetProcAddress(u, "PeekMessageA"), *w = (void *)GetProcAddress(u, "PeekMessageW");
            g_fastPeek[0] = (FastPFN_Peek)a, g_fastPeek[1] = (FastPFN_Peek)w;
            const int n = fastSlots(rt, &a, 1, (void *)fastPeekA) + fastSlots(rt, &w, 1, (void *)fastPeekW);
            logf("fast: [vr] quiet_pump - the runtime looks for messages 20 times a second (%d places)%s", n,
                 n > 0 ? "" : " - NOT: its import was not found");
        }
    }
    static bool told;
    if (clock == 1 && !told && g_fastClock.state < 0) {
        told = true;
        logf("fast: frame %u: the processor's counter does not go evenly - the real clock is asked again", g_frame);
    }
}

// ---- the files asked for while the game runs: the settings' ([vr] ini_watch), a picture's wish ([vr] shot_file) ----
// On a headset's shared storage each such question takes 10 ms and more. They are asked by a thread of their own.
static volatile LONG g_fileIni, g_fileShot;
static DWORD WINAPI fileWatch(void *what) {
    const bool ini = ((UINT_PTR)what & 1) != 0, shot = ((UINT_PTR)what & 2) != 0;
    FILETIME was[2] = {};
    const wchar_t *const name[2] = {L"mw4vr.ini", L"mw4vr_mechs.ini"};
    for (;;) {
        for (int i = 0; ini && i < 2; ++i) {
            WIN32_FILE_ATTRIBUTE_DATA a = {};
            if (!GetFileAttributesExW((g_dir + name[i]).c_str(), GetFileExInfoStandard, &a)) continue;
            if (CompareFileTime(&a.ftLastWriteTime, &was[i]) == 0) continue;
            was[i] = a.ftLastWriteTime;
            InterlockedExchange(&g_fileIni, 1);
        }
        if (shot && DeleteFileW((g_dir + L"mw4vr_shot.now").c_str())) InterlockedExchange(&g_fileShot, 1);
        Sleep(1000);
    }
}
static void fileStart() {
    static bool done;
    if (done) return;
    done = true;
    const std::wstring ini = g_dir + L"mw4vr.ini";
    const UINT_PTR what = (GetPrivateProfileIntW(L"vr", L"ini_watch", 0, ini.c_str()) ? 1 : 0) |
                          (GetPrivateProfileIntW(L"vr", L"shot_file", 0, ini.c_str()) ? 2 : 0);
    HANDLE t = what ? CreateThread(nullptr, 0, fileWatch, (void *)what, 0, nullptr) : nullptr;
    if (t) CloseHandle(t);
}
bool fileIniChanged() {
    fileStart();
    return InterlockedExchange(&g_fileIni, 0) != 0;
}
bool fileShotWanted() {
    fileStart();
    return InterlockedExchange(&g_fileShot, 0) != 0;
}
