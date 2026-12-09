@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1

set "ROOT=%~dp0"
set "VH=%ROOT%vicehook"
set "OUT=%ROOT%build"
if not exist "%OUT%\obj" mkdir "%OUT%\obj"

echo === Compiling LuciaSwap.asi ===
cl /nologo /LD /O2 /MT /EHsc /std:c++17 /W4 /bigobj /utf-8 ^
    /I"%VH%\sdk\inc" ^
    "%ROOT%src\LuciaSwap.cpp" ^
    /Fo"%OUT%\obj\\" /Fe"%OUT%\LuciaSwap.asi" ^
    /link "%OUT%\ViceHook.lib" user32.lib
if errorlevel 1 exit /b 1

echo === Build succeeded ===
dir /b "%OUT%\LuciaSwap.asi"
