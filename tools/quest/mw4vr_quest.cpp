// MW4VR on a headset of its own: the program the player starts in WinlatorXR's container (tools/setup/mw4vr_quest.ps1
// puts it into the game's folder there).
// Started by hand, once: it puts a shortcut "MW4VR" on the container's desktop, which WinlatorXR lists among its
// shortcuts. The shortcut brings the graphics driver, DXVK and all else the game needs of a container along - but for the
// Wine build, which a container has from its making.
// Started by that shortcut ("play"):
//   - Wine is to take version.dll (MW4Engine DX11) and dinput.dll (MW4VR) from the game's folder - for MW4Mercs.exe alone,
//   - the headset's 32-bit OpenXR runtime is named to the game (XR_RUNTIME_JSON, for this one process),
//   - the game is started, its end waited for, and what it wrote into the registry kept.
// mw4vr_quest.txt beside it says what was found and done: the first thing to look at when the game does not come up.
#include <windows.h>
#include <shlobj.h>
#include <cstdio>
#include <string>

// The shortcut's settings, as WinlatorXR dawn-42 has them (the container MW4VR was made in, read out 2026-12-20). DXVK: the
// app's own 2.6.2-binsem, also a new container's choice - in a battle 41/37 pictures a second where the app's 2.7.1-1 made
// 33/30 (2026-12-20, three each, alternating).
static const char SETTINGS[] =
    "[Extra Data]\n"
    "screenSize=1280x720\n"
    "graphicsDriver=wrapper-v2\n"
    "graphicsDriverConfig=version=Turnip_Adreno_Driver_T26_(@Mr_Purple_666);blacklistedExtensions=;maxDeviceMemory=0;"
    "adrenotoolsTurnip=1;frameSync=Never\n"
    "dxwrapper=dxvk\n"
    "dxwrapperConfig=version=2.6.2-binsem-gplasync-arm64ec,framerate=0,maxDeviceMemory=0,async=1,asyncCache=1,"
    "vkd3dVersion=2.12-0,vkd3dLevel=12_1\n"
    "emulator=fexcore\n"
    "wincomponents=direct3d=1,directsound=0,directmusic=0,directshow=0,directplay=0,xaudio=0,vcrun2005=1,vcrun2010=1,"
    "vcrun2012=1,wmdecoder=1\n"
    "envVars=WINEESYNC=1 MESA_VK_WSI_PRESENT_MODE=mailbox DXVK_DISABLE_TIMELINE_SEMAPHORES=1 FEX_DISKCACHE=1 "
    "WINE_FAST_YIELD=1 TU_DEBUG=noconform DXVK_HUD=0 MANGOHUD=0\n";

static std::wstring g_dir;
static FILE *g_log;

