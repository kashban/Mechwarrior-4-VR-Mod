// What sound.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_SOUND_H
#define MW4VR_SOUND_H

// once a frame, on the game's thread ([vr] sound_keep): with the first one the game's DirectSound goes through the mod;
// a sound that was lost is made anew, on the device Windows plays on now
void soundFrame();

#endif // MW4VR_SOUND_H
