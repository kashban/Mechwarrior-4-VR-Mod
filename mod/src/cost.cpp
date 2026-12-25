// ---------------------------------------------------------------------------------------------
// What each of the renderer's settings costs on this computer: Ctrl+Shift+F8 in a battle begins the measuring run (and
// ends it early). mw4hook reads most of mw4hook.ini again when the file is saved; the run writes one change after
// another into it, each between two stretches with the player's own settings, and compares the frames' lengths:
//   own - change 1 - own - change 2 - own - ...
// so that a battle that grows heavier meanwhile counts for neither side. Each result goes into mw4vr.log ("cost:").
// The mech should stand still. Afterwards every setting has the value it had. The values from before lie beside the
// file as mw4hook.ini.measuring while the run is on: a game that ends in the middle of it is put right at the next
// start (costRepair).
//
// Ctrl+F7 begins the benchmark, the same kind of run for the quality's steps (core.h, MC_BENCH): each one twice, and
// the first that reaches the frames a second wanted (mcBenchTarget) is set and stays. It begins by itself, once, in a
// game started with the environment variable MW4VR_BENCH=1 (tools/setup/mw4vr_benchmark.ps1), which waits for what it
// found in mw4vr_bench.txt.

#include "mod.h"

// (a change that is the player's own setting already is left out)
// (what matters most comes first: a battle may end before the run does)
static const char *const g_costTry[] = {
    // all of it together: what is left is what only fewer pixels can make faster
    "ssgi=0 ssao=0 clutter=0 sun_shadows=0 spot_shadows=0 water_reflection=0 water_sim=0 bloom=0",
    "water_reflection=0",
    "water_reflection_scale=0.5",
    "ssgi=1",
    "ssgi=0",
    "ssao=0",
    "clutter=0",
    "clutter_density=0.5",
    "spot_shadows=0",
    "bloom=0",
    "water_sim=0",
    "terrain_rtin_density=40",
    "clutter_distance=0.5",
    "clutter_shadows=0",
    "sun_shadows=0",
    "sun_shadows=1",
    "ssgi=1 ssgi_radius=4",
};
enum { COST_TRIES = sizeof g_costTry / sizeof g_costTry[0] };
static const double COST_SETTLE = 2.0, COST_TAKE = 4.0; // seconds after a change that do not count; that do

static bool g_costOn;
static bool g_benchOn;                // the run is the benchmark
static std::string g_costOwn;         // mw4hook.ini as the run found it
static std::vector<int> g_costList;   // the changes to be tried
static size_t g_costAt;               // the stretch: even ones have the player's settings
static double g_costT;                // seconds of it so far
static std::vector<float> g_costMs;   // its frames
static std::vector<float> g_costMean; // the stretches' results

bool costRuns() { return g_costOn; }

std::wstring hookIni() { return g_dir + L"mw4hook.ini"; }
static std::wstring costKept() { return g_dir + L"mw4hook.ini.measuring"; }

