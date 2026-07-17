@echo off
rem Build the Manglish compiler/runtime with MSVC.
set VCVARS="C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if not exist %VCVARS% (
    echo Could not find vcvars64.bat - install VS Build Tools or edit this script.
    exit /b 1
)
call %VCVARS% >nul
cl /nologo /EHsc /std:c++17 /O2 src\manglish.cpp /Fe:manglish.exe /Fo:src\ user32.lib gdi32.lib
