@echo off
setlocal
cd /d "%~dp0"
set "PATH=C:\msys64\mingw32\bin;%PATH%"
set "OUT=%TEMP%\rfactor-rewind"
if not exist "%OUT%" mkdir "%OUT%"
set "FLAGS=-O2 -s -static -static-libgcc -Wall -Wextra -Werror -std=gnu11 -fno-strict-aliasing"
gcc -shared %FLAGS% -Wl,--kill-at -o "%OUT%\RewindLogger.dll" rewind_log.c find_code.c -lpsapi || exit /b 1
gcc -shared %FLAGS% -DRL_TEST -Wl,--kill-at -o "%OUT%\RewindLogger_test.dll" rewind_log.c find_code.c -lpsapi || exit /b 1
set "ENG=..\..\gtr2\race_rewind"
set "SDK=..\..\f1c\sdk\tools\sdk"
set "INC=-Wno-unknown-pragmas -I. -I%ENG% -I%SDK% -I%SDK%\..\..\mods\sdk"
set "SRC=rf_rewind.c find_code.c %ENG%\snap_core.c %ENG%\page_track.c"
gcc -shared %FLAGS% %INC% -Wl,--kill-at -o "%OUT%\rFactorRewind.dll" %SRC% || exit /b 1
gcc -shared %FLAGS% %INC% -DRL_TEST -Wl,--kill-at -o "%OUT%\rFactorRewind_test.dll" %SRC% || exit /b 1
gcc -shared %FLAGS% -o "%OUT%\mss32.dll" tests\fake_mss32.c tests\fake_mss32.def || exit /b 1
gcc %FLAGS% -o "%OUT%\test_d3d.exe" tests\test_d3d.c -ld3d9 -lgdi32 -ldinput8 -ldxguid || exit /b 1
gcc %FLAGS% -Wl,--large-address-aware -o "%OUT%\test_rewind.exe" tests\test_rewind.c || exit /b 1
gcc %FLAGS% -o "%OUT%\test_loader.exe" tests\test_loader.c || exit /b 1
echo built %OUT%
