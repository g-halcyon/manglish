@echo off
rem Compile a Manglish program to a native .exe using the SELF-HOSTED compiler:
rem   .mang --(compiler.mang running on manglish.exe)--> C++ --(cl)--> .exe
rem Supports the bootstrap subset only; "manglish build" packages any program.
rem Usage: mangc input.mang output.exe
setlocal
set ROOT=%~dp0
if "%~2"=="" goto usage
"%ROOT%manglish.exe" "%ROOT%selfhost\compiler.mang" %1 "%ROOT%selfhost\gen.cpp"
if errorlevel 1 exit /b 1

where cl >nul 2>nul
if not errorlevel 1 goto compile
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto missing
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS goto missing
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul

:compile
cl /nologo /EHsc /std:c++17 /O2 /D_CRT_SECURE_NO_WARNINGS "%ROOT%selfhost\gen.cpp" /I "%ROOT%selfhost" /Fe:%2 /Fo:"%ROOT%selfhost\gen.obj"
exit /b %errorlevel%

:usage
echo Usage: mangc input.mang output.exe
exit /b 1

:missing
echo Could not find the MSVC C++ tools - install Visual Studio Build Tools (C++ workload).
exit /b 1
