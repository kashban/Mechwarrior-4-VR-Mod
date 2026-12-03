// ---------------------------------------------------------------------------------------------
// Where a frame's time goes, for the performance tests (tools/e2e/run.ps1 -Perf): a test plan with perf=1 has a
// line written for every frame to mw4vr_perf.csv - the frame's length and the time of its parts, in microseconds
// (QueryPerformanceCounter), and the number of draw calls. Without such a plan nothing is measured.

#include "mod.h"
#include <tlhelp32.h>

bool g_perfOn;
LONGLONG g_perfAcc[PF_N];
volatile LONG g_perfEye = -1;
static FILE *g_perfCsv;
static LONGLONG g_perfLast;
static double g_perfUs = 1.0; // microseconds a tick
static bool g_perfSampling;   // the sampler is asked for

void perfStart(bool sampling) {
    if (g_perfOn) return;
    g_perfSampling = sampling;
    g_perfCsv = _wfsopen((g_dir + L"mw4vr_perf.csv").c_str(), L"w", _SH_DENYNO);
    if (!g_perfCsv) {
        logf("perf: mw4vr_perf.csv cannot be written - no record");
        return;
    }
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    g_perfUs = 1e6 / (double)f.QuadPart;
    fprintf(g_perfCsv, "frame,t,us,eye0,eye1,ours,wait,sys,grab,hook,d3d,map,exec,scwait,screl,endf,draws,seated,outside,menu,api\n");
    g_perfLast = perfNow();
    g_perfOn = true;
    logf("perf: a line for every frame goes to mw4vr_perf.csv");
}

// ---- the sampler: where the render thread's instruction pointer is, about every millisecond ----
// Only when the test plan asks for it (perf=2): the thread is stopped for the moment of each reading, which
// costs time itself. Every five seconds the counts so far are written to
// mw4vr_perf_samples.txt: per module, and for each module the 256-byte stretches of code met most often
// (offsets from the module's base - to be looked up in a disassembly).
static HANDLE g_perfThread; // the render thread (the one that presents)
static std::mutex g_perfSampleMx;
// A sample stands for the time since the one before it, not for one count: the samples are not evenly apart (the
// sampler's own rhythm below; a thread that cannot be stopped at once is sampled when it can).
// With it the top of the thread's stack: where the thread waits in the system (ntdll.dll, win32u.dll), the place
// itself says little - who called tells what is waited for.
enum { PERF_STACK = 512 };
struct PerfSample {
    uint32_t ip, us;
    uint32_t stack[PERF_STACK];
};
static std::vector<PerfSample> g_perfSamples[3]; // by where the frame is: the left eye's pass, the right's, elsewhere
static float g_perfT = -1;

struct PerfMod {
    uintptr_t base, size;
    std::string name;
};
// memory of this process read without a fault where it is gone (a module unloaded since)
static bool perfRead(uintptr_t at, void *out, size_t n) {
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), (const void *)at, out, n, &got) && got == n;
}
// the exported function a place in a module lies in or after ("" where the module tells none), and how far in
static std::string perfExport(const PerfMod &m, uint32_t rva, uint32_t *into) {
    IMAGE_DOS_HEADER dos;
    IMAGE_NT_HEADERS32 nt;
    IMAGE_EXPORT_DIRECTORY ex;
    if (!perfRead(m.base, &dos, sizeof dos) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
        !perfRead(m.base + dos.e_lfanew, &nt, sizeof nt) || nt.Signature != IMAGE_NT_SIGNATURE)
        return "";
    const IMAGE_DATA_DIRECTORY &d = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!d.VirtualAddress || !perfRead(m.base + d.VirtualAddress, &ex, sizeof ex) || ex.NumberOfNames > 20000 ||
        ex.NumberOfFunctions > 20000)
        return "";
    std::vector<uint32_t> fn(ex.NumberOfFunctions), names(ex.NumberOfNames);
    std::vector<uint16_t> ord(ex.NumberOfNames);
    if (fn.empty() || names.empty() || !perfRead(m.base + ex.AddressOfFunctions, fn.data(), fn.size() * 4) ||
        !perfRead(m.base + ex.AddressOfNames, names.data(), names.size() * 4) ||
        !perfRead(m.base + ex.AddressOfNameOrdinals, ord.data(), ord.size() * 2))
        return "";
    uint32_t best = 0;
    int at = -1;
    for (size_t i = 0; i < names.size(); ++i)
        if (ord[i] < fn.size() && fn[ord[i]] <= rva && fn[ord[i]] >= best) best = fn[ord[i]], at = (int)i;
    char name[96] = {};
    // (further than this from an export's beginning the place is some function of the module's own without a
    // name: dxgi.dll's Present came out as "DXGIReportAdapterConfiguration+0xf99")
    if (at < 0 || rva - best > 0x300 || !perfRead(m.base + names[at], name, sizeof name - 1)) return "";
    *into = rva - best;
    return name;
}
// a value from a stack: does it look like the place a call returns to (a call instruction ends just before it)?
static bool perfIsReturn(uintptr_t a) {
    uint8_t b[7];
    if (!perfRead(a - 7, b, 7)) return false;
    return b[2] == 0xE8 ||                                      // call rel32
           (b[5] == 0xFF && (b[6] & 0x38) == 0x10) ||           // call reg / [reg]
           (b[4] == 0xFF && (b[5] & 0xF8) == 0x50) ||           // call [reg + d8]
           (b[1] == 0xFF && (b[2] == 0x15 || (b[2] & 0xF8) == 0x90)) || // call [abs32] / [reg + d32]
           (b[3] == 0xFF && b[4] == 0x54) || (b[0] == 0xFF && b[1] == 0x94); // call [sib + d8 / d32]
}

