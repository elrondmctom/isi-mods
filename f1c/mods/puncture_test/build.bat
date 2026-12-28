@echo off
setlocal
cd /d "%~dp0"
if not defined F1C_SDK_DIR set "F1C_SDK_DIR=%~dp0..\..\sdk\tools\sdk"
set "PATH=C:\msys64\mingw32\bin;%PATH%"
set "OUT=%TEMP%\f1c-puncture-test"
if not exist "%OUT%" mkdir "%OUT%"
windres -O coff -o "%OUT%\meta.o" puncture_test_meta.rc || exit /b 1
gcc -shared -O2 -s -static -static-libgcc -Wall -Wextra -Werror -Wno-unknown-pragmas -std=gnu11 -fno-strict-aliasing -I"%F1C_SDK_DIR%" -I"%F1C_SDK_DIR%\..\..\mods\sdk" -o "%OUT%\puncture_test.dll" puncture_test.c "%OUT%\meta.o" -luser32 || exit /b 1
echo built %OUT%\puncture_test.dll
