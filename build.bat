@echo off
rem Build ZoneFull from an "x64 Native Tools Command Prompt for VS".
rem (The MSVC environment must already be active - run vcvars64.bat first.)
setlocal
set "ROOT=%~dp0"

where cl >nul 2>&1
if errorlevel 1 (
  echo [ERROR] cl.exe not found. Open "x64 Native Tools Command Prompt for VS" and run this again,
  echo         or use build.sh from Git Bash, which locates the toolchain itself.
  exit /b 1
)

if not exist "%ROOT%build" mkdir "%ROOT%build"
if not exist "%ROOT%build\obj" mkdir "%ROOT%build\obj"

rc /nologo /fo "%ROOT%build\app.res" "%ROOT%src\app.rc" || exit /b 1

cl /nologo /std:c++17 /EHsc /O2 /MT /utf-8 /DUNICODE /D_UNICODE /W3 ^
   /Fo:"%ROOT%build\obj\\" /Fd:"%ROOT%build\obj\\" /Fe:"%ROOT%build\ZoneFull.exe" ^
   "%ROOT%src\common.cpp" "%ROOT%src\model.cpp" "%ROOT%src\engine.cpp" ^
   "%ROOT%src\overlay.cpp" "%ROOT%src\ui.cpp" "%ROOT%src\main.cpp" ^
   "%ROOT%build\app.res" ^
   /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib gdiplus.lib dwmapi.lib shell32.lib comdlg32.lib advapi32.lib ole32.lib
if errorlevel 1 (
  echo [ERROR] build failed
  exit /b 1
)
echo [OK] %ROOT%build\ZoneFull.exe
