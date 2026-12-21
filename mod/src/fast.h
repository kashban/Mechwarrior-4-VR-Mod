// What fast.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_FAST_H
#define MW4VR_FAST_H

// once a frame, by the game's thread: [vr] fast_clock, quiet_pump and unstick are put in place (else nothing)
void fastFrame();
// [vr] ini_watch=1: one of the settings' files was written since the last call (true at the first look)
bool fileIniChanged();
// [vr] shot_file=1: mw4vr_shot.now was there, and is removed
bool fileShotWanted();

#endif // MW4VR_FAST_H
