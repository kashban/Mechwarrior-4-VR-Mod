// What quality.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_QUALITY_H
#define MW4VR_QUALITY_H

void qualityKey(bool battle); // once a frame: Ctrl+F8, the next step

bool qualitySet(int q); // this step into the settings' file, the player's own settings kept. false: not done

// The steps in use, and the file their settings are in: mw4hook.ini's (MC_QUALITY), or with [quality] steps=quest those
// of mw4vr.ini (MC_QUALITY_QUEST)
const McQuality *qualitySteps();
std::wstring qualityIni();

#endif // MW4VR_QUALITY_H
