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
static bool g_perfRounds;     // ([vr] perf=3) ... without a plan: see perfSampler

void perfStart(bool sampling) {
    g_perfSampling = g_perfSampling || sampling;
    if (g_perfOn) return;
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

static void perfDump(const wchar_t *to) {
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
    FILE *f = _wfsopen((g_dir + to).c_str(), L"w", _SH_DENYNO);
    if (!f) return;
    fprintf(f, "until frame %u\n", g_frame);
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
        // what was being called as the sample was taken, whoever it had called in turn: each place once a sample
        std::unordered_map<std::string, uint64_t> onStack;
        for (const PerfSample &sm : s[k]) {
            if (!g_perfRounds) break;
            std::vector<const std::string *> seen;
            for (uint32_t v : sm.stack) {
                if (v < 0x10000) continue;
                const std::string &l = labelOf(v, true);
                if (l.empty() || std::find(seen.begin(), seen.end(), &l) != seen.end()) continue;
                seen.push_back(&l);
                onStack[l] += sm.us;
            }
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
        std::vector<std::pair<uint64_t, std::string>> calls;
        calls.reserve(onStack.size());
        for (auto &o : onStack) calls.push_back({o.second, o.first});
        std::sort(calls.rbegin(), calls.rend());
        if (!calls.empty()) fprintf(f, "   the calls on the stack (the place each returns to; with all they called):\n");
        for (size_t i = 0; i < calls.size() && i < 90; ++i)
            fprintf(f, "     %5.1f %%  %s\n", 100.0 * (double)calls[i].first / (double)all, calls[i].second.c_str());
    }
    fclose(f);
}

// In rounds ([vr] perf=3, for a headset on its own, where no plan drives the game and memory is short): a sample every
// 4 ms or so, and every 20 seconds of battle a file of its own, mw4vr_perf_samples_<0..29>.txt, beginning anew.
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
        due.QuadPart = -(LONGLONG)((g_perfRounds ? 30000 : 3000) + seed % 20000); // (100 ns each, from now)
        if (!timer || !SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE) ||
            WaitForSingleObject(timer, 100) != WAIT_OBJECT_0)
            Sleep(1);
        HANDLE th = g_perfThread;
        // in the mech, in a battle that runs: the test plan's clock is past its first two seconds
        if (th && (g_perfRounds || g_perfT > 2) && g_mechSeated && !g_mechSeat.outside && !g_menuMode) {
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
        if (g_perfRounds) {
            static unsigned round;
            size_t n = 0;
            for (auto &g : g_perfSamples) n += g.size(); // (written by this thread alone)
            if (n < 4500) continue;
            wchar_t name[64];
            swprintf_s(name, L"mw4vr_perf_samples_%u.txt", round++ % 30);
            perfDump(name);
            std::lock_guard<std::mutex> lk(g_perfSampleMx);
            for (auto &g : g_perfSamples) g.clear();
        } else if (GetTickCount64() - lastDump > 5000) {
            lastDump = GetTickCount64();
            perfDump(L"mw4vr_perf_samples.txt");
        }
    }
}

