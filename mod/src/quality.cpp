// ---------------------------------------------------------------------------------------------
// Ctrl+F8 in a battle: the renderer's quality in steps - Max, High, Medium, Low (core.h: what each one sets). A step is
// written into mw4hook.ini, which mw4hook reads again while it runs; there it stays for the next start. Settings that
// are none of the steps are the player's own: they are kept in mw4vr.ini ([quality] own) before the first step is
// written over them, and have their place in the round after Low.
// On a headset of its own ([quality] steps=quest) the steps are others, settings of mw4vr.ini itself.

#include "mod.h"

static bool qualityQuest() {
    static const bool quest = [] {
        wchar_t b[16];
        GetPrivateProfileStringW(L"quality", L"steps", L"", b, 16, (g_dir + L"mw4vr.ini").c_str());
        return !_wcsicmp(b, L"quest");
    }();
    return quest;
}
const McQuality *qualitySteps() { return qualityQuest() ? MC_QUALITY_QUEST : MC_QUALITY; }
std::wstring qualityIni() { return qualityQuest() ? g_dir + L"mw4vr.ini" : hookIni(); }

static std::string qualityOwn() {
    wchar_t b[512];
    GetPrivateProfileStringW(L"quality", L"own", L"", b, 512, (g_dir + L"mw4vr.ini").c_str());
    return narrow(b);
}

// step q; -1: the one after the present one. false: not done (told in the picture and in the log)
static bool qualityTo(int q) {
    const McQuality *const steps = qualitySteps();
    const std::wstring file = qualityIni(), called = file.substr(g_dir.size());
    std::string text;
    if (!hookIniRead(file, &text)) {
        logf("quality: %ls cannot be read (error %lu)", called.c_str(), GetLastError());
        noteShow((L"Quality: " + called + L" cannot be read").c_str(), 3);
        return false;
    }
    const int was = mcQualityOf(text, steps);
    std::string own = qualityOwn();
    if (was == MC_QUALITIES) {
        own = mcIniValues(text, steps[0].set);
        if (own.empty()) {
            logf("quality: %ls lacks one of the settings: %s", called.c_str(), steps[0].set);
            noteShow((L"Quality: this " + called + L" lacks a setting - see mw4vr.log").c_str(), 3);
            return false;
        }
        WritePrivateProfileStringW(L"quality", L"own", std::wstring(own.begin(), own.end()).c_str(),
                                   (g_dir + L"mw4vr.ini").c_str());
        if (!hookIniRead(file, &text)) return false; // (it may be the file just written)
    }
    if (q < 0) q = mcQualityNext(was, !own.empty());
    const char *name = q == MC_QUALITIES ? "your own settings" : steps[q].name;
    const char *set = q == MC_QUALITIES ? own.c_str() : steps[q].set;
    if (!mcIniApply(text, set) || !hookIniWrite(file, text)) {
        logf("quality: %ls cannot be changed (error %lu): %s", called.c_str(), GetLastError(), set);
        noteShow((L"Quality: " + called + L" cannot be changed - see mw4vr.log").c_str(), 3);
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
    const bool down = padKeyDown(VK_CONTROL) && !padKeyDown(VK_MENU) && !padKeyDown(VK_SHIFT) && padKeyDown(VK_F8);
    const bool hit = down && !was;
    was = down;
    if (!hit || !battle) return;
    if (costRuns()) // (it writes the same settings)
        Beep(400, 40);
    else if (qualityTo(-1))
        Beep(800, 40);
}
