@echo off
rem Compile a Manglish program to a native .exe using the SELF-HOSTED compiler:
rem   .mang --(compiler.mang running on manglish.exe)--> C++ --(cl)--> .exe
rem Usage: mangc input.mang output.exe
setlocal
set ROOT=%~dp0
if "%~2"=="" (
    echo Usage: mangc input.mang output.exe
    exit /b 1
)
set VCVARS="C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
call %VCVARS% >nul
"%ROOT%manglish.exe" "%ROOT%selfhost\compiler.mang" %1 "%ROOT%selfhost\gen.cpp"
if errorlevel 1 exit /b 1
cl /nologo /EHsc /std:c++17 /O2 "%ROOT%selfhost\gen.cpp" /I "%ROOT%selfhost" /Fe:%2 /Fo:"%ROOT%selfhost\gen.obj"