static void perfDump() {
    typedef PerfMod Mod;
    std::vector<Mod> mods;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snap != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W me = {sizeof me};
        for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me))
            // (two modules are called d3d11.dll: this mod, and the system's)
            mods.push_back({(uintptr_t)me.modBaseAddr, me.modBaseSize,
                            (HMODULE)me.modBaseAddr == g_self ? "MW4VR (this mod)" : narrow(me.szModule)});
        CloseHandle(snap);
    }
    std::vector<PerfSample> s[3];
    {
        std::lock_guard<std::mutex> lk(g_perfSampleMx);
        for (int k = 0; k < 3; ++k) s[k] = g_perfSamples[k];
    }
    FILE *f = _wfsopen((g_dir + L"mw4vr_perf_samples.txt").c_str(), L"w", _SH_DENYNO);
    if (!f) return;
    static const char *where[3] = {"left eye's pass", "right eye's pass", "elsewhere in the frame"};
    for (int k = 0; k < 3; ++k) {
        std::unordered_map<std::string, uint64_t> byMod;
        std::unordered_map<std::string, std::unordered_map<uint32_t, uint64_t>> byPlace;
        uint64_t all = 0, waits = 0;
        for (const PerfSample &sm : s[k]) {
            const uint32_t ip = sm.ip;
            std::string name = "(no module)";
            uint32_t off = ip;
            for (const Mod &m : mods)
                if (ip >= m.base && ip < m.base + m.size) {
                    name = m.name, off = (uint32_t)(ip - m.base);
                    break;
                }
            byMod[name] += sm.us;
            byPlace[name][off >> 8] += sm.us;
            all += sm.us;
            waits += name == "ntdll.dll" || name == "win32u.dll" ? sm.us : 0;
        }
        // Where the thread waits in the system: the call chain from the place itself outwards, by the stack - the
        // exported function where the module names one, else the module and the place in it.
        std::unordered_map<std::string, uint64_t> byChain;
        std::unordered_map<uintptr_t, std::string> label; // (an address is worked out once)
        auto labelOf = [&](uintptr_t a, bool ret) -> const std::string & {
            auto it = label.find(a);
            if (it != label.end()) return it->second;
            std::string l;
            for (const Mod &m : mods)
                if (a >= m.base && a < m.base + m.size) {
                    if (ret && !perfIsReturn(a)) break;
                    uint32_t into = 0;
                    const std::string fn = perfExport(m, (uint32_t)(a - m.base), &into);
                    char t[160];
                    if (!fn.empty())
                        snprintf(t, sizeof t, "%s!%s+0x%x", m.name.c_str(), fn.c_str(), into);
                    else
                        snprintf(t, sizeof t, "%s+0x%06x", m.name.c_str(), (unsigned)(a - m.base));
                    l = t;
                    break;
                }
            return label[a] = l;
        };
        for (const PerfSample &sm : s[k]) {
            const std::string &top = labelOf(sm.ip, false);
            if (top.compare(0, 9, "ntdll.dll") != 0 && top.compare(0, 10, "win32u.dll") != 0) continue;
            std::string chain = top;
            int n = 1;
            for (int i = 0; i < PERF_STACK && n < 14; ++i) {
                if (sm.stack[i] < 0x10000) continue;
                const std::string &l = labelOf(sm.stack[i], true);
                if (l.empty()) continue;
                chain += "\n                <- " + l;
                ++n;
            }
            byChain[chain] += sm.us;
        }
        fprintf(f, "== %s: %u samples, %.1f s (the shares are of the time)\n", where[k], (unsigned)s[k].size(),
                (double)all / 1e6);
        if (!all) all = 1;
        std::vector<std::pair<uint64_t, std::string>> order;
        order.reserve(byMod.size());
        for (auto &m : byMod) order.push_back({m.second, m.first});
        std::sort(order.rbegin(), order.rend());
        for (size_t i = 0; i < order.size() && i < 12; ++i) {
            fprintf(f, "%6.1f %%  %s\n", 100.0 * (double)order[i].first / (double)all, order[i].second.c_str());
            if (i >= 5) continue;
            std::vector<std::pair<uint64_t, uint32_t>> places;
            places.reserve(byPlace[order[i].second].size());
            for (auto &pl : byPlace[order[i].second]) places.push_back({pl.second, pl.first});
            std::sort(places.rbegin(), places.rend());
            for (size_t j = 0; j < places.size() && j < 24; ++j)
                fprintf(f, "            %5.1f %%  +0x%06x\n", 100.0 * (double)places[j].first / (double)all,
                        places[j].second << 8);
        }
        std::vector<std::pair<uint64_t, std::string>> chains;
        chains.reserve(byChain.size());
        for (auto &c : byChain) chains.push_back({c.second, c.first});
        std::sort(chains.rbegin(), chains.rend());
        // (By what the stack holds: a value that looks like a place a call returns to may be an old one - two of
        // the C library's own stood in the chain of a Present once.)
        fprintf(f, "   in the system's waits and calls (ntdll.dll, win32u.dll) %.1f %% of this part; who called, the "
                   "innermost first (read from the stack: an entry may be a stale one):\n",
                100.0 * (double)waits / (double)all);
        for (size_t i = 0; i < chains.size() && i < 10; ++i)
            fprintf(f, "     %5.1f %%  %s\n", 100.0 * (double)chains[i].first / (double)all, chains[i].second.c_str());
    }
    fclose(f);
}

