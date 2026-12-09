@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1

set "ROOT=%~dp0"
set "VH=%ROOT%vicehook"
set "OUT=%ROOT%build"
if not exist "%OUT%\obj" mkdir "%OUT%\obj"

echo === Compiling MinHook (static) ===
cl /nologo /c /O2 /MT /W3 /I"%VH%\minhook\include" ^
    "%VH%\minhook\src\buffer.c" ^
    "%VH%\minhook\src\hook.c" ^
    "%VH%\minhook\src\trampoline.c" ^
    "%VH%\minhook\src\hde\hde64.c" ^
    /Fo"%OUT%\obj\\"
if errorlevel 1 exit /b 1

lib /nologo /OUT:"%OUT%\minhook.lib" ^
    "%OUT%\obj\buffer.obj" "%OUT%\obj\hook.obj" "%OUT%\obj\trampoline.obj" "%OUT%\obj\hde64.obj"
if errorlevel 1 exit /b 1

echo === Compiling ViceHook.dll ===
cl /nologo /LD /O2 /MT /std:c++17 /W3 /EHa /utf-8 /DNOMINMAX /DWIN32_LEAN_AND_MEAN ^
    /I"%VH%\minhook\include" /I"%VH%\sdk\inc" /I"%VH%\src" ^
    "%VH%\src\core.cpp" ^
    "%VH%\src\overlay.cpp" ^
    "%VH%\src\console.cpp" ^
    "%VH%\src\trace.cpp" ^
    "%VH%\src\input.cpp" ^
    "%VH%\src\spawn.cpp" ^
    /Fo"%OUT%\obj\\" /Fe"%OUT%\ViceHook.dll" ^
    /link "%OUT%\minhook.lib" psapi.lib user32.lib gdi32.lib ole32.lib /IMPLIB:"%OUT%\ViceHook.lib"
if errorlevel 1 exit /b 1

echo === Compiling selftest.exe ===
cl /nologo /O2 /MT /std:c++17 /W3 /EHa /utf-8 /DNOMINMAX /DWIN32_LEAN_AND_MEAN ^
    /I"%VH%\minhook\include" /I"%VH%\sdk\inc" /I"%VH%\src" ^
    "%VH%\tests\selftest.cpp" ^
    "%VH%\src\overlay.cpp" ^
    "%VH%\src\console.cpp" ^
    "%VH%\src\trace.cpp" ^
    "%VH%\src\input.cpp" ^
    "%VH%\src\spawn.cpp" ^
    /Fo"%OUT%\obj\\" /Fe"%OUT%\selftest.exe" ^
    /link "%OUT%\minhook.lib" psapi.lib user32.lib gdi32.lib ole32.lib
if errorlevel 1 exit /b 1

echo === Build succeeded ===
dir /b "%OUT%\ViceHook.dll" "%OUT%\ViceHook.lib" "%OUT%\selftest.exe"
