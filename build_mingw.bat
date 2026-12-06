@echo off
setlocal
cd /d "%~dp0"
where g++ >nul 2>nul
if errorlevel 1 goto nogpp

echo Building GMadPlus.exe ...
windres app.rc -O coff -o app_res.o
if errorlevel 1 goto failed
g++ -std=c++17 -O2 -s -static -mwindows main_win.cpp gmad_core.cpp app_res.o -o GMadPlus.exe -lcomctl32 -lcomdlg32 -lshell32 -lole32 -luser32 -lgdi32
if errorlevel 1 goto failed
echo Building GMadPlus_CLI.exe ...
g++ -std=c++17 -O2 -s -static main_cli.cpp gmad_core.cpp app_res.o -o GMadPlus_CLI.exe -lshell32
if errorlevel 1 goto failed
del app_res.o >nul 2>nul
echo.
echo Done: GMadPlus.exe and GMadPlus_CLI.exe are in this folder.
pause
exit /b 0

:nogpp
echo g++ was not found. Install MinGW-w64 (for example via MSYS2 or winlibs.com) and add it to PATH,
echo or use build_msvc.bat from a Visual Studio "Developer Command Prompt".
pause
exit /b 1

:failed
echo.
echo The build failed. Scroll up to see the error message.
pause
exit /b 1
