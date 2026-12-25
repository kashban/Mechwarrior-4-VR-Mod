// What fast.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_FAST_H
#define MW4VR_FAST_H

// once a frame, by the game's thread: [vr] fast_clock, quiet_pump and unstick are put in place (else nothing)
void fastFrame();
// [vr] unstick alone, before the first frame is done: the game froze there too, as the first cockpit was read
void fastUnstickStart();
// [vr] cache=1: what is reckoned anew at every start is kept in mw4vr_cache\ and read the next time. The file's name is
// the sum of all it was made from, so a file is never out of date: another shape or shader has another one.
struct CacheSum {
    uint64_t h = 14695981039346656037ull;
    void add(const void *p, size_t bytes);
    void word(uint32_t v) { h = (h ^ v) * 1099511628211ull; }
};
bool cacheOn();
bool cacheRead(uint64_t sum, const wchar_t *kind, std::vector<uint8_t> &to); // false: not there
void cacheWrite(uint64_t sum, const wchar_t *kind, const void *p, size_t bytes);
// the shader compiler of the system's d3dcompiler_47.dll; with [vr] cache=1 one that keeps what it made (null: none)
PFN_D3DCompile fastCompiler(HMODULE compiler);
// [vr] ini_watch=1: one of the settings' files was written since the last call (true at the first look)
bool fileIniChanged();
// [vr] shot_file=1: mw4vr_shot.now was there, and is removed
bool fileShotWanted();

#endif // MW4VR_FAST_H