bool hookIniRead(const std::wstring &path, std::string *out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    const DWORD n = GetFileSize(f, nullptr);
    DWORD got = 0;
    bool ok = n != INVALID_FILE_SIZE && n < (4u << 20);
    if (ok) {
        out->resize(n);
        ok = !n || (ReadFile(f, &(*out)[0], n, &got, nullptr) && got == n);
    }
    CloseHandle(f);
    return ok;
}
// (by way of a file beside it: mw4hook never reads half a file)
bool hookIniWrite(const std::wstring &path, const std::string &text) {
    const std::wstring part = path + L".part";
    HANDLE f = CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    bool ok = WriteFile(f, text.data(), (DWORD)text.size(), &put, nullptr) && put == text.size();
    CloseHandle(f);
    for (int i = 0; ok && i < 20; ++i) { // (somebody may be reading it just now)
        if (MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
        Sleep(5);
    }
    DeleteFileW(part.c_str());
    return false;
}

// a game started for the benchmark alone
static bool benchAsked() {
    static const bool asked = [] {
        wchar_t t[8];
        return GetEnvironmentVariableW(L"MW4VR_BENCH", t, 8) == 1 && t[0] == L'1';
    }();
    return asked;
}

// every setting a run touches gets its value from `own`; what else was changed in the file stays
static bool costPutBack(const std::string &own) {
    std::string now;
    if (!hookIniRead(hookIni(), &now)) return false;
    const std::string was = now;
    for (const char *t : g_costTry) mcIniApply(now, t, &own);
    return now == was || hookIniWrite(hookIni(), now);
}

void costRepair() {
    logf("cost: Ctrl+F7 in a battle finds the best quality for this computer; Ctrl+Shift+F8 measures what the "
         "renderer's settings cost");
    std::string own;
    if (!hookIniRead(costKept(), &own)) return;
    if (costPutBack(own)) {
        DeleteFileW(costKept().c_str());
        logf("cost: the last measuring run did not end - mw4hook.ini's settings are the ones from before it again");
    } else
        logf("cost: the last measuring run did not end, and mw4hook.ini cannot be written (error %lu): the settings "
             "from before it are in mw4hook.ini.measuring",
             GetLastError());
}

// the change whose two stretches with the player's settings are both in: its line
static void costTell() {
    const size_t n = g_costMean.size();
    if (n < 3 || n % 2 == 0) return;
    const float before = g_costMean[n - 3], with = g_costMean[n - 2], after = g_costMean[n - 1];
    const float own = (before + after) / 2;
    if (!(own > 0) || !(with > 0)) return;
    logf("cost: %+6.2f ms (%5.2f -> %5.2f, %5.1f -> %5.1f fps; own settings before / after %5.2f / %5.2f%s)  %s",
         with - own, own, with, 1000 / own, 1000 / with, before, after,
         fabsf(before - after) > own * 0.1f ? ", UNSTEADY" : "", g_costTry[g_costList[n / 2 - 1]]);
}

// the benchmark's result for the script that started the game, once
static void benchTell(const char *fmt, const char *what) {
    static bool told;
    if (!benchAsked() || told) return;
    told = true;
    char line[512];
    snprintf(line, sizeof line, fmt, what);
    hookIniWrite(g_dir + L"mw4vr_bench.txt", std::string(line) + "\r\n");
}

void costStop(const char *why) {
    if (!g_costOn) return;
    g_costOn = false;
    if (g_benchOn) benchTell("failed=%s", why); // (a benchmark that is done has told already)
    g_benchOn = false;
    const bool back = costPutBack(g_costOwn);
    if (back) DeleteFileW(costKept().c_str());
    logf("cost: %s, frame %u - %s", why, g_frame,
         back ? "mw4hook.ini's settings are as they were"
              : "mw4hook.ini could NOT be put back: the settings from before are in mw4hook.ini.measuring");
}

static bool costSet();

static void costBegin(bool bench) {
    if (!hookIniRead(hookIni(), &g_costOwn) || !hookIniWrite(costKept(), g_costOwn)) {
        logf("cost: mw4hook.ini cannot be read or its copy not be written (error %lu): no measuring", GetLastError());
        noteShow(L"No measuring - see mw4vr.log");
        benchTell("failed=%s", "mw4hook.ini cannot be read or written");
        return;
    }
    g_costList.clear();
    for (int i = 0; i < COST_TRIES && !bench; ++i) {
        std::string t = g_costOwn;
        if (!mcIniApply(t, g_costTry[i]))
            logf("cost: left out, mw4hook.ini does not have it: %s", g_costTry[i]);
        else if (t == g_costOwn)
            logf("cost: left out, it is set so already: %s", g_costTry[i]);
        else
            g_costList.push_back(i);
    }
    recExitHook(); // (the game may end in the middle of it)
    g_costOn = true, g_benchOn = bench, g_costAt = 0, g_costT = 0;
    g_costMs.clear(), g_costMean.clear();
    if (bench) {
        logf("bench: frame %u: the benchmark begins, about %.0f s; the headset shows %.1f pictures a second", g_frame,
             MC_BENCHES * (COST_SETTLE + COST_TAKE), vrRate());
        Beep(1000, 40);
        if (!costSet()) costStop("mw4hook.ini cannot be written");
        return;
    }
    logf("cost: frame %u: the measuring run begins, %u changes, about %.0f s", g_frame, (unsigned)g_costList.size(),
         (double)(2 * g_costList.size() + 1) * (COST_SETTLE + COST_TAKE));
    noteShow(L"Measuring - please stand still", 2);
    Beep(1000, 40);
}

// the stretch's settings into the file. false: they cannot be written
static bool costSet() {
    std::string t = g_costOwn;
    wchar_t note[128];
    if (g_benchOn) {
        const McQuality &q = MC_QUALITY[MC_BENCH[g_costAt]];
        if (!mcIniApply(t, q.set)) return false;
        swprintf(note, 128, L"Benchmark %u of %u: %hs", (unsigned)(g_costAt + 1), (unsigned)MC_BENCHES, q.name);
        noteShow(note, 1);
    } else if (g_costAt % 2) {
        const char *what = g_costTry[g_costList[g_costAt / 2]];
        mcIniApply(t, what);
        swprintf(note, 128, L"Measuring %u of %u: %hs", (unsigned)(g_costAt / 2 + 1), (unsigned)g_costList.size(),
                 strlen(what) > 40 ? "all of it off" : what);
        noteShow(note, 1); // (gone before the frames count)
    }
    return hookIniWrite(hookIni(), t);
}

// every step has been measured twice: the best one that is fast enough is set
static void benchDone() {
    float fps[MC_QUALITIES] = {};
    for (int q = 0; q < MC_QUALITIES; ++q) {
        float ms = 0, first = 0;
        for (int i = 0; i < MC_BENCHES; ++i) {
            if (MC_BENCH[i] != q) continue;
            if (!first) first = g_costMean[i];
            ms += g_costMean[i] / 2;
        }
        fps[q] = ms > 0 ? 1000 / ms : 0;
        logf("bench: %-6s %5.1f fps (%.2f ms; there %.2f, back %.2f)", MC_QUALITY[q].name, fps[q], ms, first,
             2 * ms - first);
    }
    const float hz = vrRate(), target = mcBenchTarget(hz);
    const int q = mcBenchPick(fps, target);
    const bool reached = fps[q] >= target;
    logf("bench: %s - wanted are %.0f fps%s", MC_QUALITY[q].name, target,
         reached                 ? ""
         : q == MC_QUALITIES - 1 ? ", which no step reaches: fewer pixels or a lower rate of the headset would help"
                                 : ", which no step reaches, and a lower one is no faster: the processor is the limit");
    char all[256];
    snprintf(all, sizeof all, "%s\r\nfps=%.0f\r\ntarget=%.0f\r\nhz=%.0f\r\nreached=%d\r\nsteps=%.0f %.0f %.0f %.0f",
             MC_QUALITY[q].name, fps[q], target, hz, reached, fps[0], fps[1], fps[2], fps[3]);
    g_benchOn = false;
    costStop("the benchmark is done"); // (the player's settings first: qualitySet keeps them)
    if (!qualitySet(q)) {
        benchTell("failed=%s", "mw4hook.ini cannot be written");
        return;
    }
    wchar_t note[128];
    swprintf(note, 128, reached ? L"Best quality: %hs - %.0f fps" : L"%hs: only %.0f fps - see mw4vr.log",
             MC_QUALITY[q].name, fps[q]);
    noteShow(note, 10);
    Beep(1200, 150);
    benchTell("step=%s", all);
}

// a game started for it: the benchmark begins when the battle has run for some seconds, once
static bool benchDue(bool going, double ms) {
    static double s;
    static bool begun;
    if (!benchAsked() || begun) return false;
    s = going ? s + ms / 1000 : 0;
    return begun = s > 8;
}

// behind another window the game runs slower, whatever its settings are
static bool inFront() {
    const HWND w = *(HWND *)GM_HWND;
    return !w || GetForegroundWindow() == w;
}

void costFrame(bool battle, bool paused) {
    static bool was;
    static LONGLONG last;
    const LONGLONG now = perfNow();
    const double ms = last ? (double)(now - last) * 1000.0 / (double)perfFreq() : 0;
    last = now;
    const bool down = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000) &&
                      (GetAsyncKeyState(VK_SHIFT) & 0x8000) && (GetAsyncKeyState(VK_F8) & 0x8000);
    const bool hit = down && !was;
    was = down;
    static bool wasBench;
    const bool downBench = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000) &&
                           !(GetAsyncKeyState(VK_SHIFT) & 0x8000) && (GetAsyncKeyState(VK_F7) & 0x8000);
    const bool hitBench = (downBench && !wasBench) || benchDue(battle && !paused && inFront(), ms);
    wasBench = downBench;
    if ((hit || hitBench) && g_costOn) {
        costStop("ended by the key");
        noteShow(L"Measuring ended - your settings are back", 3);
        Beep(400, 40);
        return;
    }
    if ((hit || hitBench) && battle && !paused) {
        costBegin(hitBench);
        return;
    }
    if (!g_costOn) return;
    if (!battle) {
        costStop("the battle is over");
        return;
    }
    const bool behind = !inFront();
    if (behind && !paused) noteShow(L"Measuring waits: the game's window is not in front", 1);
    if (paused || behind) { // (its frames are others: the stretch begins anew)
        g_costT = 0;
        g_costMs.clear();
        return;
    }
    g_costT += ms / 1000;
    if (g_costT > COST_SETTLE && ms > 0 && ms < 250) g_costMs.push_back((float)ms);
    if (g_costT < COST_SETTLE + COST_TAKE) return;
    g_costMean.push_back(mcMiddleMean(g_costMs));
    if (!g_benchOn) costTell(); // (at once: the game may end before the run does)
    if (g_benchOn && g_costMean.size() == MC_BENCHES) {
        benchDone();
        return;
    }
    if (!g_benchOn && g_costAt == 2 * g_costList.size()) {
        costStop("the measuring run is done");
        noteShow(L"Measuring done - your settings are back", 5);
        Beep(1200, 150);
        return;
    }
    ++g_costAt, g_costT = 0;
    g_costMs.clear();
    if (!costSet()) {
        costStop("mw4hook.ini cannot be written");
        noteShow(L"No measuring - see mw4vr.log");
    }
}