// ---- jerks ([vr] jerk_log=1, with perf=1): what the render thread does in a frame that stands still ----
// A second thread looks at the frame's age. In a battle's frame older than 130 ms the render thread is stopped for
// the moment of a reading (as the sampler does), once more at 220 ms; then the log tells the place, who called, and
// the texts that the stack points to - a file's path among them, where it is a file that is waited for.
static bool jerkText(uintptr_t at, std::string &out) {
    unsigned char b[200];
    if (at < 0x10000 || !perfRead(at, b, sizeof b)) return false;
    out.clear();
    const int step = b[0] && !b[1] ? 2 : 1; // (two bytes a letter, or one)
    for (int i = 0; i + step <= (int)sizeof b && b[i]; i += step) {
        if (b[i] < 0x20 || b[i] > 0x7E || (step == 2 && b[i + 1])) return false;
        out += (char)b[i];
    }
    return out.size() >= 5 && (out.find('\\') != std::string::npos || out.find('/') != std::string::npos ||
                               out.find('.') != std::string::npos);
}
static void jerkTell(unsigned frame, int age, uint32_t ip, const std::vector<uint32_t> &stack, DWORD thread = 0) {
    std::vector<PerfMod> mods;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snap != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W me = {sizeof me};
        for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me))
            mods.push_back({(uintptr_t)me.modBaseAddr, me.modBaseSize,
                            (HMODULE)me.modBaseAddr == g_self ? "MW4VR (this mod)" : narrow(me.szModule)});
        CloseHandle(snap);
    }
    auto label = [&](uintptr_t a, bool ret) -> std::string {
        for (const PerfMod &m : mods)
            if (a >= m.base && a < m.base + m.size) {
                if (ret && !perfIsReturn(a)) return "";
                uint32_t into = 0;
                const std::string fn = perfExport(m, (uint32_t)(a - m.base), &into);
                char t[200];
                if (!fn.empty())
                    snprintf(t, sizeof t, "%s!%s+0x%x", m.name.c_str(), fn.c_str(), into);
                else
                    snprintf(t, sizeof t, "%s+0x%06x", m.name.c_str(), (unsigned)(a - m.base));
                return t;
            }
        return "";
    };
    std::string chain = label(ip, false), texts, last, text;
    int n = 0, nt = 0;
    for (uint32_t v : stack) {
        if (v < 0x10000) continue;
        if (n < 22) {
            const std::string l = label(v, true);
            if (!l.empty() && l != last) chain += " <- " + l, last = l, ++n;
        }
        if (nt < 8 && jerkText(v, text) && texts.find(text) == std::string::npos) texts += " '" + text + "'", ++nt;
    }
    if (thread) logf("jerk: %s frame %u - thread %lu: %s", age < 0 ? "woken at" : "frozen at", frame, thread, chain.substr(0, 1500).c_str());
    else logf("jerk: frame %u stands still for %d ms: %s", frame, age, chain.substr(0, 1500).c_str());
    if (nt) logf("jerk:   texts on the stack:%s", texts.substr(0, 1200).c_str());
}
// Nothing came for 15 seconds, wherever the game is (a mission loading takes a few between two pictures): where each of
// its threads stands - one of them has what the others wait for.
static void jerkFrozen(unsigned frame, int age) {
    std::vector<DWORD> ids;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 te = {sizeof te};
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te))
        if (te.th32OwnerProcessID == GetCurrentProcessId() && te.th32ThreadID != GetCurrentThreadId()) ids.push_back(te.th32ThreadID);
    CloseHandle(snap);
    logf("jerk: frame %u has stood for %d ms - the game is frozen or loads; its %u threads (the game's own: %lu)", frame, age,
         (unsigned)ids.size(), GetThreadId(g_perfThread));
    std::vector<uint32_t> stack(2048);
    for (DWORD id : ids) {
        HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, id);
        if (!t) continue;
        CONTEXT c = {};
        c.ContextFlags = CONTEXT_CONTROL;
        size_t have = 0;
        bool ok = false;
        if (SuspendThread(t) != (DWORD)-1) { // (nothing that takes a lock until it runs again)
            ok = GetThreadContext(t, &c) != FALSE;
            while (ok && have < stack.size() && perfRead(c.Esp + 4 * have, stack.data() + have, 1024)) have += 256;
            ResumeThread(t);
        }
        CloseHandle(t);
        if (ok) jerkTell(frame, age, (uint32_t)c.Eip, std::vector<uint32_t>(stack.begin(), stack.begin() + (ptrdiff_t)have), id);
    }
}
void perfWhere(unsigned ip, const std::vector<uint32_t> &stack, DWORD thread) { jerkTell(g_frame, -1, ip, stack, thread); }

