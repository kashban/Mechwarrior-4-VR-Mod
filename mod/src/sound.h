// What sound.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_SOUND_H
#define MW4VR_SOUND_H

// [vr] sound_keep: the game's DirectSound goes through the mod from here on (true). Called as the renderer makes its
// device, before the game plays its first sound
bool soundHook();
// once a frame, on the game's thread: a sound that was lost is made anew, on the device Windows plays on now
void soundFrame();

#endif // MW4VR_SOUND_H
