// ---------------------------------------------------------------------------------------------
// Ctrl+F8 in a battle: the renderer's quality in steps - Max, High, Medium, Low (core.h: what each one sets). A step is
// written into mw4hook.ini, which mw4hook reads again while it runs; there it stays for the next start. Settings that
// are none of the steps are the player's own: they are kept in mw4vr.ini ([quality] own) before the first step is
// written over them, and have their place in the round after Low.

#include "mod.h"

static std::string qualityOwn() {
    wchar_t b[512];
    GetPrivateProfileStringW(L"quality", L"own", L"", b, 512, (g_dir + L"mw4vr.ini").c_str());
    return narrow(b);
}

// step q; -1: the one after the present one. false: not done (told in the picture and in the log)
static bool qualityTo(int q) {
    std::string text;
    if (!hookIniRead(hookIni(), &text)) {
        logf("quality: mw4hook.ini cannot be read (error %lu)", GetLastError());
        noteShow(L"Quality: mw4hook.ini cannot be read", 3);
        return false;
    }
    const int was = mcQualityOf(text);
    std::string own = qualityOwn();
    if (was == MC_QUALITIES) {
        own = mcIniValues(text, MC_QUALITY[0].set);
        if (own.empty()) {
            logf("quality: mw4hook.ini lacks one of the settings: %s", MC_QUALITY[0].set);
            noteShow(L"Quality: this mw4hook.ini lacks a setting - see mw4vr.log", 3);
            return false;
        }
        WritePrivateProfileStringW(L"quality", L"own", std::wstring(own.begin(), own.end()).c_str(),
                                   (g_dir + L"mw4vr.ini").c_str());
    }
    if (q < 0) q = mcQualityNext(was, !own.empty());
    const char *name = q == MC_QUALITIES ? "your own settings" : MC_QUALITY[q].name;
    const char *set = q == MC_QUALITIES ? own.c_str() : MC_QUALITY[q].set;
    if (!mcIniApply(text, set) || !hookIniWrite(hookIni(), text)) {
        logf("quality: mw4hook.ini cannot be changed (error %lu): %s", GetLastError(), set);
        noteShow(L"Quality: mw4hook.ini cannot be changed - see mw4vr.log", 3);
        return false;
    }
    logf("quality: frame %u: %s - %s", g_frame, name, set);
    wchar_t note[64];
    swprintf(note, 64, L"Quality: %hs", name);
    noteShow(note, 3);
    return true;
}

bool qualitySet(int q) { return qualityTo(q); }

void qualityKey(bool battle) {
    static bool was;
    const bool down = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000) &&
                      !(GetAsyncKeyState(VK_SHIFT) & 0x8000) && (GetAsyncKeyState(VK_F8) & 0x8000);
    const bool hit = down && !was;
    was = down;
    if (!hit || !battle) return;
    if (costRuns()) // (it writes the same settings)
        Beep(400, 40);
    else if (qualityTo(-1))
        Beep(800, 40);
}
