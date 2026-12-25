// What cost.cpp gives the other units. Read through mod.h, which brings the headers in their order.
#ifndef MW4VR_COST_H
#define MW4VR_COST_H

void costRepair();                        // at the start: a measuring run that did not end left mw4hook.ini changed
void costFrame(bool battle, bool paused); // once a frame: the key, and the run
void costStop(const char *why);           // the settings as they were (nothing happens without a run)
bool costRuns();                          // a run is on: nothing else may try things out meanwhile

// mw4hook.ini: its place, and a whole file read and written (true: done; mw4vr.ini's settings count at once)
std::wstring hookIni();
bool hookIniRead(const std::wstring &path, std::string *out);
bool hookIniWrite(const std::wstring &path, const std::string &text);

#endif // MW4VR_COST_H
