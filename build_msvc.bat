@echo off
setlocal
cd /d "%~dp0"
where cl >nul 2>nul
if errorlevel 1 goto nocl

echo Building GMadPlus.exe ...
rc /nologo app.rc
if errorlevel 1 goto failed
cl /nologo /std:c++17 /O2 /EHsc /MT /utf-8 main_win.cpp gmad_core.cpp app.res /Fe:GMadPlus.exe /link /SUBSYSTEM:WINDOWS
if errorlevel 1 goto failed
echo Building GMadPlus_CLI.exe ...
cl /nologo /std:c++17 /O2 /EHsc /MT /utf-8 main_cli.cpp gmad_core.cpp app.res /Fe:GMadPlus_CLI.exe /link shell32.lib
if errorlevel 1 goto failed
del *.obj app.res >nul 2>nul
echo.
echo Done: GMadPlus.exe and GMadPlus_CLI.exe are in this folder.
pause
exit /b 0

:nocl
echo cl.exe was not found. Open "Developer Command Prompt for VS" and run this file again,
echo or use build_mingw.bat if you have MinGW-w64.
pause
exit /b 1

:failed
echo.
echo The build failed. Scroll up to see the error message.
pause
exit /b 1
