// The test runs' helper on a headset of its own (tools/quest/run.py): started once by hand in WinlatorXR's desktop, it
// stays without a window and does what a file beside it says, so that a run needs nobody at the headset.
//   mw4run_do.txt   lines:  env NAME=VALUE    for the game started next (forgotten afterwards)
//                           start             MW4Mercs.exe of this folder
//                           stop              its window is closed; ended by force after 12 seconds
//                           quit              this program ends
//                   (removed as it is read; write it under another name and rename it)
//   mw4run_is.txt   what is so now: "idle", "running <process>", "ended <code>", and a count that goes on every second
// Nothing else is read or started, and nothing is left behind in the system.
#include <windows.h>
#include <cstdio>
#include <string>
#include <vector>

static std::wstring g_dir;
static HANDLE g_game;
static DWORD g_pid;
static std::vector<std::wstring> g_env; // names set for the next start

static BOOL CALLBACK closeWindow(HWND w, LPARAM) {
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    // (the game's own window alone: the OpenXR runtime's in the same process is the mod's to give back)
    wchar_t name[64] = L"";
    if (pid == g_pid && GetClassNameW(w, name, 64) && !wcscmp(name, L"MechWarrior Mercenaries")) PostMessageW(w, WM_CLOSE, 0, 0);
    return TRUE;
}
static void stopGame() {
    if (!g_game) return;
    EnumWindows(closeWindow, 0);
    if (WaitForSingleObject(g_game, 12000) != WAIT_OBJECT_0) TerminateProcess(g_game, 0xdead);
}
static void startGame() {
    if (g_game && WaitForSingleObject(g_game, 0) != WAIT_OBJECT_0) return; // (one at a time)
    if (g_game) CloseHandle(g_game), g_game = nullptr;
    STARTUPINFOW si = {sizeof si};
    PROCESS_INFORMATION pi = {};
    std::wstring exe = g_dir + L"MW4Mercs.exe", line = L"\"" + exe + L"\"";
    if (CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, g_dir.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        g_game = pi.hProcess, g_pid = pi.dwProcessId;
    }
    for (const std::wstring &n : g_env) SetEnvironmentVariableW(n.c_str(), nullptr);
    g_env.clear();
}
static void tell() {
    static unsigned count;
    FILE *f = nullptr;
    if (_wfopen_s(&f, (g_dir + L"mw4run_is.txt").c_str(), L"w") || !f) return;
    DWORD code = 0;
    if (!g_game) fprintf(f, "idle");
    else if (WaitForSingleObject(g_game, 0) == WAIT_OBJECT_0 && GetExitCodeProcess(g_game, &code)) fprintf(f, "ended %08lx", code);
    else fprintf(f, "running %lu", g_pid);
    fprintf(f, "\n%u\n", ++count);
    fclose(f);
}
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    CreateMutexW(nullptr, FALSE, L"mw4run");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    wchar_t p[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, p, MAX_PATH);
    if (!n || n >= MAX_PATH) return 1;
    g_dir = p;
    g_dir.resize(g_dir.find_last_of(L'\\') + 1);
    const std::wstring ask = g_dir + L"mw4run_do.txt";
    for (;;) {
        FILE *f = nullptr;
        if (!_wfopen_s(&f, ask.c_str(), L"r") && f) {
            std::vector<std::string> lines;
            char b[2048];
            while (fgets(b, sizeof b, f)) {
                std::string l = b;
                while (!l.empty() && (l.back() == '\n' || l.back() == '\r' || l.back() == ' ')) l.pop_back();
                lines.push_back(l);
            }
            fclose(f);
            DeleteFileW(ask.c_str());
            for (const std::string &l : lines) {
                if (l == "start") startGame();
                else if (l == "stop") stopGame();
                else if (l == "quit") return 0;
                else if (l.compare(0, 4, "env ") == 0) {
                    const size_t eq = l.find('=');
                    if (eq == std::string::npos || eq < 5) continue;
                    const std::wstring name(l.begin() + 4, l.begin() + (ptrdiff_t)eq), value(l.begin() + (ptrdiff_t)eq + 1, l.end());
                    if (SetEnvironmentVariableW(name.c_str(), value.c_str())) g_env.push_back(name);
                }
            }
        }
        tell();
        Sleep(1000);
    }
}
