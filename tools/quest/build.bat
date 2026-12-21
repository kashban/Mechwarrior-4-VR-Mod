@echo off
rem Builds into mod\build: mw4vr_quest.exe (tools\quest\mw4vr_quest.cpp), what the player starts in the headset's
rem container, and mw4run.exe (tools\quest\mw4run.cpp), the test runs' helper there.
setlocal
if not defined VSCMD_VER call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist ..\..\mod\build mkdir ..\..\mod\build
set FLAGS=/nologo /O1 /MT /EHsc /std:c++17 /W4 /sdl /guard:cf /Fo..\..\mod\build\
cl %FLAGS% /Fe:..\..\mod\build\mw4vr_quest.exe mw4vr_quest.cpp ^
   /link /SUBSYSTEM:WINDOWS /guard:cf kernel32.lib user32.lib advapi32.lib shell32.lib || exit /b 1
cl %FLAGS% /Fe:..\..\mod\build\mw4run.exe mw4run.cpp ^
   /link /SUBSYSTEM:WINDOWS /guard:cf kernel32.lib user32.lib