static DWORD WINAPI perfSampler(void *) {
    ULONGLONG lastDump = GetTickCount64();
    // Between two samples a time of its own each, 0.3 to 2.3 ms, by a timer finer than the system's tick: with
    // Sleep(1) the sampler wakes with the system's tick, as a render thread does that has waited for something.
    // (Looked for as the cause when, on mw4hook's interface, a fifth of the samples lay in the left eye and the
    // table told three fifths of the frame for it. It was not: the samples were right, the table was wrong - the
    // camera hook of the mod's own way ran there too and timed the whole camera pass as the left eye's, vr.cpp.)
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, 2 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */,
                                          TIMER_ALL_ACCESS);
    uint32_t seed = 2463534242u;
    LONGLONG last = perfNow(); // when the sample before was taken
    for (;;) {
        seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
        LARGE_INTEGER due;
        due.QuadPart = -(LONGLONG)(3000 + seed % 20000); // (100 ns each, from now)
        if (!timer || !SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE) ||
            WaitForSingleObject(timer, 100) != WAIT_OBJECT_0)
            Sleep(1);
        HANDLE th = g_perfThread;
        // in the mech, in a battle that runs: the test plan's clock is past its first two seconds
        if (th && g_perfT > 2 && g_mechSeated && !g_mechSeat.outside && !g_menuMode) {
            CONTEXT c = {};
            c.ContextFlags = CONTEXT_CONTROL;
            // (on mw4hook's interface api.cpp tells which eye the renderer draws)
            const int eye = g_apiMode ? (int)g_perfEye : g_camPassEye;
            int k = eye == 0 ? 0 : eye == 1 ? 1 : 2;
            if (SuspendThread(th) != (DWORD)-1) {
                BOOL ok = GetThreadContext(th, &c);
                PerfSample sm = {};
                if (ok && !perfRead(c.Esp, sm.stack, sizeof sm.stack)) memset(sm.stack, 0, sizeof sm.stack);
                ResumeThread(th);
                const LONGLONG now = perfNow();
                const double us = (double)(now - last) * g_perfUs;
                last = now;
                if (ok) { // (more than a tenth of a second: not a part of a frame)
                    std::lock_guard<std::mutex> lk(g_perfSampleMx);
                    sm.ip = (uint32_t)c.Eip, sm.us = (uint32_t)(us < 100000 ? us : 0);
                    g_perfSamples[k].push_back(sm);
                }
            }
        } else {
            last = perfNow();
        }
        if (GetTickCount64() - lastDump > 5000) {
            lastDump = GetTickCount64();
            perfDump();
        }
    }
}

void perfFrame(float t) {
    if (!g_perfOn) return;
    g_perfT = t;
    if (g_perfSampling && !g_perfThread) {
        HANDLE th = nullptr;
        if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &th,
                            THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, 0)) {
            g_perfThread = th;
            HANDLE s = CreateThread(nullptr, 0, perfSampler, nullptr, 0, nullptr);
            if (s) CloseHandle(s);
        }
    }
    static LONG lastDraws;
    LONGLONG now = perfNow();
    LONG draws = g_statDrawsImm + g_statDrawsDef, d = draws - lastDraws;
    lastDraws = draws;
    if (d < 0) d = draws; // (the log's statistics were set to zero in between)
    fprintf(g_perfCsv, "%u,%.3f,%.0f", g_frame, t, (double)(now - g_perfLast) * g_perfUs);
    for (LONGLONG &a : g_perfAcc) {
        fprintf(g_perfCsv, ",%.0f", (double)a * g_perfUs);
        a = 0;
    }
    fprintf(g_perfCsv, ",%ld,%d,%d,%d,%d\n", d, g_mechSeated ? 1 : 0, g_mechSeat.outside ? 1 : 0, g_menuMode ? 1 : 0,
            g_apiMode ? 1 : 0);
    g_perfLast = now;
    if ((g_frame & 63) == 0) fflush(g_perfCsv);
}
