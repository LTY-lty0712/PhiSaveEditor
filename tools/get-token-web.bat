@echo off
chcp 65001 >nul
setlocal EnableExtensions
cd /d "%~dp0.."

set "PY="
py -3 -c "import sys; sys.exit(0 if sys.version_info>=(3,8) else 1)" >nul 2>nul && set "PY=py -3"
if not defined PY python -c "import sys; sys.exit(0 if sys.version_info>=(3,8) else 1)" >nul 2>nul && set "PY=python"
if not defined PY python3 -c "import sys; sys.exit(0 if sys.version_info>=(3,8) else 1)" >nul 2>nul && set "PY=python3"

if not defined PY (
  echo   Python 3 not found.
  echo   Install from https://www.python.org/downloads/
  pause
  exit /b 1
)

title PhiSave - TapTap browser login
%PY% tools\get_token_web.py %*

pause