static DWORD WINAPI jerkWatch(void *) {
    enum { WORDS = 4096 };
    std::vector<uint32_t> stack(WORDS);
    unsigned frame = ~0u, told = 0;
    int readings = 0;
    while (told < 300) {
        Sleep(15);
        const unsigned now = g_frame;
        if (now != frame) {
            frame = now, readings = 0;
            continue;
        }
        const LONGLONG since = g_perfLast;
        const int age = (int)((double)(perfNow() - since) * g_perfUs / 1000);
        static unsigned frozen = ~0u;
        if (age > 15000 && frozen != frame) frozen = frame, jerkFrozen(frame, age);
        if (!g_mechSeated || g_menuMode || readings > 1 || age < (readings ? 220 : 130) || age > 5000) continue;
        ++readings;
        CONTEXT c = {};
        c.ContextFlags = CONTEXT_CONTROL;
        if (SuspendThread(g_perfThread) == (DWORD)-1) continue;
        const BOOL ok = GetThreadContext(g_perfThread, &c);
        size_t have = 0;
        // (near the stack's upper end less can be read: by pages)
        while (ok && have < WORDS && perfRead(c.Esp + 4 * have, stack.data() + have, 1024)) have += 256;
        ResumeThread(g_perfThread);
        if (!ok || g_frame != frame) continue;
        ++told;
        jerkTell(frame, age, (uint32_t)c.Eip, std::vector<uint32_t>(stack.begin(), stack.begin() + (ptrdiff_t)have));
    }
    return 0;
}

// ---- the graphics card's time by parts of the frame ([vr] gpu_log) ----
// Timestamps at the marks; a frame's are read when it comes round again, eight frames later. The time between the last
// mark of a frame and the first of the next is booked too: what other programs do on the card shows there.
enum { GPU_FRAMES = 8, GPU_MARKS = 40, GPU_PARTS = 40 };
struct GpuFrame {
    ID3D11Query *dis, *at[GPU_MARKS];
    const char *part[GPU_MARKS];
    int n;
    bool open, used;
};
static GpuFrame g_gpuF[GPU_FRAMES];
static unsigned g_gpuN;
static int g_gpuOn = -1; // -1: not asked yet
static struct {
    const char *part;
    double ms;
} g_gpuPart[GPU_PARTS];
static UINT64 g_gpuLast; // the last mark of the frame read before; 0: not known
static unsigned g_gpuRead, g_gpuLost;

