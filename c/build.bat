@echo off
chcp 65001 >nul
setlocal EnableExtensions
cd /d "%~dp0"

rem MinGW as/ld fail on non-ASCII paths with 'Illegal byte sequence'.
rem Point TMP at an ASCII dir and force the C locale.
if not exist "C://Temp" md "C://Temp" 2>nul
set "TMPDIR=C://Temp"
set "TMP=C://Temp"
set "TEMP=C://Temp"
set "LC_ALL=C"
set "LANG=C"

where gcc >nul 2>nul
if errorlevel 1 (
  echo.
  echo   [X] gcc not found.
  echo       Install MinGW-w64 and add it to PATH.
  echo       e.g.  winget install BrechtSanders.WinLibs.POSIX.UCRT
  echo.
  pause
  exit /b 1
)

echo.
echo   [1/2] Compiling ...

gcc -std=c11 -O2 -mwindows -o PhiSave.exe ^
    src\psaes.c src\pszip.c src\pscodec.c src\pssave.c ^
    src\psmeta.c src\psmeta_data.c ^
    src\pscrypto.c src\psjson.c src\pshttp.c src\pstaptap.c ^
    src\pscloud.c src\psdiff.c ^
    src\theme.c src\ui_owner.c src\ui_login.c ^
    src\views.c src\views2.c src\main.c ^
    -lcomctl32 -lcomdlg32 -lgdi32 -luser32 -lshell32 -lwinhttp

if errorlevel 1 (
  echo.
  echo   [X] Build failed. If the exe is locked, close PhiSave.exe first.
  echo.
  pause
  exit /b 1
)

echo.
echo   [OK] PhiSave.exe built.
for %%A in (PhiSave.exe) do echo        size: %%~zA bytes
echo.
pause