static void say(const char *format, ...) {
    if (!g_log) return;
    va_list a;
    va_start(a, format);
    vfprintf(g_log, format, a);
    va_end(a);
    fputc('\n', g_log);
    fflush(g_log);
}
static bool there(const std::wstring &path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// every \ as n of them
static std::string slashes(const std::wstring &path, int n) {
    std::string out;
    for (wchar_t c : path) {
        if (c == L'\\') out.append((size_t)n, '\\');
        else out += c < 128 ? (char)c : '?';
    }
    return out;
}
// written only where it is not that already
static bool writeText(const std::wstring &path, const std::string &text) {
    FILE *f = nullptr;
    std::string was;
    if (!_wfopen_s(&f, path.c_str(), L"rb") && f) {
        char b[2048];
        was.assign(b, fread(b, 1, sizeof b, f));
        fclose(f);
    }
    if (was == text) return true;
    if (_wfopen_s(&f, path.c_str(), L"wb") || !f) return false;
    const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    return !fclose(f) && ok;
}
static bool nativeFirst(const wchar_t *dll) {
    const wchar_t want[] = L"native,builtin";
    return RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Wine\\AppDefaults\\MW4Mercs.exe\\DllOverrides", dll, REG_SZ, want,
                           sizeof want) == ERROR_SUCCESS;
}
// what WinlatorXR calls the container's Wine build ("" = not found)
static std::string containerWine() {
    FILE *f = nullptr;
    if (_wfopen_s(&f, L"Z:\\home\\xuser\\.container", L"rb") || !f) return "";
    std::string all(8192, '\0');
    all.resize(fread(all.data(), 1, all.size(), f));
    fclose(f);
    const std::string key = "\"wineVersion\":\"";
    const size_t a = all.find(key), b = a == std::string::npos ? a : all.find('"', a + key.size());
    return b == std::string::npos ? "" : all.substr(a + key.size(), b - a - key.size());
}
static int stop(const wchar_t *what) {
    MessageBoxW(nullptr, what, L"MW4VR", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    return 1;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR args, int) {
    wchar_t p[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, p, MAX_PATH);
    if (!n || n >= MAX_PATH) return 1;
    const std::wstring self = p;
    g_dir = self.substr(0, self.find_last_of(L'\\') + 1);
    CreateMutexW(nullptr, FALSE, L"mw4vr_quest");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0; // (clicked twice: the game comes up already)
    if (_wfopen_s(&g_log, (g_dir + L"mw4vr_quest.txt").c_str(), L"w")) g_log = nullptr;

    const FARPROC version = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version");
    if (!version) {
        say("this is no Wine: nothing done");
        return stop(L"This program is for the headset (WinlatorXR). On the PC start the game as ever.");
    }
    say("wine %s", reinterpret_cast<const char *(CDECL *)()>(reinterpret_cast<void *>(version))());
    say("folder %s", slashes(g_dir, 1).c_str());
    const std::string wine = containerWine();
    say("container %s", wine.empty() ? "not read" : wine.c_str());

    for (const wchar_t *f : {L"MW4Mercs.exe", L"mw4hook.dll", L"version.dll", L"d3d11.dll", L"dinput.dll", L"openxr_wxr32.dll"}) {
        if (there(g_dir + f)) continue;
        say("missing: %ls", f);
        return stop((std::wstring(f) + L" is missing. Copy the game to the headset again (MW4VR Setup, \"Quest\").").c_str());
    }
    if (!wcsstr(args, L"play")) {
        // (MW4VR was tried in VR with the arm64ec build alone)
        if (!wine.empty() && wine.find("arm64ec") == std::string::npos)
            return stop(L"This container has the wrong Wine. Make one whose Wine version is Proton 11 arm64ec (wxr-vr).");
        wchar_t desk[MAX_PATH];
        if (FAILED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, SHGFP_TYPE_CURRENT, desk))) return stop(L"No desktop folder.");
        const std::wstring link = std::wstring(desk) + L"\\MW4VR.desktop";
        const bool ok = writeText(link, "[Desktop Entry]\nType=Application\nName=MW4VR\nExec=env wine " + slashes(self, 4) + " play\n\n" + SETTINGS);
        say("shortcut %s: %s", slashes(link, 1).c_str(), ok ? "ok" : "NOT WRITTEN");
        if (!ok) return stop(L"The shortcut could not be written.");
        MessageBoxW(nullptr, L"Ready. Close this container now, then start \"MW4VR\" under Shortcuts in WinlatorXR.", L"MW4VR",
                    MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
        return 0;
    }

    for (const wchar_t *dll : {L"version", L"dinput"}) say("%ls.dll from the game's folder: %s", dll, nativeFirst(dll) ? "ok" : "NOT SET");

    const std::wstring manifest = g_dir + L"mw4vr_openxr.json";
    const bool told = writeText(manifest, "{\n  \"file_format_version\": \"1.0.0\",\n  \"runtime\": {\n    \"library_path\": \"" +
                                              slashes(g_dir + L"openxr_wxr32.dll", 2) + "\"\n  }\n}\n") &&
                      SetEnvironmentVariableW(L"XR_RUNTIME_JSON", manifest.c_str());
    say("OpenXR runtime: %s", told ? "ok" : "NOT SET");

    STARTUPINFOW si = {sizeof si};
    PROCESS_INFORMATION pi = {};
    // (-noautoconfig, a switch of the game's own: in a new container it asks for its graphics settings at every start, in a
    // window behind which it stands still)
    std::wstring exe = g_dir + L"MW4Mercs.exe", line = L"\"" + exe + L"\" -noautoconfig";
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, g_dir.c_str(), &si, &pi)) {
        say("MW4Mercs.exe does not start: error %lu", GetLastError());
        return stop(L"MW4Mercs.exe does not start.");
    }
    say("game started");
    CloseHandle(pi.hThread);
    // WinlatorXR ends a container at once when its last program is over, before Wine has written the registry: what the game
    // put there - that its licence was accepted, at the first start - would be asked for again. So it is written out here.
    while (WaitForSingleObject(pi.hProcess, 10000) == WAIT_TIMEOUT) RegFlushKey(HKEY_CURRENT_USER);
    RegFlushKey(HKEY_CURRENT_USER);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    say("game ended: %08lx", code);
    return 0;
}
