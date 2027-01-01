@echo off
rem Build manglish.exe with MSVC. Usage: build.bat
setlocal
cd /d "%~dp0"
where cl >nul 2>nul
if not errorlevel 1 goto compile

rem Not in a developer prompt: locate Visual Studio / Build Tools.
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto missing
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS goto missing
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul

:compile
if not exist build mkdir build
cl /nologo /EHsc /std:c++17 /O2 /W3 /utf-8 /MP /D_CRT_SECURE_NO_WARNINGS src\*.cpp /Fe:manglish.exe /Fo:build\ ^
   user32.lib gdi32.lib comctl32.lib ws2_32.lib winhttp.lib bcrypt.lib ^
   /link /MANIFEST:EMBED /MANIFESTINPUT:src\manglish.manifest
exit /b %errorlevel%

:missing
echo Could not find the MSVC C++ tools - install Visual Studio Build Tools (C++ workload).
exit /b 1
