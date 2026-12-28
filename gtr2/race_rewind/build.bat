@echo off
setlocal
cd /d "%~dp0"
set "PATH=C:\msys64\mingw32\bin;%PATH%"
set "OUT=%TEMP%\gtr2-rewind"
if not exist "%OUT%" mkdir "%OUT%"
set "FLAGS=-O2 -s -static -static-libgcc -Wall -Wextra -Werror -std=gnu11 -fno-strict-aliasing"
gcc -shared %FLAGS% -Wl,--kill-at -o "%OUT%\RewindLogger.dll" rewind_log.c -lpsapi || exit /b 1
gcc -shared %FLAGS% -DRL_TEST -Wl,--kill-at -o "%OUT%\RewindLogger_test.dll" rewind_log.c -lpsapi || exit /b 1
set "SDK=..\..\f1c\sdk\tools\sdk"
set "INC=-Wno-unknown-pragmas -I. -I%SDK% -I%SDK%\..\..\mods\sdk"
gcc -shared %FLAGS% %INC% -Wl,--kill-at -o "%OUT%\GTR2Rewind.dll" gtr2_rewind.c snap_core.c page_track.c || exit /b 1
gcc -shared %FLAGS% %INC% -DRL_TEST -Wl,--kill-at -o "%OUT%\GTR2Rewind_test.dll" gtr2_rewind.c snap_core.c page_track.c || exit /b 1
gcc %FLAGS% -Wl,--large-address-aware -o "%OUT%\test_rewind.exe" tests\test_rewind.c || exit /b 1
gcc %FLAGS% -o "%OUT%\test_d3d.exe" tests\test_d3d.c -ld3d9 -lgdi32 || exit /b 1
gcc %FLAGS% %INC% -o "%OUT%\test_core.exe" tests\test_core.c snap_core.c page_track.c || exit /b 1
gcc %FLAGS% %INC% -Wl,--large-address-aware -o "%OUT%\bench_big.exe" tests\bench_big.c snap_core.c page_track.c || exit /b 1
gcc %FLAGS% -o "%OUT%\test_loader.exe" tests\test_loader.c || exit /b 1
echo built %OUT%
