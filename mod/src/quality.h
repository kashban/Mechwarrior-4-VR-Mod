// What quality.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_QUALITY_H
#define MW4VR_QUALITY_H

void qualityKey(bool battle); // once a frame: Ctrl+F8, the next step

bool qualitySet(int q);       // this step (MC_QUALITY) into mw4hook.ini, the player's own settings kept. false: not done

#endif // MW4VR_QUALITY_H