static bool gpuMake() {
    for (GpuFrame &f : g_gpuF) {
        D3D11_QUERY_DESC d = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0}, t = {D3D11_QUERY_TIMESTAMP, 0};
        bool ok = SUCCEEDED(g_dev->CreateQuery(&d, &f.dis));
        for (ID3D11Query *&q : f.at) ok = ok && SUCCEEDED(g_dev->CreateQuery(&t, &q));
        if (!ok) return false;
    }
    return true;
}
static void gpuBook(const char *part, double ms) {
    for (auto &p : g_gpuPart) {
        if (p.part && strcmp(p.part, part) != 0) continue;
        p.part = part, p.ms += ms;
        return;
    }
}
static void gpuTake(ID3D11DeviceContext *c, GpuFrame &f) {
    f.used = false;
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj;
    UINT64 at[GPU_MARKS];
    bool ok = c->GetData(f.dis, &dj, sizeof dj, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && !dj.Disjoint && dj.Frequency;
    for (int i = 0; ok && i < f.n; ++i) ok = c->GetData(f.at[i], &at[i], sizeof at[i], D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK;
    if (!ok || !f.n) {
        g_gpuLast = 0, ++g_gpuLost;
        return;
    }
    if (g_gpuLast) { // (a whole round, from the last mark to the last mark)
        UINT64 was = g_gpuLast;
        for (int i = 0; i < f.n; ++i) {
            if (at[i] > was) gpuBook(f.part[i], (double)(at[i] - was) * 1000 / (double)dj.Frequency), was = at[i];
        }
        ++g_gpuRead;
    }
    g_gpuLast = at[f.n - 1];
}
// [vr] gpu_split: the frame goes to the graphics card in pieces, not as a whole. On a headset of its own the app that shows
// the picture draws on the same card and waits its turn behind what was handed in already: with a whole frame in front of
// it, it shows fewer pictures than the game makes. 1: handed in at every mark (making the card wait for pieces too was
// tried: it costs the game more than it gives).
static int g_splitOn = -1; // -1: not asked yet

static void gpuSplit(ID3D11DeviceContext *c) {
    if (g_splitOn < 0) {
        g_splitOn = GetPrivateProfileIntW(L"vr", L"gpu_split", 0, (g_dir + L"mw4vr.ini").c_str()) != 0;
        if (g_splitOn) logf("gpu: [vr] gpu_split - the frame is handed to the graphics card in pieces");
    }
    if (g_splitOn) c->Flush();
}
void gpuMark(ID3D11DeviceContext *c, const char *part) {
    if (!c || !g_dev) return;
    if (g_splitOn) gpuSplit(c);
    if (!g_gpuOn) return;
    if (g_gpuOn < 0) {
        g_gpuOn = GetPrivateProfileIntW(L"vr", L"gpu_log", 0, (g_dir + L"mw4vr.ini").c_str()) != 0;
        if (!g_gpuOn) return;
        if (!gpuMake()) g_gpuOn = 0;
        logf("gpu: [vr] gpu_log - the graphics card's time by parts%s", g_gpuOn ? "" : " NOT: no timestamps");
        if (!g_gpuOn) return;
    }
    GpuFrame &f = g_gpuF[g_gpuN % GPU_FRAMES];
    if (!f.open) {
        if (f.used) gpuTake(c, f);
        c->Begin(f.dis);
        f.open = true, f.n = 0;
    }
    if (f.n >= GPU_MARKS) return;
    c->End(f.at[f.n]);
    f.part[f.n++] = part;
}
void gpuFrame(ID3D11DeviceContext *c) {
    if (g_gpuOn <= 0 || !c) return;
    GpuFrame &f = g_gpuF[g_gpuN % GPU_FRAMES];
    if (!f.open) return;
    c->End(f.dis);
    f.open = false, f.used = true;
    ++g_gpuN;
    static LONGLONG t0;
    const LONGLONG now = perfNow();
    if (!t0) t0 = now;
    if (now - t0 < 10 * perfFreq()) return;
    t0 = now;
    if (g_gpuRead) {
        std::string s;
        double all = 0;
        for (auto &p : g_gpuPart) {
            if (!p.part) continue;
            char b[120];
            sprintf_s(b, " | %s %.2f", p.part, p.ms / g_gpuRead);
            s += b, all += p.ms / g_gpuRead;
        }
        logf("gpu: %u frames (%u not read), %.2f ms a frame%s", g_gpuRead, g_gpuLost, all, s.c_str());
    }
    for (auto &p : g_gpuPart) p = {};
    g_gpuRead = g_gpuLost = 0;
}

void perfFrame(float t) {
    // [vr] perf=1 (2: with the sampler, 3: in rounds): the record without a test plan - where no plan can drive the game (a
    // headset on its own)
    static int want = -1;
    if (want < 0) {
        want = GetPrivateProfileIntW(L"vr", L"perf", 0, (g_dir + L"mw4vr.ini").c_str());
        g_perfRounds = want == 3;
        if (want) perfStart(want >= 2);
    }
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
    static bool jerk;
    if (!jerk) {
        jerk = true;
        HANDLE th = nullptr;
        if (GetPrivateProfileIntW(L"vr", L"jerk_log", 0, (g_dir + L"mw4vr.ini").c_str()) && !g_perfThread &&
            DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &th,
                            THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, 0)) {
            g_perfThread = th;
            HANDLE s = CreateThread(nullptr, 0, jerkWatch, nullptr, 0, nullptr);
            if (s) CloseHandle(s);
            logf("jerk: [vr] jerk_log - frames that stand still are looked into%s", s ? "" : " NOT: no thread");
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
